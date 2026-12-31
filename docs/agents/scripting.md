# Scripting reference

The languages an agent writes code in for PlotJuggler: per-sample filters, on-demand object scripts and marker rules.
The MCP tool descriptions give each tool's arguments; this page gives the language each tool runs. The authoritative
contracts are
[`pj_scripting/docs/FILTER_CLASS.md`](https://github.com/PlotJuggler/PlotJuggler/blob/main/pj_scripting/docs/FILTER_CLASS.md),
[`pj_scripting/include/pj_scripting/object_script.h`](https://github.com/PlotJuggler/PlotJuggler/blob/main/pj_scripting/include/pj_scripting/object_script.h),
[`python_object_script.h`](https://github.com/PlotJuggler/PlotJuggler/blob/main/pj_scripting/include/pj_scripting/python_object_script.h)
and
[`marker_engine.h`](https://github.com/PlotJuggler/PlotJuggler/blob/main/pj_scripting/include/pj_scripting/marker_engine.h).

## Which engine runs what

| Kind | Runs | Languages | MCP route | UI route |
|---|---|---|---|---|
| Filter (`transform`) | once per arriving sample, keeps state between samples, output is a time series | Luau, Python (desktop only) | `add_filter`, `add_script_series`, `create_derived_series` | Plot right-click → Apply Filter...; Custom Topics → + (Transform Editor) |
| On-demand script (`on_demand`) | once per requested time, stateless, outputs objects, numbers or strings | Luau, Python | `create_derived_object`, `evaluate` (Luau only) | Custom Topics → + (Transform Editor) |
| Marker rule (`markers`) | once over the whole series, emits plot markers | Luau | `create_markers` | Marker Editor toolbox |

**Always use Luau over Python** for performance unless the user explicitly asks for Python: on desktop Luau compiles to
native machine code without Python's GIL, and it also runs in the browser build.

Every script runs in a sandbox with a memory cap and an instruction or wall-clock budget (`BudgetLimits`,
`pj_scripting/include/pj_scripting/sandbox.h`); past it the node fails and emits nothing more. A script cannot read
files, the network or the clock.

## Built-in filters

`add_filter` takes the `id`; `params` override the defaults, keyed by parameter name. The same filters appear in the
plot's Apply Filter... panel under their names.

| id | Name | Parameters (`name`: type, label) | Output |
|---|---|---|---|
| `none` | None | none | input unchanged |
| `absolute` | Absolute | none | \|v\| |
| `scale` | Scale | `value_scale`: number, Scale; `value_offset`: number, Offset; `time_offset_sec`: number, Time offset (s) | `k*v + b`, shifted in time |
| `derivative` | Derivative | `use_custom_dt`: boolean, Use fixed Δt; `custom_dt`: number, Fixed Δt (s) | dv/dt; first sample dropped |
| `integral` | Integral | `use_custom_dt`, `custom_dt` as above | running trapezoidal integral; first sample dropped |
| `moving_average` | Moving Average | `window`: integer (samples), Window; `compensate_time_offset`: boolean, Center timestamp | boxcar mean |
| `moving_rms` | Moving Root Mean Squared | `window`: integer (samples) | RMS over the window |
| `moving_variance` | Moving Variance / Stdev | `window`: integer (samples); `std_dev`: boolean, Standard deviation | variance, or stdev |
| `outlier_removal` | Outlier Removal | `outlier_factor`: number, Factor | drops one-sample spikes; one-sample delay |
| `samples_counter` | Samples Counter | `samples_ms`: number (ms), Window | samples in the trailing window (int64) |
| `binary_filter` | Binary Filter | `binary_op`: enum 0 `== a`, 1 `< a`, 2 `<= a`, 3 `> a`, 4 `>= a`, 5 `in [a, b]`; `binary_a`, `binary_b`, `binary_tol`: number | 0/1 (int64) |
| `time_since_previous` | Time Since Previous | none | seconds since the previous sample; first sample dropped |

Windows count samples, not seconds: on a 1 kHz IMU a `window` of 100 is 0.1 s. The filters that read the value need
numbers: text that is not a number fails arithmetic (Luau reads number-like text as a number), naming the series;
`samples_counter` and `time_since_previous` read only the timestamps and accept one. Source:
`resources/filters/builtin_filters.luau`.

## Filters: the Luau class

What `add_script_series` (Luau) and the Transform Editor's filter scripts run. A script returns one class table.

```lua
-- pj-script: luau
local Lowpass = {
  id = "lowpass",                 -- add_script_series overwrites it with the series' own id
  name = "First-order low-pass",
  parameters = {
    { name = "tau", type = "number", default = 0.1, label = "Time constant", min = 1e-6 },
  },
}
Lowpass.__index = Lowpass

function Lowpass.create(params)   -- params holds every declared default, overlaid with the caller's values
  return setmetatable({ tau = params.tau, has_prev = false, pt = 0.0, y = 0.0 }, Lowpass)
end

function Lowpass:calculate(t, v)  -- t: seconds since this node's first sample; v: the input value
  if not self.has_prev then
    self.has_prev, self.pt, self.y = true, t, v
    return v
  end
  local a = (t - self.pt) / (self.tau + (t - self.pt))
  self.pt, self.y = t, self.y + a * (v - self.y)
  return self.y
end

return Lowpass
```

- **Class fields:** `id` (required), `name`, `description`, `version`, `output` (`"double"` default, `"int64"`, `"same"`
  to keep the input's column kind, double for text, or `"string"` for text outputs), `join` (`"exact"` default or
  `"hold"` for multi-input/MIMO transforms), `clock_input` and `max_age` (hold only, below), `parameters`, `create`
  (required).
- **Parameters:** an array of `{name, type, default, label, tooltip, min, max, step, decimals, unit, values,
  visible_when}`. Types: `number`, `integer`, `boolean`, `enum` (`values = { {value=, label=}, ... }`), `string`,
  `text`. The Transform Editor and the Apply Filter... panel generate a form from it. `visible_when = { param = "x",
  equals = v }` hides a field unless another parameter has that value.
- **`calculate` returns:** `nil` to emit nothing for this sample; one number, emitted at the input time; or
  `t_out, value` to emit at another time (single-input filters only).
- **State** lives in the instance (`self`). The host never calls `reset`; a recompute builds a fresh instance with
  `create`.
- **Several inputs:** `calculate(self, t, v, v1, v2, ...)`, the inputs already joined on equal timestamps (inputs that
  share no timestamp produce nothing, and `add_script_series` refuses them). Fields of one message always share
  timestamps; fields of different messages usually do not. For those, declare `join = "hold"` on the class (a Luau table
  field or a Python class attribute): `calculate` then runs once per sample of the first input, with every other input
  at its newest sample at or before that time, and not before every other input has had a sample. Only text counts as
  the setting. `clock_input = 1` makes the rows follow `v1` instead (0 is `v`), and `max_age = 0.5` leaves out a row
  whose held sample is more than 0.5 s older than it. On a live stream a row uses each other input's newest sample at
  once. When a sample arrives after rows it should have changed, the series is recomputed once, and from then a row
  waits for that input up to twice the delay seen. A quiet input (latched, or published only on change) never stops the
  series. A loaded file has no wait.
- **Several outputs:** return M numbers (`return a, b, c`); they map by position to the declared outputs
  (`add_script_series` `outputs`, which become `<name>/<output>`).
- **Errors are sticky:** a runtime error, a non-number result or an exhausted budget fails the node for good.
- **No `os`, `coroutine`, `debug`, `setfenv`, `getfenv`;** the standard library is read-only. A text input arrives
  as a string (`if v == "walking" then ...`); arithmetic on it fails the node ("Text inputs" below).
- **`t` is relative:** seconds since the first sample this node processed, not epoch time. Two filters on the same
  series may start at different instants.
- **`pj.time_origin`** is that first sample's time, a `pj.int64` of nanoseconds on the dataset clock (`nil` in
  `create`, read-only), so `pj.time_origin:to_number() * 1e-9 + t` is the sample's own time in seconds (a double:
  steps of about 0.24 µs at epoch magnitudes). It is captured again when the node recomputes.

A plain table with `calculate`/`reset` function fields and no metatable also works; its functions are called without
`self`. `add_script_series` accepts that shorter form:

```lua
return { name = "kmh", create = function(params)
  return { calculate = function(t, v) return v * 3.6 end }
end }
```

## Filters: `create_derived_series`

The host wraps `global` and `body` into a filter class, so an agent writes only statements:

- `global` runs once per instance; its locals persist across samples. It runs before the first sample, where
  `pj.time_origin` is still `nil`: read the origin in `body`.
- `body` runs per sample with `time` (seconds since the node's first sample; `pj.time_origin` above), `value` (first
  input) and `v1`, `v2`, ... (further inputs, joined on equal timestamps, or by `join: "hold"` at their newest sample
  at or before the first input's time). It ends in `return`; returning nothing drops the sample; returning M values
  feeds M `outputs`.
- `expression` is shorthand for a `body` of `return <expression>`.
- `output_type: "string"` stores text outputs (shown in a State Transitions panel).

```text
global: local prev_t, prev_v = nil, nil
body:   if prev_t == nil then prev_t, prev_v = time, value; return end
        local d = (value - prev_v) / (time - prev_t)
        prev_t, prev_v = time, value
        return d
```

```text
inputs: ["/imu/orientation/x", "/imu/orientation/y", "/imu/orientation/z", "/imu/orientation/w"]
outputs: ["roll", "pitch", "yaw"]
body:   local x, y, z, w = value, v1, v2, v3
        local roll  = math.atan2(2*(w*x + y*z), 1 - 2*(x*x + y*y))
        local pitch = math.asin(math.clamp(2*(w*y - z*x), -1, 1))
        local yaw   = math.atan2(2*(w*z + x*y), 1 - 2*(y*y + z*z))
        return roll, pitch, yaw
```

### Text inputs

A text series (a ROS `std_msgs/String`, a CSV word column, another formula's `output_type` "string")
arrives as a string, so a formula compares it with a label. Counting the entries into `"falling"`:

```text
inputs: ["/robot_state/data"]
global: local prev = nil
        local falls = 0
body:   if value == "falling" and prev ~= "falling" then falls = falls + 1 end
        prev = value
        return falls
```

In Python `value` is a `str`: `return 1 if value == "falling" else 0`. Compare text, do not compute with it. In Luau,
text that is not a number fails arithmetic and the series with the engine's error (`attempt to perform arithmetic
(mul) on string and number`), while number-like text (`"1"`) reads as a number; in Python a `str` keeps its own
semantics (`value * 2` repeats it, `value + 1` raises).

## Filters: Python

Desktop only (the browser build has no Python filters) and interpreted under the GIL — prefer Luau for performance unless
the user explicitly asks for Python. First line `# pj-script: python`, one top-level class `T`:

```python
# pj-script: python
import math

class T:
    id = "speed"                      # add_script_series overwrites it
    @staticmethod
    def create(params):               # params: a dict from the params JSON ({} when empty)
        return T()
    def calculate(self, time, value, *more):
        vx, vy = value, more[0]
        return math.hypot(vx, vy)     # a number, (out_time, value), a tuple of M numbers, or None
```

- Same time, return, join and sticky-error rules as Luau. `pj.time_origin` is an `int` (`None` in `create`), so
  `pj.time_origin + round(time * 1e9)` is the sample's time in nanoseconds, exact while `time` is under about
  11 days (past that the double `time` no longer carries every nanosecond). Optional `name`, `description`,
  `version`, `output` (`"double"`, `"int64"`, `"same"`, `"string"`), `join` (`"exact"`, `"hold"`), `clock_input`,
  `max_age`, `reset`.
- No parameter schema: a Python filter gets no generated form; `create` reads the dict.
- Imports: `math`, `cmath`, `statistics` only. No `open`, `os`, `subprocess`.
- Each `calculate` runs on the GUI thread under a wall-clock watchdog: keep it cheap.

## On-demand object scripts

What `create_derived_object` and `evaluate` (object form) run, and the Transform Editor's object scripts. One run
computes one bundle at one requested time; nothing carries over between runs.

**Luau shape.** The tools wrap the `body`: `inputs` (a table keyed by each input's path, exactly as passed) and
`params` (the decoded `params` object) are already in scope. The body returns a table keyed by the declared output
names.

```lua
-- inputs: ["/lidar/points"]   outputs: ["near:kPointCloud", "closest_m:number", "marker:kSceneEntities"]
local cloud = inputs["/lidar/points"]
local near = cloud:crop_box{min = {-2, -2, -1}, max = {2, 2, 2}}
local top = near:extreme_point("z", "max")
if top == nil then
  return { near = near, closest_m = pj.unavailable("no points in the box"),
           marker = pj.scene.new{frame_id = cloud.frame_id, id = "top"}:finish() }
end
local marker = pj.scene.new{frame_id = cloud.frame_id, id = "top"}
  :sphere{center = {top.x, top.y, top.z}, diameter = 0.2, color = {255, 0, 0}}
  :text{position = {top.x, top.y, top.z + 0.3}, text = string.format("%.2f", top.z), font_size = 0.2}
return { near = near, closest_m = top.z, marker = marker:finish() }
```

**Python shape** (Transform Editor; the MCP object tools take Luau): a top-level `def evaluate(inputs, params)`
returning a dict.

```python
def evaluate(inputs, params):
    cloud = inputs["/lidar/points"]
    near = cloud.crop_box(min=(-2, -2, -1), max=(2, 2, 2))
    top = near.extreme_point("z", "max")
    if top is None:
        return {"near": near, "closest_m": pj.unavailable("no points in the box")}
    return {"near": near, "closest_m": top["z"]}
```

### Inputs, outputs, time

- **Outputs** are declared `"name:type"`: `number`, `string`, or a producible object type: `kPointCloud`,
  `kSceneEntities`, `kFrameTransforms`, `kImageAnnotations`, `kImage`, `kDepthImage`, `kCameraInfo`, `kVoxelGrid`. An
  occupancy grid and a video frame cannot be outputs. A `kFrameTransforms` output materializes into the dataset's live
  TF tree immediately on install (3D views and other scripts read it via `pj.tf.lookup`; binding another recipe's
  `kFrameTransforms` output directly as an input is refused).
- **Binding the return value:** a keyed table binds by name (an undeclared key or a missing output is an error), an
  array by position, a single value to a single output. Every value must have its declared type; `nil` counts as
  missing.
- **`pj.unavailable(reason)`** marks one output unavailable for this run while the others carry values. It is not
  zero and not an error; a downstream node that needs it does not run.
- **Each input is resolved on its own,** at its newest sample at or before the requested time; no input is the clock
  of the others. The result is stamped with the newest resolved input time.
- **All inputs come from one dataset.** Inputs are declared up front; a script cannot discover topics.
- **Object fields:** an object is a read-only view of its SDK struct; `describe_topic` lists its fields and the
  operations below. Lists are read element by element. An int64 field (`timestamp_ns`) is a `pj.int64`: compare it
  with `==`, `<`, `<=`, take `a:diff_s(b)` (seconds) or `a:to_number()`.
- **A number output of a node with object inputs is a plottable series**, computed over the input's timestamps;
  its curve's legend reads "(computing N%)" until done.
- `math.random` is seeded the same on every run; there is no `os` and no clock.

### Point clouds

| Call | Returns |
|---|---|
| `cloud:count()` | number of points |
| `cloud:bounds()` | `{min={x,y,z}, max={x,y,z}, count=n}` over finite points, or `nil` |
| `cloud:extreme_point(channel, "max"\|"min")` | `{index (1-based), x, y, z, value}`, or `nil` |
| `cloud:crop_box{min={x,y,z}, max={x,y,z}}` | a new cloud inside the box |
| `cloud:filter(channel, op, value)` | a new cloud where `channel op value`; `op` one of `<`, `<=`, `>`, `>=`, `==`, `~=` |
| `cloud:transform(tf)` | the cloud moved by a `pj.tf.lookup` result, in its `target_frame` |
| `cloud:downsample(voxel_size)` | one centroid per occupied cube, an xyz cloud |
| `for i, x, y, z in cloud:xyz_points() do ... end` | the finite points, `i` 1-based |

Crop, filter and transform copy whole records, so intensity, RGB, ring and other channels survive.

### Images, depth, video

- `img:representation()`: `"jpeg"`, `"png"`, `"raw:<encoding>"`, `"compressed:<encoding>"` or `"depth:<encoding>"`.
- `img:decode()` → decoded pixels, or `nil, reason`. Original samples, no display scaling (a 16-bit depth keeps its
  millimetres). Decoded pixels have `width`, `height`, `channels`, `pixel(x, y)` (0-based; a number for 1-channel, or a
  keyed table `{r = ..., g = ..., b = ...[, a = ...]}` in Luau / dict `{"r": ..., "g": ..., "b": ...[, "a": ...]}` in
  Python — not a positional array), `to_gray()`, `crop(x, y, w, h)` (keeps the source coordinates), `stats()`
  (`{min, max, mean}`) and `threshold(op, value[, channel])` → an `ImageAnnotations` of the matching pixels, or
  `pj.unavailable`.
- `depth:to_point_cloud(camera_info[, {step = n, max_depth = m}])` → an organized metric cloud in the camera frame
  (16UC1/mono16 in millimetres, 32FC1 in metres), or `pj.unavailable`. `camera_info` is a `CameraInfo` input.
- `video:frame_at(t)` → `{image, presentation_ns}`, or `nil, reason`; `t` an integer of nanoseconds or a `pj.int64`
  on the dataset clock.

### TF

- `pj.tf.now`: the requested instant, a `pj.int64`. Reading it makes the result depend on the cursor time.
- `pj.tf.lookup(target, source[, when])` → `{translation={x,y,z}, rotation={x,y,z,w}, target_frame}`, or
  `nil, reason`; both are arrays read by position (`tf.translation[1]` is x). No `when`: at `pj.tf.now`. A time: at that time. An object: at that object's own stamp (where its
  frame was when it was measured). Lookups hold the newest transform at or before the time, without interpolation.
- `pj.tf.frames()`: every frame name.
- `pj.tf` exists in object recipes and in an `evaluate` with an object input, `at_s` or `window`; an `evaluate` over
  number series alone, with neither, runs as a scalar filter, where `pj.tf` is nil.

```lua
local cloud = inputs["/velodyne_points"]
local tf, why = pj.tf.lookup("map", cloud.frame_id, cloud)
if tf == nil then return { in_map = pj.unavailable(why) } end
return { in_map = cloud:transform(tf) }
```

**Synthesizing TF (`outputs: ["tf:kFrameTransforms"]`):** build dynamic trajectories across the timeline from scalar
series (or object topics), or pin a recipe with `pin_at_s` and `static = true` for a timeless `/tf_static`-equivalent
mount:

```lua
-- Dynamic trajectory: inputs = ["/odom/x", "/odom/y", "/odom/yaw"], outputs = ["tf:kFrameTransforms"]
return {
  tf = pj.tf.new()
    :add{
      parent = "map",
      child = "base_link",
      translation = { inputs["/odom/x"], inputs["/odom/y"], 0 },
      rpy = { 0, 0, inputs["/odom/yaw"] },
    }
    :finish(),
}

-- Static mount (create_derived_object with pin_at_s at or after /odom/x's first sample, outputs = ["tf:kFrameTransforms"])
return {
  tf = pj.tf.new()
    :add{ parent = "base_link", child = "lidar", translation = { 0.3, 0, 0.5 }, static = true }
    :finish(),
}
```

In Python (`Transform Editor` object scripts):
`pj.tf.new().add(parent="map", child="base_link", translation=(x, y, 0.0), rpy=(0.0, 0.0, yaw)).finish()`.

### Builders

Builders chain and end with `:finish()`, which returns the object. Colours are `{r, g, b[, a]}` in 0-255; vectors are
`{x, y, z}` (Luau) or tuples (Python).

- `pj.scene.new{frame_id, id, frame_locked?}` with `:sphere{center, diameter, color?, rotation? | rpy?}`,
  `:cube{center, size, color?, rotation? | rpy?}`, `:cylinder{center, diameter, height, top_scale?, color?, rotation? |
  rpy?}`, `:text{position, text, font_size, color?, billboard?}`, `:line_strip{points, thickness, color?}`: a
  `SceneEntities` snapshot. Each evaluation replaces the whole set, so an empty builder clears it.
- `pj.tf.new()` with `:add{parent, child, translation?, rotation? | rpy?, static?, timestamp_ns?}`: a `FrameTransforms`
  object feeding the dataset's TF tree (`rpy` is intrinsic ZYX / extrinsic XYZ roll-pitch-yaw in radians; `static =
  true` emits a timeless `/tf_static`-equivalent transform). `timestamp_ns` sets only the transform's header stamp;
  omitted or 0, it is the evaluated instant. The tree stores the transform at the evaluated instant either way, and a
  `pj.tf.lookup` or a 3D view at the cursor reads that instant.
- A frame has one parent: an edge whose child already hangs from another parent, in the tree or earlier in the same
  object, is dropped. The create or evaluate reply lists each dropped edge in the output summary's
  `reparent_conflicts`.
- A pinned TF computes once, at the pin: pin at or after its inputs' first sample (the reply's `bundle_unavailable`
  says when nothing was computed there). Over a live stream it waits until every input reaches the pin, and a TF
  output keeps the stream's buffer window.
- `pj.annotations.new{image_topic}` with `:points{points, type, thickness, outline_color, fill_color}` (`type`:
  `points`, `line_list`, `line_strip`, `line_loop`), `:circle{center, diameter, thickness, outline_color,
  fill_color}`, `:text{position, text, font_size, text_color}`: pixel-space overlays for the image on `image_topic`
  (required). Naming an image input pairs them with that image and its stamp. An `ImageAnnotations` object (from
  `:finish()` or `threshold()`) exposes `:count()` (total points across its points annotations).
- `pj.cloud.new{preset, frame_id}` (`preset` `"xyz"`, `"xyzi"`, `"xyzrgb"`) with `:add(x, y, z[, intensity | r, g,
  b])` and `:add_points{{...}, ...}`.
- `pj.voxels.new{frame_id, origin, cell_size, dims}` with `:set(i, j, k, value)` (1-based): a dense `VoxelGrid` of one
  float32 `value` channel.

### Python idiom

Same operations, Python style: fields are attributes, indices 0-based, vectors tuples, `!=` for not-equal, builder
options as keyword arguments (`pj.scene.new(frame_id=..., id=...).sphere(center=(x, y, z), diameter=0.2)`), and a
fallible call returns `(value, None)` or `(None, reason)` where Luau returns `value` or `nil, reason`
(`pj.tf.lookup`, `decode()`, `frame_at`). `pj.tf.now` is an int. Imports: `math`, `cmath`, `statistics`, `json`, each
read-only. Removed builtins: `open`, `exec`, `eval`, `compile`, `getattr`, `setattr`, `delattr`, `type`, `input`,
`help`, `breakpoint`. The AST check also blocks `globals`, `locals`, `vars`, `__builtins__`/`__loader__`/`__spec__`,
dunder and frame/code/traceback attributes, and `.format()` / `.format_map()` on any object (use f-strings instead).

## Marker rules

What `create_markers` (raw form) and the Marker Editor run: Luau, once over whole series. Times are nanoseconds on
the series' own timestamps.

```lua
-- shade while too fast
when("/robot/speed", above(2.0)):backgroundColor("red", { label = "too fast" })
-- a point where an overload starts, at most one per second
when("/imu/acc_x", outside(-3, 3)):event({ label = "overload", minGap = 1.0, severity = "warning" })
-- a line on every mode change, labelled old -> new
when("/robot/mode", changes()):verticalLine({ label = function(v, prev) return prev .. " -> " .. v end })
-- colour map: shade by value
when("/robot/mode"):backgroundColor({ [0] = "gray", [1] = "green", [2] = "orange", [3] = "red" })
```

**`when(series, condition?)`**: `series` is a name or a `series(...)` accessor; naming a series declares it as an
input. Conditions: `above(x)`, `below(x)`, `between(a, b)`, `outside(a, b)`, `equals(x)`, `isTrue()`, `changes()`,
or `function(v, t, prev, prev_t) return <boolean> end` (`prev` is `nil` at the first sample). Actions:

- `:backgroundColor(color?, opts?)`: a region per stretch where the condition holds (no colour: the severity colour).
  `opts.minDuration` (s) drops shorter regions.
- `:backgroundColor(map)` with no condition: colour by value. `map` is `{[value] = color}` or `function(v, t)`
  returning a colour, `{color = ..., label = ...}` or `nil`; a region spans each run of equal results.
- `:event(opts?)` (a point) / `:verticalLine(opts?)` (a line) where the condition starts to hold; `opts.every = true`
  marks every matching sample; `opts.minGap` (s) skips marks closer than that; `opts.label` may be
  `function(v, prev)`.

**Loops,** for windows and multi-step state:

| Function | Effect |
|---|---|
| `series("topic/field")` | accessor, `nil` if absent: `s:size()`, `s:at(i)` (0-based `{t, v}` or `nil`), `s:atTime(t)` (linear interpolation) |
| `startMarker(t)` / `closeMarker(t, opts?)` | open and close a time region |
| `createVerticalMarker(t, opts?)` | vertical line |
| `createHorizontalMarker(y, opts?)` | horizontal line |
| `createPointMarker(t, y, opts?)` | point |
| `createBandMarker(low, high, opts?)` | shaded value band |
| `createMarker(x?, y?, opts?)` | x only: vertical; y only: horizontal; both: point |
| `bandPower(s, f_lo, f_hi)` | summed FFT power in [f_lo, f_hi] Hz, DC removed |
| `GetSeriesNames()` | every available series name |

**`opts`:** `label` (pill text), `severity` (`"info"`, `"warning"`, `"error"`, `"critical"`; sets the default
colour), `color` (`"#rrggbb"`, `"#rgb"` or a Qt colour name such as `"orange"`; an unknown colour fails the rule),
`status` (`"none"`, `"pass"`, `"fail"`), `category`, `description`.

**Where markers show.** `create_markers` draws on the plots of its `output` series (default: the first input), or on
every plot with `"__global__"`. The Marker Editor's scope picks Timeseries (under the source series), Dataset (every
plot of the dataset) or Global (every loaded dataset). Marks fire once per stretch: a rule that yields hundreds of
markers usually needs a `minDuration`, a `minGap` or a slower signal.

```lua
-- "A then B within 2 s": a loop with state
local cmd, fb = series("/cmd/enable"), series("/status/enabled")
for i = 1, cmd:size() - 1 do
  local a, b = cmd:at(i - 1), cmd:at(i)
  if a.v == 0 and b.v == 1 and fb:atTime(b.t + 2e9) < 0.5 then
    createVerticalMarker(b.t, { label = "no enable feedback", severity = "error" })
  end
end
```
