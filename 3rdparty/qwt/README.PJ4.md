# Qwt — external dependency (not vendored)

No Qwt sources live in this repo. The `plotjuggler_qwt` target in
`3rdparty/qwt/CMakeLists.txt` provides them one of two ways:

- **Default (Conan / `./build.sh` path)**: CMake `FetchContent` downloads the
  **official Qwt release, unmodified** (the URLs and SHA-256 are pinned in that file: the
  [PlotJuggler/Qwt](https://github.com/PlotJuggler/Qwt) mirror first, SourceForge second), at configure time and compiles
  the plot-widget subset as a static library. The subset leaves out the
  `QOpenGLWidget` canvases (`QwtPlotOpenGLCanvas`, `QwtPlotGLCanvas`): PJ4
  plots on `PlotRhiCanvas` or the raster `QwtPlotCanvas`, so `plotjuggler_qwt`
  links no `Qt6::OpenGL` / `Qt6::OpenGLWidgets`. (The packages still ship both:
  `Qt6UiTools`, which `pj_dialog_host` uses, depends on them.)
  - The download is cached per build tree; a fully offline first configure can
    point `FETCHCONTENT_SOURCE_DIR_QWT_UPSTREAM` at a pre-extracted tarball.
- **`-DPJ_SYSTEM_QWT=ON` (conda / Nix path)**: links the environment's
  prebuilt `qwt` package (used by `packaging/conda/build.sh` against the pin in
  `packaging/conda/recipe.yaml` and by `packaging/nix/package.nix` against
  `qt6Packages.qwt`; no `pixi.toml` task sets it while conda-forge has no qwt
  build for the pinned `qt6-main` minor, so pixi uses FetchContent). That
  library is the full upstream build, OpenGL canvas included, so this path still
  links `Qt6::OpenGL` and `Qt6::OpenGLWidgets`, and
  `3rdparty/qwt/CMakeLists.txt` checks that the found `QWT_VERSION_STR` matches
  the expected `6.3.` minor. On Windows, where conda-forge's qwt is a DLL,
  `PJ_SYSTEM_QWT_DLL` (ON by default) defines `QWT_DLL` so its exports are
  dllimported (note: `pixi.toml` currently keeps Windows on the static
  FetchContent build to avoid `QwtSeriesData<QPointF>` `LNK2005` collisions).

Qwt is licensed under the Qwt License 1.0 (LGPL-derived); the license text
ships inside the release tarball (`COPYING`) and the conda package.

**Policy: never patch Qwt sources**, so an upgrade is a version bump. PlotJuggler-specific behavior lives in the
application:

- Axis tick-label formatting (`QwtAbstractScaleDraw::label` override):
  `pj_plotting/widget/.../PlotScaleDraw.{h,cpp}` (and a local twin in
  `pj_dialog_host/src/chart_preview_widget.cpp`).
- The "Lines and Dots" curve style: `pj_plotting`'s `PlotCurve` draws
  `QwtPlotCurve::Lines` plus one batched, pixel-weeded `QwtPointMapper` +
  `QwtPainter::drawPoints` pass (avoiding `QwtPlotCurve::drawDots`, which skips
  weeding under antialiasing; `PlotRhiCanvas` builds the same square dots as
  geometry).
- Qwt 6.3 rounds mapped coordinates to `int` on a raster painter (Lines under
  `FilterPointsAggressive`, Steps, Sticks, the pixel-weeded points path):
  undefined past the `int` range (a sample far off a deep zoom). `PlotCurve`
  draws such a run's Lines without `FilterPointsAggressive`, its Steps and Sticks
  with `QwtPainter::setRoundingAlignment(false)`, and its dots unweeded. Re-test
  on an upgrade with `PlotCurveFarSample`.

To upgrade Qwt: bump the URL + SHA-256 (and, on a minor bump, the `"6.3."`
`QWT_VERSION_STR` guard) in `3rdparty/qwt/CMakeLists.txt`, re-check the source
list against upstream's `src/src.pri`, and align the conda-forge pin in
`packaging/conda/recipe.yaml` (and `qt6Packages.qwt` compatibility in
`packaging/nix/package.nix`).
