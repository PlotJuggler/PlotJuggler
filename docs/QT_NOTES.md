# Qt version notes (for AI agents and humans)

**PJ4 builds against the Qt version pinned in [`../versions.env`](../versions.env)
(`PJ_QT_VERSION`).** Install it with [`../scripts/install_qt6.sh`](../scripts/install_qt6.sh).

> **Read this if your training data predates ~2025.** Qt 6.9, 6.10, 6.11 and 6.12
> shipped *after* the knowledge cutoff of most current models. If you "know" PJ4
> is on Qt 6.8, that is stale — this file is the delta. Don't reach for a 6.8-era
> workaround for something later Qt fixed, and don't assume an API you don't
> recognize doesn't exist. When unsure about a Qt symbol, check the installed
> headers under `.qt/<PJ_QT_VERSION>/gcc_64/include/` rather than guessing from memory.

## Why 6.12 (LTS)

6.12.0 is the LTS: Qt's cadence is every 4th minor (~2 years from 6.8 on), with 5
years of support. The main channels move together: `PJ_QT_VERSION` in `versions.env`, the
`qt6-main` pin in `pixi.toml`, and `PJ_EMSCRIPTEN_VERSION` (the 6.12 WebAssembly kit
targets Emscripten 5.0.5); `packaging/conda/variants.yaml` intentionally stays on Qt 6.11
(`PJ_QT_MIN_VERSION`) to match RoboStack. Qt 6 keeps source/binary compatibility across the 6.x
series, but `<rhi/qrhi.h>` has no cross-minor guarantee, so a channel never mixes minors.

## What PJ4 actually uses (so you can judge relevance)

PJ4 is a **Qt Widgets** desktop app. It links Widgets, Core, Gui, Network, Xml,
Svg/SvgWidgets, Concurrent, UiTools, PrintSupport (via Qwt), ShaderTools (host `qsb`),
**GuiPrivate** (private headers — version-sensitive), and on WebAssembly **WidgetsPrivate**
(for `pj_app/src/wasm/qt612_rhi_flush_override.cpp` under `PJ_WASM_QT_FLUSH_OVERRIDE=ON`).
Note for any Qt bump: `qt612_rhi_flush_override.cpp` carries a hard `#if QT_VERSION !=
QT_VERSION_CHECK(6, 12, 0) #error` (so even a patch bump to 6.12.1 requires retiring or
re-deriving it), and `scripts/wasm_source_offer.mjs`'s `QT_SHA256` table needs the new
version's tarball hashes. No PJ4 code uses `QOpenGLWidget` outside display tests, and
the Qwt build leaves out `QwtPlotOpenGLCanvas`; OpenGLWidgets is still a required
kit module and ships with the app, because `Qt6UiTools` depends on it (and the
pixi path's prebuilt Qwt links it, see `3rdparty/qwt/README.PJ4.md`).
It does **not** use QML / Qt Quick / Qt Quick 3D, and **not** Qt Multimedia
(video goes through FFmpeg directly).

Graphics — important: **every GPU widget goes through Qt's RHI**: the `pj_scene2D` `MediaViewerWidget`, the
`pj_scene3D` view (its own HDR / SSAO / EDL / AgX passes on `QRhiWidget`) and the
plot canvas (`PlotRhiCanvas`), on the native API (OpenGL on Linux, D3D11 on
Windows, Metal on macOS, WebGL2 in the browser). QRhi changes matter to all
three. The Qt behaviours the QRhi code works around (grab-only frames, the OpenGL
depth resolve and multisample textures, the Metal fallback, `QRhiWidget` pipeline
caches) are in [`pj_scene3D/docs/TECHNICAL_NOTES.md`](../pj_scene3D/docs/TECHNICAL_NOTES.md)
"Qt workarounds", with the Qt version each was found on.

## New APIs worth reaching for (added 6.9–6.11)

Prefer these over hand-rolled equivalents. Names are exact.

**Qt Core**
- `QPainterStateGuard` (6.9, in QtGui) — RAII `save()`/`restore()` for `QPainter`.
  Use it in paint code instead of manual save/restore (easy to leak on an early
  return). Relevant across `pj_plotting`, `pj_scene2D`, custom delegates.
- `QUuid::createUuidV7()` (6.9) — time-ordered (sortable) UUIDs.
- `QHash::tryEmplace()` / `insertOrAssign()` (6.9).
- `QSpan::chop()` / `slice()` (6.9); `QByteArray` implicit → `std::string_view` (6.10);
  `nullTerminate()`/`nullTerminated()` (6.10). Handy in `pj_datastore` / codec code.
- `QFuture::cancelChain()` (6.10) — cancel a whole continuation chain (`pj_runtime`,
  `Qt6::Concurrent`).
- `QThread::setServiceLevel()` / `QThreadPool::setServiceLevel()` (6.9) — OS QoS
  hints; candidate for the image-decode / ingest worker pools.
- `QRangeModel` (6.10) + `QRangeModel::ItemAccess` / `autoConnectPolicy` (6.11) —
  exposes `std::vector` / `std::array` / ranges as a `QAbstractItemModel` **for
  Widgets too**. Kills boilerplate in model adapters.
- `QSortFilterProxyModel::beginFilterChange()` / `endFilterChange(Direction)`
  (6.9/6.10) — cheaper, finer-grained than `invalidateFilter()` (which is
  deprecated for Qt 6.13+). Relevant to catalog/curve-tree filtering.

**Qt GUI / painting**
- `QPainterPath::setCachingEnabled()` / `trimmed()` (6.10).
- `QColorSpace` four-primary get/set (6.9) — useful for the scene3D HDR/AgX color
  management.
- `QImage::flipped()` / `flip(Qt::Orientation)` (6.9).

**Qt Widgets (item views — PJ4 has big curve trees / catalogs)**
- `QHeaderView` rewritten for **huge models** with much lower memory (6.9).
- `QAbstractItemView::updateThreshold` (6.9) — batch full-view updates above a
  row threshold instead of per-row repaints.
- `QAbstractItemView::keyboardSearchFlags` (6.11); `QComboBox::labelDrawingMode`
  = `UseDelegate` (6.9).
- `setSupportedDragActions()` on `QListWidget`/`QTableWidget`/`QTreeWidget` (6.10);
  `QAbstractItemDelegate::handleEditorEvent()` default (6.10) — relevant to the
  custom curve-tree drag-drop / delegates.
- `QDockWidget::dockLocation`, `QStackedWidget::widgetAdded()` (6.9).

**Qt Network** (marketplace / streaming paths)
- Per-request TCP keep-alive on `QNetworkRequest` (6.11; default idle close after
  2 min); `QSslCertificate::fromFile()` (6.10).

**QRhi** (matters for every GPU widget: Scene3D, Scene2D, the plot canvas)
- D3D11/12 vblank watcher thread → lower CPU/latency (6.9); integer & depth
  texture formats (6.9); `QRhi::enumerateAdapters()` (6.10). Mostly Windows-side
  but the RHI path is shared.

## Deprecations & removals — act/avoid

- **Qt Charts is deprecated since 6.10** (migrate-to-Qt-Graphs messaging) and is
  **removed in Qt 7**. PJ4 does not use Qt Charts: `pj_dialog_host`'s
  `ChartPreviewWidget` (behind the dialog-protocol chart API `setChartSeries` /
  `onChartViewChanged`) draws with **Qwt** (`plotjuggler_qwt`). **Do NOT** reach for **Qt Graphs** as the
  replacement — its 2D path renders via Qt Quick Shapes / `QQuickWidget`, which
  would drag QML into a pure-Widgets module. Qwt (already used by `pj_plotting`)
  is the project's charting tool.
- **XRender X11 native painting engine removed (6.11)** — only relevant if built
  with `-xcb-native-painting`. PJ4 isn't; no action.

## Build / toolchain floors (don't trip on these)

- **CMake ≥ 3.22** required by Qt since 6.9. PJ4 keeps `cmake_minimum_required` at
  **3.22** on purpose — the Ubuntu 22.04 CI runner ships CMake 3.22.1, exactly at
  the floor. Don't bump the requirement past 3.22 (see the note in
  `.github/workflows/windows-ci.yml`); don't drop a runner below it either.
- **glibc floor raised 2.28 → 2.34** (6.10): official Linux Qt binaries (what
  the repo install script fetches via aqt) are built on RHEL9. So a PJ4 binary built
  against them needs **glibc ≥ 2.34 (≈ Ubuntu 22.04+)** to run. Matters for
  *shipping* to end users, not for the dev box.
- **Private modules need their own component**: `find_package(Qt6 COMPONENTS
  GuiPrivate)` (6.10). PJ4 links `Qt6::GuiPrivate` — keep that in mind if you
  touch the find_package lines.

## Platform / Wayland behavior changes

- `wl_surface` lifetime now matches the window — it is **no longer destroyed when
  the window is hidden** (6.9). Safer hide/show of docks under Wayland.
- `xdg-toplevel-icon-v1` support (6.9) → `QWindow::setIcon()` actually shows the
  window icon under Wayland.
- Server-side decorations + server-side key repeat + `xx-session-management-v1`
  (6.11).
- **Never show a parentless widget, even briefly.** It becomes a top-level window,
  and Qt requests an `xdg_activation` token (tagged with the app id) for every
  top-level it shows. A window destroyed before the token is used orphans it, and
  GNOME keeps its launch-busy cursor spinning until a timeout. A widget that
  shows itself from a setter (`ElidingLabel`) must check that it has a parent
  first. Diagnose with `WAYLAND_DEBUG=client`: look for `get_toplevel`
  or `get_activation_token` with no matching `activate`.
- The first `QRhiWidget`/`QOpenGLWidget` added to an already-shown window switches
  it from raster to GPU composition, and Qt (6.4+) destroys and recreates its
  native window to do so: on Wayland the window visibly flashes. How PJ4 avoids it:
  [`pj_scene2D/docs/TECHNICAL_NOTES.md`](../pj_scene2D/docs/TECHNICAL_NOTES.md) "QRhiWidget in a raster window".

## House style: string literal suffixes

New code uses the Qt 6 literal suffixes — `u"…"_s` for `QString` (equivalent to
`QStringLiteral("…")`) and `"…"_L1` for `QLatin1StringView` comparisons — via
`using namespace Qt::StringLiterals;` placed after the last `#include` at file
scope, **`.cpp` files only**. Never put that `using` directive at namespace
scope in a header (it would leak into every translation unit that includes it);
headers keep `QStringLiteral`. A trailing `#include "X.moc"` at the end of the
file (required when a `Q_OBJECT` class is defined in the `.cpp`) does not count
as "the last include" — place the `using` line after the top include block,
before the first namespace/code.

## Explicitly NOT relevant to PJ4 (don't chase these)

QML / Qt Quick / Qt Quick 3D (incl. SSGI/SSR/motion vectors), Qt Multimedia &
the PipeWire backend, Qt WebEngine, Qt Canvas Painter, FlexboxLayout, Lottie /
VectorImage, Qt Graphs (the Charts/DataViz successor), Qt XR. These dominate the
6.9–6.12 headlines but touch nothing in PJ4 (pure Widgets + QRhi + Qwt +
FFmpeg). scene3D's photorealism is hand-written QRhi passes, *not* Qt Quick 3D.

## See also

- [`../versions.env`](../versions.env) — pins the Qt version consumed by CMake, scripts, Docker, and CI.
- [`../scripts/install_qt6.sh`](../scripts/install_qt6.sh) — installs the pinned Linux Qt build.
- [`../pj_scene2D/docs/TECHNICAL_NOTES.md`](../pj_scene2D/docs/TECHNICAL_NOTES.md) "QRhiWidget in a raster window" —
  `QRhiWidget` composition switch and lifecycle across docks.
