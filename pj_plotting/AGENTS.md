# pj_plotting

Qwt-based plotting module: time-series plots, dockers, zoomers, trackers, legends, the curve editor, the filter editor
panel and the GPU plot canvas (`PlotRhiCanvas`). It also owns the plot-area State Transitions family (not Qwt):
discrete-series state strips for string, integer and bool fields and for floats holding only whole numbers, through the
`StateSeriesAdapter` reader in `core/` and the `StateTransitionsController` / `StateTransitionsDockWidget` binding in
`widget/`, over the reusable `StateTransitionsView` from `pj_widgets`. How the designs that span several classes work:
[docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md). Each header's doc-comment owns its API contract.

## Layout

```
pj_plotting  ──►  pj_plotting_core  ──►  pj_runtime + pj_datastore + pj_base
   │                   └──►  Qwt (external, never patched: 3rdparty/qwt/README.PJ4.md)
   └──►  pj_runtime, pj_scripting, pj_widgets, ADS (`qt_advanced_docking`), Splot's scene and interaction tools
         (`splot_scene`, `splot_interaction`), Qt Widgets/Gui/Xml
         (private: pj_datastore, Qt6::GuiPrivate)
```

- `core/` (no Qt Widgets): `CurveStats` (a curve's statistics over the visible range or the whole series, read from the
  datastore for `PlotStatsPanel`), `PlotSeries.h` (`PlotSeries`, the samples of a curve, and the list-backed
  `PlotPointSeries`), `DatastoreCurveAdapter` (a `PlotSeries` over `pj_datastore::DataReader`),
  `FilteredCurveAdapter` (a `proc::DataProcessor`'s output: the Filter Editor preview), `PointSeriesXY`,
  `StateSeriesAdapter`, `RevisionedSeries.h` (the content-revision contract the canvas caches on), `PlotXml.h` (the
  plot-XML vocabulary shared with `pj_app`'s layout passes).
- `widget/`: the Qt/Qwt widgets. Plots: `PlotWidgetBase`, `PlotWidget`, `PlotCurve`, `PlotZoomer`, `PlotPanner`,
  `PlotMagnifier`, `CurveTracker`, `PlotLegend`, `PlotMarkersItem`, `MarkerPainter` (shared marker painting, also used
  cross-module by `pj_dialog_host`), `PlotScaleDraw`, `PlotSampleReducer` (screen-space extrema reducer and dash
  path-offset annotator), `PlotRhiCanvas` (private implementation in `widget/src/PlotRhi*`, shaders in
  `widget/shaders/`). Docking: `PlotDocker`, `TabbedPlotWidget`, `DockWidget`, `DockToolbar`, `PlotFocusOverlay`,
  `CustomWidgetSupport`. Panels: `CurveEditor`, `XYCurveDialog`, `FilterEditorPanel`, `ParameterForm`,
  `PlotStatsPanel`, `PlotYRangePanel` (the plot page's Y Range rows), `StateTransitionsController`, `StateTransitionsDockWidget`.
- `tests/` (gtest runners and the QRhi render harness), `benchmarks/` (`PJ_BUILD_DEMOS`).

Derived series reach this module as ordinary datastore topics through the catalog
([docs/derived_objects/ARCHITECTURE.md](../docs/derived_objects/ARCHITECTURE.md) "Series", "Scene integration").

## Invariants

- **Qwt is never patched.** PJ-specific behaviour lives here: `PlotScaleDraw` (fixed-notation tick labels on every axis;
  with the date-time toggle on, a time plot's X axis swaps to `PlotTimeScaleDraw` + `PlotTimeScaleEngine`, a seconds
  adapter over Qwt's millisecond `QwtDateScaleEngine`, through `PlotWidgetBase::setTimeLabelFormat`) and the "Lines and
  Dots" style (`PlotCurve::drawCurve`: Lines plus one batched, pixel-weeded `QwtPointMapper` + `QwtPainter::drawPoints`
  pass, avoiding `QwtPlotCurve::drawDots` which skips weeding under antialiasing; `PlotRhiCanvas` gets
  `PlotCurve::dotWidth()` through its scene and draws the same dots as geometry), and a run mapped past the int range
  drawn without Qwt's int rounding (undefined there). A patch under `3rdparty/qwt/src` breaks the pinned-release build.
- **Only this module uses Qwt types** (and `ChartPreviewWidget` in `pj_dialog_host`, with its test): other modules and
  the behaviour tests read and restyle curves through `PlotWidgetBase::CurveInfo`, name series as `PlotSeries` /
  `PlotPointSeries`, and read the axes, the legend and the value box through the accessors of `PlotWidgetBase` and
  `PlotWidget`. A Qwt type outside ties that caller to the item the widget draws with. `CurveInfo::curve` is for this
  module and its render tests. The exceptions:
  - by class name only: the `QwtPlot { }` selector in `resources/stylesheet_{light,dark}.qss` and in
    `pj_app/src/DebugUi.cpp`, whose colour is `theme::Diagnostic::QwtPlot` in `pj_widgets`. They stop matching if the
    plot's class changes, with no build error;
  - the tests here that read Qwt directly, because they test the Qwt side: `plot_scale_draw_test`,
    `plot_curve_nonfinite_test`, `plot_curve_far_sample_test`, `legend_text_diagnostics_test`,
    `plot_rhi_geometry_test`, `plot_rhi_render_test`.
- **The steps of a replot keep their order:** each axis takes its range and then announces it (`visibleYRangeChanged`,
  `visibleXRangeChanged`), the curves are told the window, `beforeCanvasReplot` runs, the canvas is asked to paint.
  Trackers sampled before the curves hold the window show the previous view. `plot_replot_order_test` fails when two
  steps swap.
- **Curve adapters never decimate.** Point reduction happens at paint time (Qwt's weeding, `PlotCurve::drawCurve`, the
  canvas reducer); decimating in an adapter breaks zoom.
- **A series the canvas should cache is a `RevisionedSeries` and calls `bumpContentRevision()` on every change** to
  what it serves (commit, clear, display-offset move, filter change, new rect of interest). A missed bump draws stale
  curves and leaves a stale tracker value box (the tracker re-samples when a revision moves); plain Qwt data rebuilds
  the curve layer and re-samples the tracker on every replot. Tracker-only updates go through
  `PlotWidgetBase::replotOverlays()` so the curve layer is not rebuilt.
- **The zoom-out extent reconciles against its inputs** (`PlotWidgetBase::maxZoomRect`, `zoomLimitInputs`): at every
  replot and on every read, never on an announcement. An input the key leaves out leaves Zoom Out, the wheel-out clamp
  and the linked zoom-out union stale until another input moves.
- **Keep the `Preferences::use_opengl` gate** ("GPU canvas", `--disable-opengl`), which selects the raster
  `QwtPlotCanvas` on desktop; the browser always uses `PlotRhiCanvas`. Reasoning, not measured here: software-raster
  rendering is CPU-heavy, so do not drop the GPU default without measuring.
- **Do not make the plot canvas a `WA_NativeWindow` inside Qt-Advanced-Docking:** it was found to break the dock layout
  (not re-verified).
- **Vendored ADS menus stay unreachable in the browser.** ADS opens its tab, title-bar and auto-hide-tab menus with `QMenu::exec()`, which aborts the browser build. They never open because `PlotDocker`'s `HiddenTitleBar` is forced invisible (the tabs and title-bar menu live inside it; `DockToolbar` forwards mouse events to it, never context-menu events) and auto-hide is never enabled (`CDockManager::AutoHideFeatureEnabled` is off by default, so no `CAutoHideTab` exists). Showing the ADS title bar or enabling auto-hide needs those menus replaced first.
- **Never enumerate docks with `ads::CDockManager::dockWidgetsMap()`:** every PJ4 `DockWidget` uses the ADS object
  name `"Plot"`, so `dockWidgetsMap()` collapses a multi-dock tab to one entry; enumerate through
  `openedDockWidgets()` or `dockArea(i)->dockWidgets()`.
- **Synchronous invalidation before dataset replacement:** curves and state adapters holding cached datastore state
  connect to `SessionManager::datasetAboutToBeReplaced` with `Qt::DirectConnection` so they clear inline before
  chunks are detached or swapped (a queued slot allows a paint to read stale data).
- **`PlotRhiCanvas` never sees Qwt:** it draws a `splot::Scene` (`3rdparty/splot/scene/`), and only
  `widget/src/PlotRhiQwtScene` fills one from the `QwtPlot`, every frame. Whatever a canvas must draw or notice goes
  through the scene: a property left out of it is not drawn, and one left out of the keys (`computeEnvKey`,
  `computeCurveKeys`) draws stale curves. Item ids and `SeriesData::identity()` are the addresses of the Qwt objects,
  never of the per-frame wrappers, or every frame rebuilds the curve layer.
- **`PlotZoomer`, `PlotPanner` and `PlotMagnifier` never see Qwt:** they derive from Splot's tools
  (`3rdparty/splot/interaction/`) and reach the plot through a `splot::PlotView`, bottom X and left Y only;
  `QwtPlotView` is the one over a `QwtPlot`. The view must outlive the tools, which die with the canvas.
- **Reflective `PlotRhiCanvas::replot()` slot:** `QwtPlot::replot()` invokes `QMetaObject::invokeMethod(canvas,
  "replot")` by name; renaming or changing the signature of `public slots: void replot();` compiles cleanly and
  silently breaks every GPU plot repaint.
- **`PlotWidgetBase::canvasWidget()` is unstable across GPU fallback:** desktop `fallBackToRasterCanvas()` replaces
  and deletes `PlotRhiCanvas`, so never cache `canvasWidget()` pointers and register canvas/axis event filters via
  `installHoverFilter()` (not `canvasWidget()->installEventFilter()`). Keep `PlotWidgetBase::eventFilter` installed
  *after* the interaction tools (Qt runs filters last installed first), or a press on a legend entry also starts a zoom
  rectangle. Enabling a tool installs its filter again, in front of the others: call `installCanvasFilters()` after it,
  as `setZoomEnabled()` and the fallback do.
- **QRhi canvas:** a text resource never survives `releaseResources()` (a GPU reset or context teardown reuses it
  stale); set the viewport after binding each pipeline (Vulkan draws nothing otherwise); `renderFailed()` can fire
  inside `render()`, so a receiver that replaces the canvas connects queued (the swap deletes the canvas under the
  signal). To capture the canvas use `grabFramebuffer()` / `grabPresentedFrame()`: `QWidget::grab()` cannot capture
  QRhi content.
- **Shader edits** re-bake the `.qsb` packs with the pinned `qsb` (`widget/shaders/bake.sh <qsb>`) and commit both, or
  the WASM configure's byte check fails.
- **Marker time frames:** the `__all__` marker family lives on `kAllDatasetsMarkerDataset` in the display frame, so
  map it through the global time origin only, never a dataset's alignment offset, or its markers shift with the
  dataset.
- **The runtime owns marker naming:** recognize marker topics through `pj_runtime/MarkerTopics.h` (`markerTopicsOf`,
  `scanMarkerTopics`, `publishedMarkerScopes`), never by parsing topic names. The plot knows no engine: the host feeds
  `setMarkerStatus` / `setSeriesStatus` plain data.
- **A time axis persists in absolute time**, with integer-nanosecond edges (`left_ns` / `right_ns`) as the authority and
  an explicit `x_basis`; display-relative seconds would restore the wrong window under another display offset.
- **`TabbedPlotWidget::forEachDocker` / `findDocker`** enumerate the docker tabs in one pass; an index loop over
  `dockerCount()` / `dockerAt()` is quadratic (each is a linear scan).
- **The XY keep-ratio fit only widens an axis**, so it always starts from the requested view
  (`PlotWidgetBase::applyRectKeepingRatio` keeps it), re-fitted on every plot resize and persisted through
  `requestedView()`. Fitting or saving the axes as shown instead zooms out a little on each resize, and a layout
  restored at startup or under another window shape comes back wider. The fit also starts from the requested view's
  tick labels and repeats until the canvas settles: the labels change the axis width, so near a tick-step boundary
  the labels shown before would pick between two fits, or none would settle.
- **A new curve takes a palette colour no curve of its plot uses yet; once every colour is in use it takes the
  least-used one, lowest index first** (`plot_xml::freePaletteIndex` in `PlotXml.h`, over the curves' pens, so
  restored and user-picked colours count). Both halves are intended: the session counter and `CurveColorRegistry` know
  only what they handed out and a layout restore sets colours without them, so a plain counter repeats a restored
  colour; and a fixed slot on exhaustion paints every further curve the same colour, where the least-used rule spreads
  the repeats evenly. A colour the registry remembers for that curve is honoured as it is.
- **`PlotWidget` and `StateTransitionsDockWidget` parse their XML once, in `parseState`**, which xmlLoadState and
  xmlValidateState share, and every attribute xmlSaveState writes is read there through a reporting reader
  (`pj_runtime/XmlStateOptions.h`, `widget/src/ReportedXml.h`): an attribute read any other way is missing from the
  options the MCP `widget_state` tool serves. `widget_state_options_test` fails on an unreported saved attribute.
- **`visibleXRangeChanged`** reports every move of the time axis; `rectChanged` drives the zoom link only.
- **Object-dock drop hover** consults `IDataWidget::canAcceptObjectTopic` before accepting a catalog drag, so a view's
  payload-dependent refusal shows in the cursor. "Open Settings" / "Close Settings" in an object dock's context menu
  emits `settingsPanelToggleRequested` through `PlotDocker`; the host-supplied visibility query picks the label.
- **A dock's state goes through `DockWidget`'s `IDataWidget` calls**, which forward to the plot or object widget it
  hosts; a load a user action makes (a paste, an MCP `set_widget_state`) goes through `DockWidget::applyState`, which
  adds `finishRestore` and the first-topic seeding of an empty click-created object widget. A caller branching on plot
  versus object itself skips that seeding, and streaming playback is not seeded.
- **pj_plotting stays agnostic to scene families:** placeholder icons and drops go to the shell through
  `objectFamilyRequested` and the object-widget factory; the shell alone maps families to kinds.

## Cross-module rules

- A sibling of `pj_custom_widgets`, `pj_log`, `pj_scene2D/widgets` and `pj_scene3D/widgets`: they never depend on each
  other.
- Shared runtime state flows through `pj_runtime::IDataWidget` (so `PlaybackEngine` drives tracker updates without
  coupling to plot internals).
- A reusable Qt control that could serve another widget family goes in `pj_widgets`, not here.

## Tests

`PJ_BUILD_TESTS` enables, through `pj_add_test_runner` (one process per case, runner name as the ctest prefix):

- `pj_plotting_core_tests` (shared `QCoreApplication` main): the core adapters.
- `pj_plotting_widget_tests` (shared `QApplication` main, with `pj_resources`): widgets, docking, filter editor,
  markers.
- `plot_rhi_render_test`: the canvas against Qwt's own QPainter rendering on every backend of the platform plus
  `.opengl_dpr2`. It needs a real QPA in `QT_QPA_PLATFORM` (`./test.sh --display`: a private Xvfb on Linux), skips on
  `offscreen` and fails instead under `PJ_REQUIRE_GPU_TESTS=1`
  ([docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md) "Render tests and benchmarks").

```bash
./test.sh -R '^pj_plotting_(core|widget)_tests\.'
```

## Docs

- [docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md): core adapters, markers on a plot, `PlotRhiCanvas`, docks and
  persistence, render tests and benchmarks, known gaps.
- [docs/TECHNICAL_NOTES.md](./docs/TECHNICAL_NOTES.md): measurements and platform findings behind the choices.
