---
name: plotjuggler
description: Use when the user wants to look at, plot, analyze or debug time-series or robotics log data (MCAP, ROS bags, ULog, CSV, Parquet, live ROS/MQTT/ZMQ streams...) in PlotJuggler, or asks how to do something in PlotJuggler. Drives the running PlotJuggler 4 app through its MCP tools.
---

# PlotJuggler 4 through MCP

PlotJuggler runs on the user's desktop, or in their web browser; its MCP tools act on that window or page. The user
sees everything you create, so work in their app instead of decoding files or plotting with your own scripts. This
guide ships with the PlotJuggler build that serves it: where the tools' own descriptions say more, they are current
too.

## Start

1. Several windows or pages: `list_instances`, ask the user which one, then `select_instance`. None: `launch`.
2. `get_status`: loaded datasets, time range, your tabs, `derived_settled`, `rendering` stats (`frames_last_s`,
   `ms_since_last_frame`), and whether the user has a dialog open.
3. Data not loaded yet: `open_file` with the path. Loader defaults load everything with no dialog; pass `config` to
   choose topics, or `ask_user: true` when the user should pick in the loader dialog (the call returns when they
   press OK or cancel).
4. Live data: `start_stream` with a name from `get_status` `stream_sources` (ROS 2, Foxglove, MQTT...). No options
   uses what the user last set in that source's dialog; pass `config`, or `ask_user: true` to let the user set it up.
   Topics appear while it runs: poll `list_topics`. `stop_stream` keeps the published data. Ask before starting a stream the
   user did not mention.

In the browser, `open_file` still takes a path on the agent's computer (the relay hands the file to the page, which
cannot reuse `<redacted>` secrets), `save_layout`/`load_layout` refuse `path` (use layout
XML text), `reload_file` only reloads files opened via `open_file`, `export_series` and `about` do not exist, and the
data lives in that tab: closing it loses it.

## Long calls are jobs

- A call that takes long (a large `open_file`, a heavy `evaluate`, an `ask_user` dialog the user has not answered)
  returns after `wait_s` (20 s unless you pass it) with a `job_id` in place of its result, and the work goes on.
  `job_wait` returns the result once it is there, `jobs_list` shows what is running with its progress, `job_kill`
  stops it. A stopped import keeps the rows loaded so far unless you pass `keep_partial: false`; a stopped reload
  restores the data it was replacing.
- `start_stream` returns the `job_id` of a job that lives as long as the stream: `job_kill` or `stop_stream` stops
  it, and the published data stays (rows held back by a pause are dropped).
- `wait_for` either waits for `until: "derived_settled"` (derived transforms, on-demand series and scripted TF caught up with a load) or watches a live
  series to cross a threshold. For threshold watching, only samples that arrive after the call count: use `read_series`
  for what is already loaded.
- The user sees your running jobs from PlotJuggler's status bar and can stop any of them. A job that reads `killed`
  was stopped, by you or by them: say so, and do not start it again without asking.

## Find and read data

- `list_topics` (with `filter`) and `describe_topic` find paths. A unique suffix of a path resolves; an ambiguous one
  comes back with the candidates. When several datasets hold the same path, name one as `dataset:topic/field`. Do not
  re-verify paths you were just given.
- `describe_topic` also returns the `metadata` a plugin gave a topic or a field: a `description`, a `unit`, and any
  other key the plugin chose. Take units and meanings from it instead of guessing them from a name.
- `read_series`: `stats` for a summary, `buckets` (min/max per bucket) for the shape of a long signal, `raw` for
  samples inside a window you set. Compare channels in ONE call.
- `evaluate`: compute something (scalar series or objects: point clouds, images, TF) without leaving anything
  behind. Objects come back as summaries, never raw data.
- `export_series`: aligned CSV or `.npy` of several series for your own numpy/pandas work, when a computation does
  not fit a script.
- Never invent values: read them.

## Create things the user keeps

All of these appear under **Custom Topics** (bottom-left), are saved with the layout, are untouched by the user's
undo, and are yours to remove (`list_created`, `remove_derived_series`, `remove_markers`, `remove_script_series`). A
removal is refused while the user (or a plugin) has built a series on yours, since it would go too: tell the user
instead of working around it. Removing a series the user has plotted also clears their undo history: ask before
removing one they use.

- `create_derived_series`: a live Luau transform over one or more inputs. Several inputs join on equal timestamps,
  so inputs that share none (different messages at different rates) are refused; fields of one message always share
  timestamps. For inputs at different rates pass `join: "hold"`: one sample per sample of the first input, each other
  input at its newest sample at or before that time (`evaluate` takes it too). On a live stream it uses the newest
  sample at once; an input whose samples arrive late makes it recompute once, then its newest rows trail by up to
  twice that delay, which `points` does not count yet. A quiet input (latched, on change) never stops it; `evaluate`
  never waits.
  `output_type: "string"` makes a text series (each sample returns a label such as "walking", nil skips it): shown
  as coloured states in a State Transitions panel, not plotted, and refused by `read_series`/`export_series`. A text
  series *can* be an input to a formula or script: it arrives as a Luau string or Python `str` (compare it with labels
  like `value == "walking"`; in Luau, arithmetic on non-numeric text fails the node; in Python it keeps standard `str`
  semantics).
- `add_script_series`: the same in Luau (recommended) or Python (desktop only); a class with `output = "string"` returns text.
- `add_filter`: one of the built-in filters (derivative, integral, moving average, ...).
- `create_markers`: threshold or rule markers on the timeline.
- `create_derived_object`: live object (recomputes with the playhead), `kFrameTransforms` (via `pj.tf.new()`,
  materializing dynamic TF trajectories or `pin_at_s` + `static = true` `/tf_static` mounts straight into the
  dataset's TF tree from scalar or object inputs), or `pin_at_s` to freeze one instant as a finding.

**Always use Luau over Python** unless the user explicitly asks for Python: on desktop Luau compiles to native machine
code (much faster per sample and free of Python's GIL), and Luau also works in the browser build. The languages, APIs
and examples are in [scripting.md](scripting.md). When the user explicitly asks for Python, a script for
`add_script_series` (first line is mandatory; only `math`, `cmath`, `statistics` import):

```python
# pj-script: python
class T:
    id = "speed_kmh"            # replaced by the series' own id
    @staticmethod
    def create(params):
        return T()
    def calculate(self, time, value, *more_inputs):
        return value * 3.6      # a number, (out_time, value), a tuple for several outputs, or None
```

## Show it

- `plot_tab` (create/add/remove/zoom/focus/close/list; zoom frames the one tab you name) and `scene_view` (3D/2D)
  open tabs that are YOURS, badge-marked; you cannot draw in or close the user's tabs.
- `widget_state` reads the settings of any populated dock, the user's included: plots, 3D/2D scenes, Log panels, State
  Transitions panels, and Custom Widgets (`CustomWidget` XML is opaque/unchecked). `list` finds the dock, `get` returns
  its XML and (except Custom Widgets) the values each attribute accepts. To change them, send the whole element back
  with your edits through `set_widget_state`. (Creating new Log, State Transitions or Custom Widget docks from scratch
  uses the UI or `load_layout`.) A refused change leaves the dock as it was and names the attribute; an accepted one is
  one undo step for the user.
- `save_layout` and `load_layout` read and replace the whole workspace as layout XML; `load_layout` asks the user
  before it replaces a workspace that holds anything.
- `playback` moves the one time cursor every plot shares; move it only when it helps.
- Times are display-axis seconds (the numbers on the plot X axes and in `get_status`).
- `screenshot` to check what the user actually sees before saying it looks right. To show one of your tabs, bring it
  forward first with `plot_tab` / `scene_view` `focus`.

## Etiquette

- A tool saying the user has a dialog open: only read-only tools run. Wait, poll `get_status`.
- `unload_file` may ask the user to confirm; `reload_file` re-reads a file in place.
- Product questions ("how do I show an image?"): call `about`, answer from it and from the pages below, and point to
  the entry point it names. Your training describes PlotJuggler 3; do not answer from it.
- End with a short, plain summary of what you created and where the user finds it.

## Reference

Read a page when the task needs it:

- [concepts.md](concepts.md): datasets, topics, fields and series paths; display versus recording time; the Source
  Timeline and offsets; layouts over several datasets; derived series, objects and markers; streaming; Record and
  the cache.
- [formats.md](formats.md): file and stream types, the plugin each needs, browser availability.
- [scripting.md](scripting.md): built-in filters, the Luau filter class, Python filters, on-demand object scripts
  (`pj.scene`, `pj.cloud`, `pj.annotations`, `pj.voxels`, `pj.tf`, image ops), marker rules.
- How to do each task in the UI, with its exact labels and whether a tool does it:
  [plots](ui_tasks/plots.md), [time and comparing runs](ui_tasks/time.md),
  [layouts, files, undo](ui_tasks/layouts.md), [transforms and Custom Topics](ui_tasks/transforms.md),
  [markers](ui_tasks/markers.md), [live data](ui_tasks/live_data.md), [2D and 3D scenes](ui_tasks/scenes.md),
  [other panels](ui_tasks/other_panels.md), [plugins and Marketplace](ui_tasks/plugins.md),
  [Mosaico](ui_tasks/mosaico.md).
