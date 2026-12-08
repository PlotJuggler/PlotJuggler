# pj_plotting technical notes

What was observed, measured or reasoned behind the current code, with the conditions where they were recorded and the
change that would make it worth looking again. How the code works is in [ARCHITECTURE.md](./ARCHITECTURE.md). The
canvas performance baseline is in `pj_scene3D/docs/TECHNICAL_NOTES.md` "Performance baseline".

## Window cache

- **Observed (profiles, no numbers kept):** re-walking the engine on every zoom or pan step was the top GUI-thread cost
  while zooming, and resolving the display offset per sample (two `DataEngine` lookups each) dominated per-curve paint
  cost.
- **Measured (2026-12-07, i7-13700H, Release, one core, a local bench over one float64 series of 1M rows):** a full
  window rebuild took 42 ms on the GUI thread through `SeriesCursor::forEach`, and 10.6 ms through
  `SeriesCursor::forEachRun`, which decodes a chunk's run of rows in bulk.
- **What the code does:** `DatastoreCurveAdapter` materializes the visible span widened by one span per side and
  re-narrows it by binary search, and caches the display offset until an invalidation. A commit that only appended in
  order is absorbed in place. Both the rebuild and the absorb copy with `forEachRun`.
- **Re-test:** when the adapter's read path or the engine's per-sample cost changes.

## Max zoom area on a layout restore

- **Measured (2026-11-18, i7-13700H, offscreen, `UndoRedoLatencyBenchmark` in `pj_app`'s history tests, `PJ_BENCH=1`):**
  `updateMaximumZoomArea` read every sample of every curve (`SeriesReader::bounds`). Recomputed on every curve change,
  a restored plot of n curves read about n(n+1) series: an undo of 16 plots of 5 curves of 100k samples took 1.74 s,
  69% of it in this recompute.
  Suspending the recompute during the curve swap and recomputing once brought the same undo to 0.83 s.
- **What the code does:** no suspension. `bounds` answers whole chunks from their statistics (pj_datastore
  TECHNICAL_NOTES "Series bounds"), and the extent reconciles at each `addCurve` replot ("Zoom-out extent reconcile
  key": no slower than one recompute at the end, measured on 16 plots of 5 curves).
- **Re-test:** if a restore of many curves per plot gets slow, or `bounds` reads every sample again.

## Zoom-out extent reconcile key

- **Measured (2026-12-08, i7-13700H, Qt 6.12.0, offscreen, Release, a throwaway gtest; three runs each, other host jobs
  running):** one shown plot of 8 curves of 10k samples. Building and comparing `PlotWidgetBase::zoomLimitInputs()`
  with nothing changed costs 0.17 to 0.33 µs per replot or `maxZoomRect()` read. Following a live stream (600 ticks of
  2 samples per curve, `notifyIngest(live)`: `resetZoom` and the replot) took a median of 572 to 586 µs per tick,
  against 577 to 618 µs with the explicit recompute it replaced. Loading the state of a plot of 5 curves of 100k
  samples into 16 fresh plots took 20.5 to 20.6 ms with the reconcile at each `addCurve` replot, against 20.3 to
  20.7 ms with the recompute suspended until the end.
- **What the code does:** compares the key at every replot and every `maxZoomRect()` read, recomputes only when it
  moved. Hidden plots reconcile too, unlike the trackers: the key's 0.17 to 0.33 µs is about a thousandth of a tracker
  re-sample's 190 to 310 µs on the same machine ("Tracker reconcile key"), and the recompute it guards ran at every
  commit on hidden plots before the reconcile (reasoning, not measured: no slower now).
- **Re-test:** if `boundingRect()` stops being cached by an adapter, since the key reads it on every replot.

## Tracker value box text

- **Measured (2026-11-22, i7-13700H, Iris Xe, Qt 6.12.0, `perf` during looping playback):** as a rich-text `QwtText`
  the value box cost a `QTextDocument` layout for every size query and every draw: one in
  `CurveTracker::setPosition` and three in the canvas's text-layer rebuild, per plot and playback tick. The two
  together were 5.9% of a core of GUI-thread CPU for three plots holding nine curves, and 3.7% for three plots of one
  curve each.
- **What the code does:** the label is a `QwtText` of a format of its own (`widget/src/TrackerTextEngine.h`): rows of
  one colour each, sized and drawn from font metrics. The same two layouts cost 1.8% and 1.6% of a core.
- **Re-test:** if the value box needs more than one colour per row or a proportional layout: measure before going back
  to rich text.

## Tracker reconcile key

- **Measured (2026-12-07, i7-13700H, Qt 6.12.0, offscreen, Release, a throwaway gtest timing `beforeCanvasReplot` and
  `redrawTrackers` with `QElapsedTimer`):** one plot of 8 curves of 10k samples, 600 ticks of 2 samples per curve.
  Building and comparing `PlotWidget::trackerInputs()` costs 1.7 µs per replot on a hidden plot and 5.7 µs on a shown
  one (playback of a static file: no re-sample). A re-sample of both trackers cost 190 to 310 µs, about 60 µs of it
  the two `valuePrecision()` calls, then a fresh `QSettings` read (28 µs each), since cached (below). Following a live
  stream, the plot already re-sampled once per tick, at the axis move; it still does. With a still view and a still
  cursor, new samples now re-sample once per data replot where they used to leave the box stale: about 12 ms of CPU
  per second at 60 Hz, per plot.
- **Measured, hidden plots (same machine and harness):** a chunked file load into plots with a fixed window in a hidden
  container of a shown window, 4 curves per plot, a non-live commit of 250 samples per topic per flush
  (`kFileLoadFlushInterval`). Re-sampling the hidden plots at every commit took 1.65, 3.3 and 4.9 ms per commit for 10,
  20 and 30 plots, against 0.57, 1.05 and 1.54 ms without it: about 110 µs per hidden plot per commit, 2.2 ms (13% of a
  60 Hz frame) for 20 plots. With the skip below: 0.56, 1.04 and 1.53 ms, the cost without the reconcile.
- **Measured, value precision (2026-12-07, same machine, Release, offscreen, a throwaway gtest: one plot of 8 curves
  of 10k samples, 2000 `setTrackerPosition` calls, median of three):** a re-sample cost 129.7 µs while
  `valuePrecision()` read a fresh `QSettings` (16.9 µs per read against the test's small settings file) and 111.8 µs
  with the value cached (about 1 ns per read). `valuePrecision()` now reads the settings once per process;
  `setValuePrecision()` is the only writer.
- **What the code does:** compares the key at every replot, re-samples only when it moved; a plot hidden in a shown
  window skips the comparison until `showEvent`.
- **Re-test:** if the tracker's re-sample gets much cheaper, or if a key input becomes costly to read: the hidden-plot
  skip may then be unnecessary.

## Canvas vertex budgets

- **Reasoning, not measured:** 1,000,000 vertices at 16 B (about 16 MB, plus at most three 4 B indices per vertex) is a
  firm cap against exhausting the 32-bit wasm heap (a few hundred MB shared with Qt, Qwt and the datastore) while still
  far exceeding any legible line density. On desktop 8M vertices (128 MB of vertices and up to 96 MB of indices, on the
  CPU and the GPU each) holds 50 full-density Lines curves on a 4K-wide canvas; the cap only guards pathological symbol
  expansion. Reducer planning leaves a quarter of the ceiling for grids, markers, dash expansion and estimator error.
- **Browser sample mapping:** the 32-bit heap cannot hold a mapped copy of a multi-million-sample series (16 B per
  sample), so the browser maps lazily on every reducer pass. Desktop maps each curve once into a scratch that is
  released after a rebuild that grew it past 1 MiB (`kRetainedMappedSamples`).
- **Re-test:** when the wasm heap limit changes or a plot with hundreds of curves is a target.

## Upload in pieces

- **Observed:** on Mesa 26.0.3's `anv` Vulkan driver, buffer copies whose byte count has large prime factors stall CPU
  surface-shape search (36 ms/frame on a 50-curve plot; full numbers and driver details in
  [`pj_scene3D/docs/TECHNICAL_NOTES.md`](../../pj_scene3D/docs/TECHNICAL_NOTES.md#measured-design-choices),
  "Mesa anv buffer copies"), so
  `PlotRhiCanvas` uploads its geometry through `uploadStaticBufferInPieces` (`pj_widgets/GraphicsApi.h`, 64 KiB
  granule) instead of one `uploadStaticBuffer`.
- **Re-test:** on a newer Mesa, with the same upload through `uploadStaticBuffer`.

## Static GPU buffers

- **Reasoning:** the geometry is retained across frames and re-uploaded only on a rebuild, and a Dynamic buffer would be
  host-visible and duplicated per frame in flight on Vulkan, D3D and Metal, so the canvas uses Static (device-local)
  buffers. Not measured against Dynamic.

## Qt and Qwt behaviour the code works around

- **`QwtPlotCanvas` ignores QSS backgrounds** (it paints through a backing store), so the canvas gets a solid palette
  colour resolved from the framework and re-applied on `ApplicationPaletteChange`.
- **A transparent canvas forces a per-paint alpha composite** of the whole canvas, slow in software raster; the canvas
  is opaque with the palette colour (observed, not measured here).
- **`QRhiWidget` reports "No QRhi" on every paint attempt** when no QRhi exists; the plot swaps to the raster canvas
  once.
- **Qt/WASM is Asyncify-free:** nested `QDialog::exec()` and `QMenu::exec()` event loops are unavailable, so the XY
  dialog, the duplicate-name warning and the context menu are heap-owned and opened asynchronously. `QDialog::open()`
  downgrades `ApplicationModal` to `WindowModal`; `show()` keeps the desktop modality without nesting.
- **Qt/WASM switches a raster top-level to its RHI compositor when the first real plot is shown:** the whole window is
  repainted once, after that first frame was submitted, so the raster backing texture is initialized before later
  partial updates; the latch is per top-level window.
- **Grabbing a canvas a layout restore replaced breaks the browser window's rendering** (2026-11-20, Qt 6.12
  WebAssembly, Chromium headless shell 1228): the restore releases the replaced canvas from its dock with no parent,
  hidden until its deferred delete, and a `grabFramebuffer()` there made the window's backing store report a lost
  WebGL device and reinitialize; the renderer then often crashed. Reasoning, not traced: a QRhiWidget with no window
  builds its own QRhi to grab, a second WebGL context. The browser readback probes skip a canvas no longer shown, and
  `PJ::grabPresentedFrame` delivers no image for a widget hidden before its queued grab; its direct grab of a widget
  hidden from the start (the desktop `--screenshot` path) is not reached in the browser. Re-test on a Qt or Chromium
  upgrade.
- **Vulkan records the viewport as dynamic state of the bound pipeline,** so it must be set after every pipeline bind or
  nothing draws.
- **The raster fallback deletes the failed canvas,** so it must not run while a context menu or modal dialog opened from
  one of its events is on the stack (it waits for the popup to close).

## Qt-Advanced-Docking (ADS 5) behaviour the code works around

- **Hiding docks:** `CDockWidget::toggleView(false)` collapses the emptied splitter branches so the survivor reflows; a
  raw `CDockAreaWidget::setVisible(false)` does not and strands the survivor in nested layouts. `toggleView` deletes
  content only under `DeleteContentOnClose`, not the `DeleteOnClose` flag the docks carry, so hidden docks survive to be
  restored.
- **`dockWidgetsMap()` is keyed by object name,** and every PJ4 dock is named "Plot", so it collapses to one entry;
  enumeration uses `openedDockWidgets()` or `dockArea(i)->dockWidgets()`.
- **Focus:** ADS does not move focus to a survivor when the focused dock closes, and does not re-emit
  `focusedDockWidgetChanged` for an already-focused dock; the plot docker does both by hand.
- **Stylesheet:** ADS 5's `FollowPalette` re-applies its built-in stylesheet on every `ApplicationPaletteChange`,
  which a theme switch sends; `PlotDocker`'s constructor disables it via
  `CDockManager::setConfigFlag(DisableStylesheet, true)` and clears `setStyleSheet("")`.
- **Layout restore geometry:** during a restore the docker is not laid out at its final size (a new `PlotDocker` is
  built per tab and restored before it is shown), so `widget->width()` reports placeholder geometry that skews
  pixel-scaled splitter sizes and the splitter later pulls the split toward 50/50. `QSplitter::setSizes` stores
  relative weights and shrinks oversized hints proportionally on first layout, so large common-scale weights reproduce
  the saved ratios.
- **Re-test:** on an ADS upgrade.
