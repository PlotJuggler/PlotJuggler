# pj_runtime

App runtime services and contracts for PlotJuggler 4: the **services seam** between the shell (`pj_app`) and the rest of
the system. Every widget family (`pj_plotting`, `pj_scene2D/widgets`, `pj_scene3D/widgets`) reads from and reacts to
services exposed here; the families are siblings and never depend on each other. Public headers under
`include/pj_runtime/` are the boundary for the shell and the widget modules, and their doc-comments own each API
contract. Subsystem wiring and the non-obvious contracts are in [docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md); the
derived-data design (on-demand, batch and series engines, scheduling, TF) is in
[docs/derived_objects/ARCHITECTURE.md](../docs/derived_objects/ARCHITECTURE.md).

## Invariants

- **No `Qt6::Widgets` usage**, no concrete widgets: headless providers, the agent tools and the tests link this module
  without a GUI. Qt Core, Network and Xml are allowed; anything needing `QWidget` belongs in `pj_widgets` or a widget
  family. (Desktop builds currently inherit `Qt6::Widgets` transitively via `pj_marketplace`, so only the browser build
  enforces this at compile time.)
- **Host code stays domain-neutral**: no plugin-specific terms or per-plugin policy; mechanisms are generic and plugins
  supply the meaning.
- **Pool workers touch only GUI-staged copies.** Derived runs (`BatchEngine`, `NodeScheduler`, `GridRunner`) stage their
  inputs on the GUI thread, compute on an `EnginePool` worker over that copy only, and publish on the GUI thread. No
  on-demand, series or marker script runs while a store lock is held: a slow script would stall every reader and writer
  of the store (derived_objects "Invariants").
- **Destruction order is load-bearing.** In `SessionManager`, `InFlightBudget` is declared before `EnginePool` (it must
  outlive the pool) and `OnDemandService` after both (destroyed first). In `DerivedRuntimeHosts` the
  `DataProcessorsKindRouter` is the last member (destroyed first, releasing its evaluation handles while the bridges
  live); destroy a `DerivedRuntimeHosts` after the plugin handle and the builder's service views. `MarkersRuntimeHost`
  and `DerivedRuntimeHosts` are not movable (the vtables store `this`).
- **Delete one dataset with `removeDatasetStorage` (`CatalogModel.h`), never `DataEngine::removeDataset`**: it erases TF,
  objects, catalog items and the engine in the order readers need (a reader left over reads freed storage), and its
  `removeDataset` re-bases the time origin, drops the registries and reconciles the derived engines.
- **`BatchEngine` writes only to the `ObjectStore`, never the `DataEngine`**; time-series outputs come from transforms
  (`IncrementalEngine`).
- **Metadata is the identity of marker and derived topics; names are opaque ids.** Recognize them with `isMarkerTopic` /
  `isDerivedObjectTopic` / `isOffClockTopic`, never by parsing a topic name.
- **Every edit of `CatalogModel`'s items goes through `Impl::dropCaches()`** (a rebuild through `dropReadCaches()`
  and then re-validates its record): it clears the caches read from them (datasets, shown topics, scalar lookups,
  shared display names) and invalidates the per-topic record `rebuildIfChanged` reuses; a missed edit makes that
  rebuild leave items a full rebuild would not.
- **GUI-thread APIs stay on the GUI thread**: `CatalogModel`, `TopicDemandTracker`, `TransformService` (its ingest-tap
  callback is the only worker entry), `RecordingService`, the `pj.data_processors.v1` bridges (`[main-thread]` slots).
  Callbacks that fire on plugin threads (`DataSourceRuntimeHost`'s `on_available_topics`, `RecordTap`) own their own
  marshaling.
- **Whole-series readers on the GUI thread call `DataEngine::awaitCompleteSeries(topic)`** before reading, so they never
  see a partially materialized transform output.
- **Only a load's publication advances the derived series in slices** (`DataProcessorService::advanceSliced`, from
  `publishDatasetRows`); a code reading derived outputs right after it waits for `SessionManager::derivedSettled`.
  Every other advance (a stream's tick and end, `commitChunks`, filters, previews) must leave the nodes of its datasets
  current, backlog included: a stream's retention right after its tick otherwise trims rows a backlog node never read
  (a gap). A multi-input node must never step while something upstream of it has work left: it writes stale held
  values and replays at each slice.
- **Parser routing lock order**: `ExtensionCatalogService` takes its routing lock before its catalog lock, in resolution
  and in `reload()` alike; the reverse order deadlocks a poll-thread resolution against a GUI reload.
- **`TransformService` concurrency barriers**: `ingestTappedObject()` captures the per-dataset `BufferSlot`'s
  `invalidation_generation` before decoding, then takes `BufferSlot::mutex` to verify the generation and apply the
  decoded edges into the current target (`staging`, `paused`, or `active`). `invalidateDataset()`, `invalidateAll()`,
  and `ingestFrameTransformsForDataset()` (when the tap is active) bump `invalidation_generation` and call
  `active->clear()` under `BufferSlot::mutex`, and `tap_mutex_` is strictly a map-lookup lock (never nested with
  `BufferSlot::mutex` or parser locks). `TransformService::snapshot()` calls `buffer->revision()` (shared lock) *after*
  `weak_ptr::lock()` as a synchronization barrier against an in-place tap write that observed `use_count() == 1` —
  removing or reordering it introduces a data race.
- **`ToolboxRuntimeHost::IngestProgress` ordering**: progress slots are retained until host teardown (reused via
  generation-tagged CAS), and `postIngestFinished` must post through `tsan::invokeQueued` (never `invokeAuto`) so a
  GUI-thread release cannot overtake an off-thread `progress_start`.
- **`object_ops_catalog.hpp` mirrors `pj_scripting`'s object binder by hand** (no automated test pins it): adding,
  renaming or removing an object operation in `pj_scripting` without updating `object_ops_catalog.hpp` makes MCP
  `describe_topic` advertise nonexistent operations or hide new ones.
- **File-format and privacy contracts**: renaming anything in `RecordingFormat.h` is a recording file-format break (the
  MCAP replay path reads it); extending the telemetry payload means updating `telemetry_ping_test`'s allowed-key set and
  [docs/TELEMETRY.md](../docs/TELEMETRY.md) together. The same holds for the usage report (`usage_reporter_test`); a
  new `UsageFeature` needs its wire key and a TELEMETRY.md row, and a plugin id reaches a report only through the public
  set the shell passes to `UsageReporter`.

## Public headers

One line each; the header holds the contract, [docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md) the wiring.

Session, catalog and time:
- `AppSession.h`: the central runtime object `pj_app` creates once; owns the services (the `TransformService` once
  enabled), the playback range, dataset merge, and the on-demand demand/playhead wiring.
- `SessionManager.h`: session and dataset lifecycle, display-offset model, dataset identity registry, token-addressed progressive ingest, loader metadata; owns the pool,
  the budget and the derived engines. Its two `displayOffsetChanged` overloads need `qOverload<>` /
  `qOverload<PJ::DatasetId>`.
- `CatalogModel.h`: curves, objects and sources for the UI, and `removeDatasetStorage`, the one erase of a single
  dataset's storage (stores, TF, catalog, in its order); demand placeholders, identity facade, the shared curve
  resolver `resolveCurveKey`. GUI thread.
- `TopicDemandTracker.h`: per-topic streaming subscriptions (displayed ∪ infrastructure ∪ derived inputs ∪ forced). GUI
  thread; owned by `AppSession`.
- `CurveDescriptor.h`, `CurveDisplayName.h`, `CurveColorRegistry.h`, `SavedSeriesPath.h`: curve identity, display label
  formatter (" [label]" after a name several datasets share), session color memory, and the persisted series identity
  (header-only, Qt-only, shared with `pj_app`'s DOM-only tests).
- `Time.h`: display-axis time vocabulary (`DisplayOffset`, `DisplaySeconds`, `DisplayRange`) over the SDK's absolute
  `pj_base/time.hpp`.
- `PlaybackEngine.h`: time cursor and transport; `currentTimeChanged(double)` stays `double` (fleet-wide moc/vtable
  contract), and `coarseTimeChanged` is the same cursor at a reduced rate for controls that only show the position.
  `PlaybackRate.h` (Qt-free) is the one speed range and step: the engine snaps every rate to it (`snapPlaybackRate`),
  the speed scrubber takes its bounds, step and decimals from it and the MCP `playback` tool snaps to it.
- `HistoryScope.h`: `SnapshotScope` / `RestoreIntent`, what a capture includes and what a restore may touch.
- `IDataWidget.h`, `IObjectViewer.h`: the contracts data widgets and object-store viewers implement for the shell.
  `IDataWidget::aboutToBeDiscarded()` runs once before the dock schedules a widget for deletion, so one that owns
  plugin-created objects destroys them synchronously.
- `DiagnosticHistory.h`, `DiagnosticEmit.h`: diagnostics ring buffer and the fill-and-forward helper (no-op without a
  sink).
- `QtDiagnosticBridge.h`: a `PJ::DiagnosticSink` that any thread may call, turned into the queued Qt signal
  `diagnosticReported`; the sink may outlive the bridge.
- `HttpGet.h`, `HttpUrl.h`, `UpdateChecker.h`, `UpdateVersion.h`, `TelemetryPing.h`: one-shot HTTP
  (`fetchBytesWithLimit()` is the size-capped GET for untrusted bodies, desktop and browser), the http(s) URL gate, the
  per-channel update check, version math, the anonymous launch ping.
- `UsageCounters.h`, `UsageReporter.h`: the daily usage report: per-UTC-day counters behind the process-wide
  `usageCounters()` (thread-safe, a no-op until enabled; disabling deletes the stored file) and their upload (private
  plugin ids folded into `_private`).
- `BrowserFetch.h` (browser only): downloads that bypass Qt's network backend ([why](./docs/TECHNICAL_NOTES.md)); a
  pinned download is kept in Cache Storage across visits.
- `PresetCatalog.h`: a deployment's browser `presets/index.json` and the download caps of its files.
- `SourceConfigVariables.h`: `${deployment.ws_origin}` (the page's WebSocket origin) in a saved streaming-source
  configuration; any other `${deployment.*}` name is an error.
- `QSettingsBackend.h`: `sdk::SettingsBackend` over `QSettings`; `forPlugin` is one plugin's `pj.settings.v1` store
  ([docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md) "Plugin settings").
- `PluginSettingsKeys.h`: the persisted key layout of plugin stores and their browser `durable/` opt-in (header-only,
  Qt-only, shared with `pj_app`'s `BrowserPersistence`).
- `XmlCdata.h`: CDATA helpers shared with `pj_app`'s layout code.
- `XmlStateOptions.h`: the reporting XML readers behind `IDataWidget::xmlValidateState`; an `XmlOptionsRecorder`
  collects the options and the first refused value they report (the MCP `widget_state` tool serves them);
  `xmlSelfDescriptionProblems` is the one check every widget family's test runs on its own saved state.

Plugin hosts and extensions:
- `DataSourceRuntimeHost.h`: runs `DataSource` plugins: `bind` (its services and the plugin's settings), DSO keepalive,
  advertised-topic classification, idempotent parser bindings, ingest completion, record tap. A plugin `release` may
  run on any worker thread.
- `ToolboxRuntimeHost.h`: runs `Toolbox` plugins: write surface, settings, delegated parser ingest, progressive import,
  source-capture arming.
- `ExtensionCatalogService.h`, `PluginRuntimeCatalog.h`, `ParserRoutingService.h`: the loaded plugin set (scan
  hierarchy, bundled seeding, duplicate resolution, admission gate) and route-aware parser selection.
- `PlaybackControlHost.h`, `ViewportRuntimeHost.h`, `PlotTabsRuntimeHost.h`: SDK `pj.playback.v1`, `pj.viewport.v1`,
  `pj.plot_tabs.v1`.
- `ServiceRegistration.h`: host-to-plugin service registration with logged rejection.
- `WidgetRuntimeHost.h`, `WireTarget.h`, `WidgetValue.h`, `CanonicalObjectPayload.h`, `ActiveWidgetsMarker.h`: the
  Widget family: the per-panel `pj.widget_host.v1` host, where a wire reads from, the common fields of a widget value,
  the decoded object and canonical bytes of a stored object entry (also read by the Log panel), and the per-process record of live Custom Widget plugins
  the startup crash review reads. A Widget plugin leaves the catalog only by a user disable, and its library is never
  unloaded ([docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md) "Widget plugins").
- `FeatureCatalogHost.h`, `ToolboxTags.h`: the optional `pj.feature_catalog.v1` service (desktop only; built from
  injected providers, never fetches) and the manifest tags (`cloud`, `hidden`) the Toolbox menu, the Sources panel and
  the catalog read.
- `ObjectIngestTap.h`: session-scoped exclusive consumers of builtin object bytes; the payload view is call-lifetime
  only, and releasing a lease waits for the callback's calls in flight.
- `parse_locked.h`: decode one object through a topic's parser under the binding's per-topic mutex (parsers are not
  thread-safe).
- `TransformService.h`: per-dataset TF buffers and TF ingest; lock-free immutable snapshots for scripts.
- `PauseBuffer.h`: the streaming pause buffer (the paused stores, mirror, flush into the primary, reconcile against
  it, the audit); owned by `pj_app`'s `StreamingSourceManager`, destroyed after every host writing into it.

Data processors and derived data:
- `DataProcessorService.h`: filters and transforms as eager `IncrementalEngine` nodes; time-sliced create, history
  reconciliation, failure diagnostics.
- `BatchEngine.h`: marker rules (`kind=markers`), one object topic per owner; staged / pooled / published runs with a
  reload brake.
- `MarkerTopics.h`, `DerivedTopics.h`: marker and on-demand topic vocabulary and metadata predicates.
- `EnginePool.h`, `InFlightBudget.h`: the bounded worker pool (shared and Python lanes) and the shared in-flight memory
  budget with one FIFO line.
- `OnDemandService.h` (facade) over `RecipeGraph.h`, `ResultHistory.h`, `InputStager.h`, `NodeScheduler.h`,
  `GridRunner.h`, `MaterializeQueue.h`, `SeriesRunner.h`, `TfRunner.h`: the on-demand engine.
- `MarkersRuntimeHost.h`, `DataProcessorsRuntimeHost.h`, `OnDemandRuntimeHost.h`, `DataProcessorsKindRouter.h`,
  `DerivedRuntimeHosts.h`: the per-plugin `pj.data_processors.v1` bridges, the kind router and their owner; the
  router reports a plugin's change to a history-owned node (`on_history_change`), which the shell records as an undo
  step.
- `DatasetQualifiedName.h`: `label:topic/field` lookups (the label is `DataEngine::datasetLabel`); not a persistent
  identity.
- `DerivedObjects.h`: layout persistence and the one restore of all derived recipes across the engines.
- `CustomTopicsPolicy.h`: why the Custom Topics editor may not delete a row.

Agent tools (`include/pj_runtime/agent_tools/` and `src/agent_tools/`, own target `pj_agent_tools`, Qt-free;
[docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md) "Agent tools"):
- **`agent_tools/` is MIT-licensed code (several authors) inside this MPL module**: its files keep their
  `SPDX-License-Identifier: MIT` and copyright lines; do not relicense them.
- `tool_registry.hpp`, `tool_context.hpp`: the tool catalog and no-throw dispatch the MCP server serves; the
  `ToolContext` of host views is built per call on the GUI thread, and a `ToolResult` with `resume` set is resumed on
  later ticks until terminal.
- `derived_recipes.hpp`, `series_stats.hpp`, `object_ops_catalog.hpp`: series/object path resolution and the generated
  Luau chunks (also used by `pj_app`'s MCP tools), series statistics and decimation, the object operations
  `describe_topic` advertises (mirrors `pj_scripting`'s object binder by hand).

Recording and source cache:
- `RecordingTypes.h`, `RecordTap.h`, `RecordingSink.h`, `RecordingFormat.h`: recording value types, the push-thread tap
  (must not parse or touch datastore state), the sink seam, the on-disk contract.
- `Recorder.h`: one per recorded source; must be owned by a `std::shared_ptr`. Qt-free and format-agnostic.
- `McapRecordingWriter.h`: the MCAP sink (desktop only).
- `RecordingService.h`: GUI-thread owner of one capture; `isSupported()` is the single runtime gate for every Record
  affordance.
- `SourceCacheStore.h`, `SourceCaptureService.h`: the offline source cache and its capture/restore gate (desktop only).

Sanitizer support: `TsanAnnotations.h` (tells TSan about hand-offs inside prebuilt Qt; no-ops outside a TSan build).

Private headers (`src/`): `RuntimeHostSlot.h` (the shared C-ABI slot guard of the SDK host bridges), `ObjectDecode.h`
(parser-or-canonical object decode, shared by `InputStager`, `TransformService` and `CanonicalObjectPayload`),
`OnDemandRun.h` (run result and lane choice), `SeriesKey.h` (`seriesKeyBelongsToTopic`: `imu` is not `imu_raw`),
`TextCompare.h` (CRLF-insensitive text equality for recipe comparison), `TelemetryIdentity.h` (shared telemetry machine
id and channel gate), `ShippedQtModules.h` (Qt module ABI check), `data_processor_flags.hpp` (shared ABI flag /
v2-output validation between `DataProcessorsRuntimeHost` and `MarkersRuntimeHost`), and
`agent_tools/tools_internal.hpp`.

## Tests

gtest runners in `tests/`: service suites link into `pj_runtime_tests` (shared `QCoreApplication` main; each case
registered as `pj_runtime_tests.<Suite>.<Case>`, one process per case); add new sources to `PJ_RUNTIME_TEST_SOURCES`.
Separate executables: `recorder_test` (Qt-free, compiles `Recorder.cpp` against the SDK only, so it stays in the TSan
job, which filters on the target name), `transform_service_test` (custom main: its debug thread-affinity death test
forks and aborts in the child), `extension_catalog_service_thread_safety_test`, `pj_agent_tools_tests` (plain main,
no Qt: the agent tools against `tests/fake_*.hpp`, `tests/recording_dp_host.hpp` and the SDK's `ToolboxTestStore`; MIT
like the code), and the TSan-only `tsan_invoke_queued_selftest`. Whole module:

```bash
./test.sh -R '^(pj_runtime_tests\.|pj_agent_tools_tests\.|recorder_test$|transform_service_test$|extension_catalog_service_thread_safety_test$)'
```

- **Playhead policy**: `tests/playhead_policy_test.cpp` is the maintainer's table of where the playhead and the
  playback range go after each event (load, import, remove, trash, remove all, merge, offset drag, seek, a plugin's or
  an agent's seek, following a stream). A changed row is a policy change: ask the maintainer before editing one.
- **Freeze bench**: `tests/engine_freeze_bench_test.cpp` (skipped unless `PJ_BENCH` is set) measures the GUI-thread
  stall of applying a transform or a marker rule over a long series, or re-running a rule after an input change
  (GUI-thread CPU time, a heartbeat's worst lateness; medians of five). Baselines:
  `docs/derived_objects/ARCHITECTURE.md` "Reference numbers".
- **On-demand fixtures**: `tests/on_demand_test_utils.h` (point clouds, recipes whose scripts never run, the gated or
  delayed `FakeRun`, a raw-points parser, store readers); `tests/on_demand_session_test_utils.h` drives a real
  `AppSession`; `OnDemandService::setRunForTest` swaps the run in `session_manager_test`. `NodeSchedulerBench` runs the
  real Luau run with `PJ_BENCH=1`.
- **Store roots**: a test's extension store root (`ExtensionCatalogService::Paths`, `ExtensionManager`) is a
  `PJ::test::StoreTempDir` (`cmake/test_mains/pj_test_store_dir.h`; `HermeticCatalog` has one), never a bare
  `QTemporaryDir`: the store's `.artifacts`/`.extraction`/`.profiles` siblings would land in TMPDIR, where nothing
  removes them.
- **Recording fixtures**: `tests/recording_test_utils.h` (the `pj.recording` lookup and the `IsolatedQtSettings`
  sandbox) and `tests/runtime_host_test_fixture.h` (a real `DataSourceRuntimeHost` over the hermetic catalog and the
  mock object parser). `tests/recording_pipeline_test.cpp` (desktop) runs real hosts → `RecordTap` → `Recorder` →
  `McapRecordingWriter` under `RecordingService` and reads the files back.

## Read deeper

- [docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md): link surface and per-subsystem wiring and contracts.
- [docs/TECHNICAL_NOTES.md](./docs/TECHNICAL_NOTES.md): evidence: the browser network backend, the browser payload pool,
  time-sliced replay in the browser, a load's flush advance, staging a marker rule's inputs.
- [docs/derived_objects/README.md](../docs/derived_objects/README.md): the derived-data engines (start there, then
  ARCHITECTURE.md; "Changing it" has recipes for common changes).
- [docs/RECORDING_AND_CACHING.md](../docs/RECORDING_AND_CACHING.md): recording and the source cache.
