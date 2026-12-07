# pj_runtime technical notes

What was observed, measured or tried behind the current code, with the conditions and when to look again. How the
code works is in [ARCHITECTURE.md](./ARCHITECTURE.md).

## Catalog rebuilds during a load

- **Observed:** loading a 30-minute ROS 1 MCAP with 117k series, `CatalogModel` rebuilt the whole catalog on most
  flushes (every 50 ms), and the rebuilds took most of the GUI thread. Deferring a rebuild that a commit triggers during
  an open ingest until four times the last rebuild's cost had passed cut GUI-thread CPU from 14.8 to 8.0 s, process CPU
  from 37.5 to 29.8 s and the load from 21.6 to 20.3 s (Linux x86_64, i7-13700H, two runs each).
- **Observed, with the rebuilds deferred:** in a profiled run of that load, the GUI thread still stopped for 150 to
  290 ms about once a second, and for 1.3 s twice near its start (gaps of a 5 ms timer; 6.9 s of GUI-thread CPU in a
  19 s load). The profile put 85% of it under `CatalogModel::rebuildNow`: deriving all 117k items and comparing them
  with the ones before, about 130 ms a rebuild, when a few topics had gained a column; adding the new rows to the
  curve tree, 2.7 s in all, of which 1.7 s finding a group by scanning its siblings (a flattened array makes
  thousands) and 0.6 s sorting the whole tree after each batch; and walking every item for the playback range on each
  progress tick, 6.5 ms a tick.
- **What the code does:** see ARCHITECTURE "`CatalogModel` rebuilds" and "`CatalogModel` rebuild timing";
  `CurveTreeView` adds a batch of rows through an index of the large groups and sorts only the parents that grew. The
  factor of four between a rebuild's cost and the gap after it (rebuilds take at most a fifth of the GUI thread, while
  one costs under 250 ms), its one-second cap (a new topic shows within a second) and the child count from which the
  tree indexes a parent (`kIndexedFrom` in `CurveTreeView::childNamed`) are reasoning: no other values of them were
  measured.
- **Result:** the same load then stops the GUI thread for 30 to 55 ms a rebuild, and for about 0.5 s twice: when the
  first tens of thousands of rows enter the tree, and at the end of the load, whose rebuild derives everything. In the
  two-run benchmark of `pj_app` TECHNICAL_NOTES "File-load flush interval" (runs other than the profiled one above),
  GUI-thread CPU went from 6.1 to 2.5 s and process CPU from 27.0 to 23.3 s; the load time, which the import thread
  sets, stayed at 19.3 s (Linux x86_64, i7-13700H).
- **Re-test:** when the first fill of the tree matters, adding its rows in slices across event-loop turns; and when a
  topic of ~10k columns that gains one is slow, deriving only its new columns (its items are derived whole, about a
  microsecond each).

## Qt's browser network backend keeps every response body

- **Observed (Qt 6.12.0, WebAssembly build):** `QNetworkAccessManager` runs each request through `emscripten_fetch()`
  with `EMSCRIPTEN_FETCH_LOAD_TO_MEMORY`. `QNetworkReplyWasmImplPrivate::downloadSucceeded()` and `downloadFailed()`
  (`qtbase/src/network/access/qnetworkreplywasmimpl.cpp`) copy `fetch->data` into the reply and then set
  `reply->m_fetch = nullptr` without calling `emscripten_fetch_close()`. `QNetworkReplyWasmImpl::close()`, the only
  caller of `emscripten_fetch_close()`, then finds no fetch, so the `emscripten_fetch_t` and its body stay in the wasm
  heap for the rest of the session. A download also peaks at three copies of its body: `fetch->data`, the reply's
  buffer and the caller's `readAll()`.
- **Measured:** opening a preset with a 261 MB recording left the wasm heap at 1084 MiB; a 96 MiB recording downloaded
  and then refused left 96 MiB more in use (`tests/wasm/presets.spec.js`, "a preset recording downloads without
  passing through the wasm heap"); a robot mesh kept its whole body (`tests/wasm/scene3d_url_models.spec.js`, "a URL
  robot mesh leaves no copy in the wasm heap").
- **What the code does:** `browserFetchToFile()` (`BrowserFetch.h`) bypasses Qt: the page's `fetch()` writes each
  chunk into a MEMFS file, which MEMFS keeps as a JavaScript array outside the wasm heap; the SHA-256 is one
  `crypto.subtle.digest` over that array once the body is complete. `pj_app`'s `PresetController` streams preset
  recordings through it (a picked data file is not copied at all: `pj_app`'s `BrowserPickedFile` reads it lazily,
  where Qt's `getOpenFileContent` would hold it whole in a `QByteArray`). Every download that wants the bytes (the
  other preset files; Scene3D's `UrlFetcher` for robot URDFs, meshes and textures) goes through `HttpGet.h`'s
  `fetchBytesWithLimit()`, whose browser side is `browserFetchToBytes()`: no hashing, a scratch file read back into a
  `QByteArray`.
- **Re-test** on every Qt bump: once `downloadSucceeded()` closes the fetch, a `QNetworkAccessManager` download stops
  leaking (it still peaks at the extra copies).

## Browser resident payload pool

- **Observed:** on a 261 MB recording in the browser, playback and seeking cost the same with a 64 MiB pool of resident
  object payloads as with the desktop's 256 MiB.
- **What the code does:** `SessionManager` sizes the browser pool at a quarter of the desktop one, because the wasm
  heap never shrinks and also holds everything else. A single payload larger than the pool is never admitted, so every
  read of it re-fetches it lazily from its source.
- **Re-test** when browser recordings grow well past that size or seeking in the browser is reported slow.

## Time-sliced replay in the browser

- **Observed (Chromium and Firefox):** the browser build runs Qt on the page's main thread (no `PROXY_TO_PTHREAD`). The
  zero-timer between two replay ticks is a clamped nested `setTimeout`, measured at about 5-6 ms after a busy tick, so
  with an 8 ms slice a tick cycle is about 13-14 ms and input and paint run in the gap. A 10 ms slice stalled
  Firefox's page timers for about 100 ms once per replay.
- **Observed (Qt 6.12.0, browser):** a repeating zero-interval `QTimer` stops firing whenever no other timer is
  running: `QEventDispatcherWasm::sendTimerEvents` re-arms the native `setTimeout` only when `activateTimers()` counted
  a fired timer, and that count skips zero-interval timers. On GitHub's ubuntu-22.04 runners in Firefox the replay of a
  30,000-row Luau transform stopped after about 7,000 rows (5 ticks), with the page's own timers still running, in 8 of
  8 runs; on faster machines other timers kept waking it.
- **What the code does:** `DataProcessorService::kMaterializationSliceBudget` is half a 60 Hz frame on every platform;
  a new persistent transform replays one slice inside the create call and the rest from a single-shot zero-timer that
  each unfinished slice starts again (every `start()` registers the timer, which arms the native one).
- **Re-test** when the browser build moves Qt off the main thread, or a browser changes its nested-timer clamping; the
  single-shot form can go once `sendTimerEvents` re-arms after any activation (still unchanged on Qt's `dev` branch).

## A load's flush advance

- **Observed (i7-13700H, Linux, Release, cores 0-9; `FilterFlushCostBench`, an uncommitted harness):** a worker writes
  100 float64 topics through a `DataWriter`, commits every 250 ms and posts `updateIngest` to the GUI thread, as
  `FileLoader` does; N eager filters (catalogue `moving_average` and `derivative`, alternating) read the topics. With
  the advance run whole inside `publishDatasetRows`, the GUI stalled 0.45 s per flush (100 x 1e5 rows, N=10), 2.2 s
  (N=50) and 2.4 s (100 x 1e6, N=50), and the 1e6 load took 54.6 s against 5.5 s with no filter.
- **Tried, sliced with back-to-back 8 ms ticks:** each flush cost 8.2-8.6 ms and the worst stall was 16-18 ms, but
  the 1e6 load still took 49.9 s (plus 3.3 s to settle). The ticks held the engine lock almost all the time and the
  writer, which takes it for every builder it fits (`DataWriter::getOrCreateBuilder`, once per topic per chunk),
  waited behind every one of them.
- **What the code does:** while an ingest is active the ticks are `kMaterializationWriterGap` apart. Measured: worst
  stall 8.3 ms (1e5, N=10 and N=50) and 9.5 ms (1e6, N=50); the loads took 0.79 s, 0.82 s and 10.2 s, then the
  filters settled in 0.55 s, 4.5 s and 42.3 s. Time to settled is unchanged (52.5 s against 54.6 s): the filters'
  work is the same, it now runs beside the load and after it instead of in front of it.
- **Re-test** when the writer stops locking the engine per builder, or the incremental engine moves off the GUI
  thread; with either, the gap may go.

## Staging a marker rule's inputs

- **Observed (i7-13700H, Linux, Release, cores 0-9; `FilterFlushCostBench`, the uncommitted harness of the entry
  above):** 5 threshold marker rules over its file load of 100 float64 topics x 1e6 rows. `readResolvedSeries` copied each input through
  `SeriesCursor::forEach`: about 70 ns per sample, all of it per-sample overhead in the cursor (perf: the value decoded
  twice, a heap step per sample, a whole extra `SeriesReader::size()` pass to reserve). One staging took up to 75 ms;
  the GUI thread stalled up to 316 ms per brake pass and spent 2.9 s of the load staging, and the load took 7.9 s
  against 5.5 s without rules, because the copy holds the engine lock the writer needs.
- **What the code does:** `readResolvedSeries` copies with `SeriesCursor::forEachRun`, one bulk decode per run of one
  chunk. Same load, three runs: one staging 14-16 ms, worst stall 56-61 ms, 0.66 s of GUI time, the load 5.8-5.9 s.
  100 x 1e5 rows: worst stall 35.7 ms before, 5.3 ms after.
- **Not tried:** staging only the rows appended since the last run (`SeriesReader::seriesGeneration`), which would
  take a growing load's staging near zero at the cost of a cached copy per input.
- **Re-test** when rules over long series still stall a load, or the remaining copy shows in a profile; finely
  interleaved chunks (out-of-order ingest) make runs of about one sample, where the run reader is no faster.
