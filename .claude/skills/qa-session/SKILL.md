---
name: qa-session
description: Use when the user says "do QA", "test with the QA agent" or "try the app", when exploring PlotJuggler 4 like a user to find bugs unit tests miss (exploratory QA, a test charter, a repro of a UI bug), or when replaying a saved QA script. Covers the desktop app (an isolated offscreen instance driven through its MCP UI tools) and the browser build (Playwright plus the MCP data tools through a local relay), both with `scripts/qa/pjqa.py`.
---

# QA session

Drive a private, offscreen PlotJuggler as a user would: click, type, drag inside widgets, press keys, read the
widget tree, take screenshots. Find what the unit tests cannot: wiring between widgets, dialogs, focus, undo,
odd orders of actions. The design of the tools is in `docs/MCP_SERVER.md` "UI tools (QA)".

## Setup

```bash
PJ_BUILD_JOBS=8 ./build.sh --target pj_app          # the app the session runs (this checkout's build/)
export PJQA_HOME=<scratch dir>/pjqa                 # the instance's private HOME; one per instance
scripts/qa/pjqa.py start --plugin-dir ../pj-official-plugins/build/all/Release/bin -- \
  -d tests/wasm/fixtures/signals/data.csv -l tests/wasm/fixtures/signals/layout.pj4.xml
scripts/qa/pjqa.py call ui_tree                     # what is on screen, with refs
scripts/qa/pjqa.py call ui_click '{"ref":"w42"}'    # any MCP tool: name, then JSON arguments
scripts/qa/pjqa.py call screenshot                  # saves a PNG under $PJQA_HOME; open it with Read
scripts/qa/pjqa.py stop                             # always, at the end
```

- Linux only. Offscreen by default; `start --xvfb` runs under a virtual X display instead (screen 1920x1080, or
  `--xvfb 2560x1440` for a large layout; the window keeps its default size unless the app arguments also carry
  `-geometry 2560x1440+0+0`). Never run on the user's display: keys go to the active window.
- Offscreen has no QRhi: 2D/3D scenes and image views draw nothing but a "GPU rendering is unavailable" /
  "Scene3D has no graphics device" banner (`QLabel#scene2dRenderingWarning`, `#scene3dRenderingWarning` in
  `ui_tree`), and `get_status` reports `frames_last_s 0`. No Qt backend renders there: the offscreen platform
  plugin offers none, and the Null backend draws nothing. `pjqa.py start` says so on stderr when it starts
  offscreen. Scene state (`widget_state`, the camera, follow) still works offscreen; for anything you must see, use
  `--xvfb` (llvmpipe, software rendering).
- `start --display :N` runs on an X display you started (a private GPU display), `--display wayland` natively on
  the session's compositor: windows appear there, so the user's own display only when they asked.
- `--app CMD` on `start` or `regress` runs a packaged app instead of `run.sh` (for example `--app "snap run plotjuggler4"` or an AppImage). On `regress`, add `--bundled-plugins` so `# needs: plugins` scripts run against the package's bundled extensions without `--plugin-dir`, and `--xvfb` to exercise software QRhi rendering.
- `--plugin-dir` names a folder of built plugins (CSV, MCAP, Parquet...); without it only built-in features load.
- Arguments after `--` go to the app: `-d <file>` loads data, `-l <layout>` restores plots on it. A file given
  without `-d` opens its loader's dialog, as a user's double-click would.
- `start` returns once the MCP server answers; a load or dialog may still be on its way. Call `ui_tree` until
  the screen settles.
- A fresh `PJQA_HOME` is a first run (no settings). Reusing one keeps the settings an earlier session changed.

## The loop

1. `ui_tree`, read it: one line per widget, `[ref] Class#objectName "text" (flags) WxH`. Flags include
   `disabled`, `checked`, `read-only`, `focus`, `modal`. The modal dialog and open popup come first; windows
   behind it are one line and cannot be acted on.
2. Act: `ui_click` (`double`, `button`, `x`/`y`, `modifiers`), `ui_type`, `ui_key` (`"Ctrl+Z"`, `"Escape"`),
   `ui_drag` (`from`/`to` in one widget's pixels), `ui_wheel`. Target by `ref`, or by `name` (an objectName) when
   exactly one visible widget has it.
3. Check the effect: `ui_tree` again, `get_status` (datasets, time, playing), `screenshot` for anything visual.
   The data tools (`list_topics`, `read_series`...) confirm what was loaded.
4. Refs belong to the latest `ui_tree`. Anything that rebuilds widgets (undo, loading a layout, closing a tab)
   makes them stale: list again.

Pitfalls seen in practice:

- **Drag-and-drop between widgets needs `--xvfb`** (curve list onto a plot, dock moves): offscreen, Qt ignores every
  drop. `ui_drag` from the source widget, with `to` in its pixels (it may lie outside the widget) or `to_ref`. A dock
  docks only when released on a drop icon: they show around the centre of the area under the cursor, about 40 px
  from it. Gestures inside one widget (zoom box, pan, splitters, sliders) work offscreen too.
- `ui_type` appends to what a field holds: `ui_key` `"Ctrl+A"` on it first to replace.
- A `read-only` field ignores typing by design (e.g. `displayTime`, the playback readout).
- Some settings persist instead of entering undo (the toolbar's grid toggle): not every change is undoable.
- Menus: click the menu bar item, then `ui_tree` lists the popup's actions with refs. `screenshot` does not show
  popups or non-modal windows (Diagnostics, a floating toolbox): read them from `ui_tree`. Items made of widgets
  (the Datasets options menu) list as `item ""`: click by ref, and the reply's "landed on" names them.
- A plot area's split and fullscreen buttons show only on hover: `ui_click` the toolbar's `widgetButtons` once,
  then `buttonSplitHorizontal`, `buttonSplitVertical` and `buttonFullscreen` appear in `ui_tree`.
- Wheel zoom and pan reach the undo stack after a short debounce: give such a call `"wait_ms":400` before pressing
  undo, or the undo arrives first.
- `ui_tree` lists dock areas and tabs in creation order, not screen order: check which plot is which by its title,
  and the order of the tabs on screen, with a screenshot. A name that every plot repeats (`qwtCanvas`, `buttonClose`) is refused while two plots show; scripts
  that need one use a single-plot layout.
- Under `--xvfb` the app counts as attended: `-d a -d b -l <layout>` with both files carrying the layout's topics
  opens the which-datasets question at startup; answer it with the UI tools. Offscreen it takes the first dataset.
- Plots fall back to the raster canvas offscreen (no GPU): the GPU plot path is not exercised.
- No tool reports marker rules or the marker regions on a plot: a bug there shows only in a screenshot, so it
  cannot get a regression script. Say so in the fix PR.

## Browser build

The browser (WebAssembly) build has the data tools but not the UI tools. Click, type and look with
Playwright; check results with the same `pjqa.py call`, through a local stand-in for the agent relay.

```bash
# Package once. The pinned toolchains live in the primary checkout (.emsdk, .qt-wasm/<PJ_QT_VERSION>),
# also from a worktree. Browser video needs meson on PATH (`uv tool install meson`).
MAIN=$(dirname "$(git rev-parse --path-format=absolute --git-common-dir)"); source versions.env
source "$MAIN/.emsdk/emsdk_env.sh"
QT=$MAIN/.qt-wasm/$PJ_QT_VERSION
cmake -S . -B build-wasm -G Ninja -DCMAKE_BUILD_TYPE=Release -DPJ_BUILD_TESTS=OFF -DPJ_BUILD_DEMOS=OFF \
  -DCMAKE_TOOLCHAIN_FILE=$QT/wasm_multithread/lib/cmake/Qt6/qt.toolchain.cmake -DQT_HOST_PATH=$QT/gcc_64 \
  -DPJ_WASM_PYTHON_CACHE_DIR=$HOME/.cache/pj-wasm-cpython
cmake --build build-wasm --target pj_app --parallel 8
node scripts/package_wasm.mjs \
  --source build-wasm/pj_app --output build-wasm/deploy --presets resources/wasm-presets

scripts/qa/pjqa.py start --browser build-wasm/deploy   # serves it, starts the relay, prints the URL
```

- Open the printed URL with the Playwright tools (`browser_navigate`). The app takes 10-20 s to boot; it then
  answers `pjqa.py call get_status`.
- `pjqa.py call open_file '{"path":"/abs/file.csv"}'` loads a local file: the relay serves it to the page. Then
  `list_topics`, `read_series`, `screenshot`, `playback`... as on the desktop. `ui_*` tools answer
  "unknown tool": that is the browser build, not a bug.
- Input: the whole app is one canvas, so `browser_snapshot` shows nothing useful. Read positions from
  `browser_take_screenshot`, then click with `browser_run_code_unsafe`:
  `async (page) => { await page.mouse.click(715, 533); await page.waitForTimeout(500); }`. The same function
  does `page.mouse.wheel`, `page.mouse.down/move/up` drags and `page.keyboard.press('Control+Z')`.
  Keys reach the app only while Qt's hidden input holds focus. `pj_app/src/main.cpp` installs a capture-phase
  `pointerdown` workaround for Qt 6.12's `QTBUG-144692` inside `.qt-window`; if a key does nothing, check
  `document.activeElement` (focus dropping to `<body>` on a click inside `.qt-window` is a regression, whereas clicking
  outside `.qt-window` legitimately moves focus away).
- `browser_take_screenshot` refuses an absolute `filename` outside the session folder: pass a relative name.
  Inside `browser_run_code_unsafe`, `page.screenshot({path, clip})` saves a crop anywhere under `PJQA_HOME`.
- File > Load Layout opens the browser's file chooser: click the item, then `browser_file_upload` with the
  absolute path. Save Layout downloads: `page.waitForEvent('download')`, then `saveAs`.
- After anything visible, `browser_console_messages` (level `error`) catches aborts and failed fetches.
- A page opened with `?mcp=` (as `pjqa.py` prints it) skips the welcome dialog. The sample presets are under
  File > Presets: each Open loads a dataset and a layout in one click, the quickest way to plots.
- One browser session at a time: every agent in a Claude session shares the one Playwright browser.
- `pjqa.py stop` ends the server and the relay; `browser_close` closes the page.

## What to report

For each finding: what you did, what you expected, what happened, how sure you are. Attach the steps as a
replay script (below) and the screenshot path. Separate:

- **Bug**: wrong result, crash (`start`'s `app.log` under `$PJQA_HOME`, or the app vanishes), a `pj.audit` line in
  `app.log` (an invariant the app checks at run time and found broken; `run` and `regress` fail on it), lost data, a
  control that does nothing it claims.
- **UX**: works but confuses (no feedback, unclear text, an unlabeled control in `ui_tree`).
- **Tool limit**: the tools could not do it (say which); not a PlotJuggler bug.

Before calling something a bug, reproduce it once more from a fresh `PJQA_HOME`.

## Replay scripts

`scripts/qa/pjqa.py run <file>` replays one step per line and stops at the first failure:

```
# a tool call; it must succeed
ui_click {"name":"buttonPlay"}
# this call must fail
refuse ui_click {"name":"noSuchWidget"}
get_status {}
# the previous result contains this text
expect "playing":true
# ... and not this one
absent "playing":false
# repeat a call until its result holds this text (at most 30 s): a load, a layout, a debounced undo
until ui_plot {"title":"Periodic"} "time : 400.000"
# repeat a call until the number at this top-level key of its JSON result exceeds the first call's (at most 30 s)
grows get_status {} current_time
```

A `#` starts a comment only at the beginning of a line.

Name widgets by objectName in scripts, never by ref (refs change between runs). Assert on what the user reads:
`ui_tree` for widgets, `ui_plot` for a plot's ranges, curves and tracker value box, the data tools for data. A
screenshot is evidence for a human, not an assertion.

`ui_tree` clips a row to 80 characters, and a list shows only the rows in its viewport: filter before asserting
`absent` on long or scrolled text. `expect` / `absent` match the text literally, quotes included: `until ui_tree {}
"Scene3DDockWidget"` never matches `PJ::Scene3DDockWidget`. Check an `absent` once against a state that holds the
text, or it may pass for the wrong reason.

## Regression scripts

`scripts/qa/regressions/*.pjqa` is the suite. Each script starts with its instance's arguments, paths relative to
the checkout, and is replayed in a fresh instance:

```
# app: -d tests/wasm/fixtures/signals/data.csv -l tests/wasm/fixtures/signals/layout.pj4.xml
# needs: plugins
```

```bash
scripts/qa/pjqa.py regress --plugin-dir <plugins>       # all of them: a PASS/FAIL/SKIP table, exit 1 on a FAIL
scripts/qa/pjqa.py regress scripts/qa/regressions/smoke.pjqa
```

- A script marked `# display: xvfb` always runs under a virtual X display (it drags between widgets).
- Without `--plugin-dir` or `--bundled-plugins`, scripts marked `# needs: plugins` are skipped. The CSV loader of a release is enough for
  the signals fixture: `gh release download data_load_csv/v<version> -R PlotJuggler/pj-official-plugins` and unzip.
- A failed script keeps its instance's home (`app.log`, screenshots); the table prints its path.
- `pjqa.py start` returns before a `-d` / `-l` load finishes: open with an `until` on the state the script needs.
  Use `until`, not `expect`, after anything the app finishes later (a seek reaches the tracker within ~33 ms, an
  undo after its debounce).
- Small fixtures of its own go in `scripts/qa/regressions/fixtures/`.
- Run the suite before handing back a change that touches what a script covers, and after each QA session.

## Charters

Pick one per session, stay within it, stop after about 30 minutes or 150 tool calls:

1. **Load and look**: load the signals CSV through the Load button and its dialog; expand the tree; change the
   CSV dialog's options (time axis, delimiter) and reload.
2. **Plots**: with the signals layout, zoom (box, wheel), pan, undo/redo each, link and unlink X, close and
   reopen a plot area, add a tab, rename it, drag it to another position, close it, undo.
3. **Playback**: play, pause (button and Space), loop, speed and step scrubbers, slider seeks; time offset and
   clock time buttons.
4. **Dialogs**: every menu entry; Escape and Cancel on each dialog; Preferences: change, cancel, reopen.
5. **Layouts**: save the layout, start fresh, load it back; compare with screenshots.
6. **Browser**: the sample presets under File > Presets (each Open), a CSV through `open_file`, plots, zoom
   and undo, playback, a layout reload; console errors after each step.

## A full QA pass ("do QA")

When asked to do QA or to test with the QA agent, without a narrower charter:

1. Build the checkout under test: `./build.sh` (desktop) and, for the browser, the package above. Use a
   plugin folder for the desktop (`--plugin-dir`, e.g. pj-official-plugins' `build/all/Release/bin`).
2. Start `qa-engineer` agents in one message: one per desktop charter (1-5), each with its own `PJQA_HOME`
   under the scratchpad, plus one with the browser charter (6). Give each the checkout path and, for the
   browser one, the package path. Pass `model:` explicitly:
   - **A release pass** runs every charter twice, once on `opus` and once on `sonnet`. Over ten charters run on
     both, the two models found mostly different bugs (opus 22, sonnet 16, 7 in common, 31 in all), and either
     one alone would have missed the worst bug the other found. Sonnet's cost per charter was about the same as
     opus', because it used more tokens and more tool calls.
   - **A quick pass** runs `opus` only.
   - Start concurrent app instances a few seconds apart so they do not contend on CPU spikes at launch.
3. Check every reported **Bug** yourself against the code and its replay before acting on it; drop artifacts.
   Check it against current `origin/main` too (`git log origin/main -- <area>`): a pass runs on a fixed build,
   and a bug may already be fixed on main.
4. Report a table: charter, bugs, UX notes, tool limits.
5. Fix each confirmed bug as below.

## Fixing what a pass found

- **One PR per effort, one commit per area:** the confirmed bugs of one pass go in one PR (each PR runs the full CI
  on every platform), each fixed test first: follow `fix-red-first` (including `scripts/ci/fail_on_base.sh`) and `ship-check`: a
  unit or GUI test that fails before the fix, plus a script in `scripts/qa/regressions/` that asserts the user-visible
  result (`expect` / `absent` on `ui_plot`, `ui_tree` or a data tool) and fails on the build before the fix. When no
  tool can see the state, the PR says so.
- **Each fix PR runs the `plotjuggler-pr` skill** (cleanup, independent reviewer, its PR template). Its
  Screenshots section takes the QA agent's shot of the bug as "before" and a `screenshot` replaying the same steps on
  the fixed build as "after"; skip it, and say so, when the result is a tool reply or a data value. In one pass the
  reviewer found a real defect in the first version of four fixes.
- **Fix the root cause in the shared mechanism**, not where the symptom showed, and say in the PR which other paths
  the fix covers. Skip contrived inputs: they get a line in the report, not a PR.
- **Host or plugin:** when either could hold the fix, count who each one reaches. A plugin fix reaches every
  PlotJuggler 4 user once the plugin is released; a host or SDK fix reaches only new app versions, and an SDK change
  also needs an SDK release first.
- **A plugin persists a choice by name or by the file it was made for, never by position.** A column index or a
  selection saved for one file and pre-filled for the next picked the wrong data in three loaders at once.
- **A plugin fix adds its CHANGELOG bullets under `## Upcoming`** and leaves the plugin's version alone; the version
  changes only when the user asks for that plugin's release (pj-official-plugins' `CLAUDE.md`, Release Process). List
  the plugins with unreleased Upcoming entries in the pass report, so the user can decide what to release.
- **PR bodies:** write the body to a file with a quoted heredoc (`<<'EOF'`), then pass it with `--body-file`, or
  with `gh api -X PATCH .../pulls/N -F body=@file` for an update. Backticks inside an unquoted heredoc or a
  `-b` string run as shell commands.
- **Test the tree that will land.** Two PRs that were each green broke `main`'s build together: one changed an API
  that the other's new test called. With several PRs ready, run one merge train instead of a CI round per PR:
  - cherry-pick every PR, in merge order, onto `origin/main` in an integration branch (`ci/<name>-train`); push it and
    `gh workflow run` the PR workflows (Linux, Windows, macOS, WASM CI) on it;
  - merge the PRs in that order once the train is green, each with its own checks green, and no other merge reached
    `main` in between;
  - after the last merge, `git diff <train> origin/main` must be empty: the tested tree is the merged one. If
    anything else merged first, rebase and run CI again.
