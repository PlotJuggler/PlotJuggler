# pj_app

The executable shell: `MainWindow`, `main.cpp`, the app dialogs, the left panel and curve list, the file loader, and
the wiring between `pj_runtime`'s `AppSession` and the widget families. It also holds the concrete codecs the runtime
reaches only through interfaces (`SceneImageDecoder`, `SceneVideoFrameSource`), the MCP server, and on WebAssembly the
browser boundary (upload staging, file pickers, durable settings, presets). A class another Qt app could reuse goes
to `pj_widgets`; business logic and data services go to `pj_runtime`. How the subsystems fit together:
[docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md).

## Invariants

- `~MainWindow` runs a fixed teardown order (recording, pending stream starts, toolboxes, MCP server, tabs, widgets,
  loader disconnect, `delete ui_`); moving a step later leaves a slot or plugin pointing at something already
  destroyed. The order and the reason for each step: ARCHITECTURE "Threads and teardown".
- `~ToolboxPanelSession` (`MainWindow.cpp`) likewise fixes its teardown order explicitly, each step's reason in its
  comment: `promotion_host->shutdown()` runs while `handle` is still alive (failing pending promotions calls plugin
  code), the promotion host object outlives `handle` (a straggler plugin worker must hit its rejection, not freed
  memory), and `settings` goes last (`host` holds a `SettingsBackend&`).
- `MainWindow::toolboxes_` is the single toolbox registry, and `MainWindow::teardownToolbox` the only exit: it
  extracts the entry first, and callbacks handed to Qt look the presenter up by id, so a callback landing mid-teardown
  finds nothing instead of a dying presenter.
- A toolbox panel is reparented once, at its destination; releasing it leaves its parent alone. Each reparent
  re-polishes the whole tree, which is slow in the browser.
- `ToolboxHostWiring.h` holds the wiring shared by `MainWindow::launchToolbox` and `HeadlessDescriptorProviderSession`;
  changing it in one owner only gives a provider plugin a different host when it runs headless.
- The Reload button (`buttonReloadData`, currently hidden in `LeftPanel`; user-facing reload lives in the dataset
  context menu) is re-enabled only by `refreshReloadEnabled()`, from `FileLoader::loadFinished` and from a
  refused `loadFile`. `fileLoaded` / `fileLoadFailed` stay silent on a rejected config dialog and a queued cancel, so
  wiring the button to them leaves it disabled.
- Load progress is wired only through `wireIngestProgress()`; a hand-made copy drifts from what the tests exercise.
- The progress row's X/bin goes straight to `SessionManager::requestCancel(token, keep_partial)`; the producer honours
  the flag, the shell never prompts.
- A load's flush advances the filters in time slices: code that reads derived outputs right after a load (the
  `--exit-after-layout` exit, the browser filter probe, the producer conformance checks) waits for
  `SessionManager::derivedSettled`, or it reads partial outputs.
- Every DataSource plugin (file load, fan-out entry, stream) is bound with
  `bind(handle, QSettingsBackend::forPlugin(manifest id))`, and its owner declares that host before the handle:
  the plugin reaches the host's registry and services, its settings store included, up to its destructor, so a host
  destroyed first is a use-after-free. Both toolbox owners take their store from `makeToolboxSettings`
  (`ToolboxHostWiring.h`). Who gets which store: `pj_runtime` ARCHITECTURE "Plugin settings".
- `MainWindow::removeAllDatasets` is the one wipe of every dataset and a restart. "Remove all Datasets" and trash
  covering every curve run it once the user confirms `onRemoveAllDatasetsRequested`'s question. Before it erases
  anything it ends the loads in flight (the layout restore and its batch, the browser layout replay, then
  `FileLoader::discardAll`) and tells the toolbox imports to stop (cooperative): a reload rolled back or a queued load
  run after the erase would put data back into the emptied session. A waiting
  intent it leaves behind (a curve drop, a plot's hidden marker scope, a scene restore, a Log panel topic, a Custom
  Widget wire, a State Transitions series, paused rows) binds or merges when the same file or stream returns. A panel drops its own
  in `IDataWidget::discardAllDataReferences`, which the wipe calls on every dock: a new kind of waiting intent is
  dropped there too, and checked in `tests/support/restart_check.h`. Removing datasets one at a time stays
  `removeDatasets`, the last one included ("Remove" on rows, `unload_file`): sent to the wipe, it would drop a layout's
  references to sources that are not loaded, such as curves waiting for a stream that has not started.
- Recording is a runtime capability: Record affordances follow `RecordingService::isSupported()`, never a build flag.
  A stream ending mid-capture finalizes only its own file (`RecordingService::onSourceEnded`); stopping the capture
  there would cut every other source's file short.
- A layout load emits `layoutRestoreSettled` only through its `LayoutRestoreSession::settle()` (exactly once:
  `--exit-after-layout` and an agent's `load_layout` wait for it), and `progressive_restore_` is reset before the
  settle and before any dialog of an ending restore: a handler or a nested event loop that still saw it in flight
  would refuse a load or suppress undo. ARCHITECTURE "A layout load's lifecycle".
- `applyWorkspace` restores in order: read-only preflight, display offsets, processors, curve rebind. A processor
  restored before the offsets reads an unsettled display frame; a preflight after any mutation can no longer refuse
  cleanly. `syncCustomTopicsPanel` runs after every restore. (Note: `applyBrowserRestoredLayout` applies layout
  timeline offsets *after* `restoreWorkspaceState`.)
- The `<data_processors>` entries a layout load skipped (`kept_derived_`: exactly the elements
  `DerivedRestoreReport::skipped` names for an unattended load, of those only the ones waiting for a running stream's
  topic for a load that prompts) are written back only by `layoutFileBytes`; in `xmlSaveState` they would
  reach undo snapshots and `kExact` rollback targets, which then fail on the same missing input. `retryKeptDerived`
  restores them together with the live recipes, never alone: `DerivedObjects::restore` makes the live set what the
  snapshot wants, so a snapshot of only the kept entries would remove every live recipe. What it restores goes into
  every undo and redo state (`addToHistoryStates`): only then is its input there, and an undo must not remove it.
  It appends the entries as a `kHistory` capture writes them, never the kept form, or an undo rebuilds them.
  Every change of `kept_derived_` is followed by `syncKeptDerivedDemand`: a kept entry holds its stream input topics
  in `TopicDemandTracker`, or a stream that subscribes per topic never sends them and the entry waits forever.
  The walkers over a kept entry's qualifiers (`keepSessionFreeQualifiers`, `waitsForStreamTopic`,
  `namesStoppedStream`, `collectStreamInputTopics`) go through `layout_xml::forEachQualifier`: a second parser of the qualifier attributes
  drifts from `LayoutXml`'s shapes, as the hand-written ones did by not reading the `*_topic_name` spelling.
- Layout import (`LayoutImportBatch`, `HeadlessDescriptorProviderSession`, `SourcePromotionHost`, the
  rewrite-then-classify load path, the growing-import binder) implements host-side invariants defined in
  `docs/layout-import-architecture.md` of the `pj-mcap-server` repository; read it before changing them.
- Only `BrowserPersistence` writes durable browser storage, and only its preference allowlist, bounded source-free
  layout recipes and the bounded string plugin settings a plugin put under its own `durable/` keys. File paths,
  upload identities, the host's `PluginConfig/` JSON, URL passwords, secret-like plugin keys, source-bound layouts,
  stream records and every other plugin setting never enter it: it outlives the page in clear text, where paths and upload identities mean
  nothing on the next load and credentials would be exposed. Each envelope's size cap holds on write and on read, or
  a write could produce an envelope the next load rejects; a rejected stored envelope is left intact and not imported.
- The Scene2D, Scene3D and Custom Widget side-panel pages reconcile against the dock and the catalog: dock and
  catalog signals only wake them up (ARCHITECTURE "Playback and panel access"). Applying a signal's payload instead
  brings back pages that miss a change no signal announces. Two handlers stay synchronous: `layerRemoved` releases
  the removed layer's Settings widget (and a 3D robot row, which listens to the layer), and the dock's `destroyed`
  empties the page; deferred, the Settings widget outlives its layer. The release hides and detaches the Settings
  widget while the layer is still alive (`ConfigPanelHost::clear` deletes it later): hiding a focused editor emits
  focus-out and `editingFinished` into the layer's code, which must tolerate it.
- Adding or changing a Scene3D control must update four sites together: `Scene3DConfigPanel::applySceneControlsTo`,
  `Scene3DConfigPanel::loadControlsFromDock`, and `Scene3DDockWidget::xmlSaveState` / `xmlLoadState` (plus
  `scene_state_xml.h`); a missed site compiles and fails silently.
- A Preferences nav row's position is its stack page index: adding or hiding a row without its page shows the wrong
  page. On WebAssembly, hiding `pagePlugins` keeps indices aligned only because `pageRecording` (the sole page after
  it) is also hidden: adding any new page after `pagePlugins` breaks WASM Preferences selection. Chrome defaults
  (`kDefaultIconSize`, `kDefaultIconPadding`, `kDefaultLayoutPadding`, `kDefaultLayoutSpacing` in
  `PreferencesDialog.cpp`, mirrored as `kIconSizeDefault`, `kIconPaddingDefault`, `kLayoutPaddingDefault`,
  `kLayoutSpacingDefault` in `MainWindow.cpp`) are duplicated across both files: update both or Preferences Reset
  diverges.
- A user-visible feature added, removed or moved updates `resources/feature_catalog.json` in the same change.
  `FeatureCatalogResourceTest` fails when an entry point stops naming the live labels or an `evidence` citation
  (`path#token`) stops appearing in its file, so editing a cited comment or string breaks it.
- Custom Topics deletion rights come from `pj_runtime`'s `CustomTopicsPolicy.h`, asked again after a prompt is
  answered; derived-recipe persistence stays in `pj_runtime`'s `DerivedObjects`. The shell only words refusals, runs
  prompts and owns what is UI.
- MCP: the server talks to `MainWindow` only through its public "agent control" block, never as a friend. Public
  owners are server-assigned (`mcp::ownerFor`, `agent-<client>`) and disjoint from plugin ids
  (`PJ::kAgentIdPrefix`); a plugin token acts as its plugin whatever the client claims. App work left for later asks
  `McpServer::stillAuthorized` before applying anything; every request gets exactly one response. Jobs, revocation
  and the user-first rules: [`../docs/MCP_SERVER.md`](../docs/MCP_SERVER.md).
- Runtime audits (`RuntimeAudit.h`) run only when `PJ_AUDIT=1`, which every test main (`pj_test_audit.h`) and
  `pjqa.py` set: each owner states its own invariant as a method (`StreamingSourceManager::pauseBufferViolations`,
  `CatalogModel::consistencyViolations`, `MainWindow::historyRestoreDifferences`) and `MainWindow::auditInvariants` runs
  them at the points where they must hold (teardown, "Remove all", a stream's end, pause and resume, every MCP
  reply; the undo check inside `restoreHistoryState`). A report is a `pj.audit` critical line, which fails the running
  test and the QA script: renaming the category breaks both silently.
- GUI tests: the shell leaks process-global widget state across `MainWindow` instances, so each `pj_app_gui_tests`
  case runs in its own process; run them through ctest, not the bare binary.

## Key files (`src/`)

- `MainWindow.{h,cpp,ui}`, `main.cpp`: the window and its wiring; startup, CLI flags, crash handler.
- `PreferencesDialog.{h,cpp,ui}` (+ `PreferencesNavRow`), `TitleBar.{h,cpp,ui}`, `BundledFont.{h,cpp}`: window chrome,
  Preferences dialog, bundled font registration.
- `ui/`: embedded sub-widgets and app dialogs (`LeftPanel`, `CurveListPanel`, `TimelineWidget`, `DiagnosticsDialog`,
  `AboutDialog` + `NoticesDialog.ui`, `DatasetInfoDialog`, `LayoutDatasetDialog`, the right-panel pages
  (`PlotConfigPanel`, `StateTransitionsConfigPanel`, the Scene2D/Scene3D config panels), the Custom Widget picker menu
  and config page, `McpJobsDialog`).
- `FileLoader`, `FileLoadFlushInterval.h`, `LoadInput.h`, `FanoutConfig`, `DialogPresenter`, `DialogWatch.h`,
  `ui/BatchLoadDialog`, `ui/LoaderChoiceDialog`: file loading, plugin dialogs, the question asked once for a batch of
  files and the choice between several loaders of one file type.
- `IngestProgressController`, `IngestProgressWiring.h`, `SeriesProgressController`: progress rows in the curve tree.
- `StreamingSourceManager`, `TopicDemandController`, `PendingDisplayBinder`: streaming sessions and topic demand.
- `LayoutXml`, `LayoutReplayHints.h`, `SecretKeys.h`: layout files and secret-key redaction. `LayoutRestoreSession`:
  one layout load's state and its single settle. `LayoutImportBatch`, `HeadlessDescriptorProviderSession`,
  `SourcePromotionHost`, `LayoutExitWatch`: the cloud layout import.
- `ToolboxPresenter`, `ToolboxChrome` (+ `ToolboxBanner.ui`), `ToolboxHostWiring.h`, `PluginPlotTabsController`,
  `PluginSceneViewsController`: toolbox presentation and plugin-owned views.
- `CustomWidgetController`: the Custom Widget picker menu, its config page and the startup crash review.
- `SourceTimelineController`, `DatasetMergeActions`: Source Timeline binding and dataset merge.
- `BrowserFileStore`, `FileSelectionService`, `BrowserPickedFile` (+ `browser_picked_file.js`), `BrowserPersistence`,
  `PresetController`, `WelcomePresetsDialog`, `wasm/qt612_rhi_flush_override.cpp`: the WebAssembly boundary, presets,
  and Qt 6.12.0 HiDPI flush patch.
- `mcp/`: `McpProtocol`, `McpBridge.cpp` (`--mcp-bridge`), `McpServer` (+ `McpEndpointHost`), `McpServerTools.cpp`,
  `McpWidgetState.cpp` (`widget_state`, `set_widget_state`), `McpUiTools` (`--mcp-ui-tools`), `McpBrowserLink`,
  `McpSkills` (the agent guide, `docs/agents/`, served as an MCP skill).
- `RuntimeAudit`: the runtime audit switch (`PJ_AUDIT=1`), its report, and the undo audit's comparison
  (`historyComparable`, unit-tested in `tests/runtime_audit_test.cpp`).
- `AppLanguage` owns the interface translator for the lifetime of the application. New profiles and invalid values
  use English. `--language` applies to one session and leaves the numeric locale unchanged.
- `Theme`, `WidgetTuner`, `DebugMode`/`DebugUi`, `Splashscreen`, `DiagnosticDump`, `BuiltinPlugins`,
  `scene_object_classification`, `SceneImageDecoder`, `SceneVideoFrameSource`, `KeySequence`, `RasterKeyMap`: app
  services and helpers.

## Tests

`./test.sh -R '^pj_app_gui_tests\.'` (links `pj_app_shell` + `pj_resources`), `'^pj_app_unit_tests\.'` (Qt-only
helpers), `'^pj_app_media_codec_tests\.'` (the two codecs; run from the source root). Each case registers as
`<runner>.<Suite>.<Case>` and runs in its own process. The runner's shared GUI main
(`cmake/test_mains/pj_test_main_gui.cpp`) owns the only `QApplication` and gives each process its own application name,
so settings and data folders are never shared between tests. Suites with their own executable (QRhi display passes,
layout import, loader suites, MCP bridge) and why: ARCHITECTURE "Tests". Test binaries that touch shell icons link
`pj_resources`, an OBJECT library, because the shell makes no `Q_INIT_RESOURCE` calls. `tests/wasm_*probe*` are
acceptance-build-only browser probes. Tests answer modal dialogs through `tests/support/modal_answerer.h`; the
exceptions are listed in ARCHITECTURE "Tests". `tests/operation_driver_test.cpp` is the seeded operation driver
(ARCHITECTURE "Tests"). `benchmarks/` holds the mixed-layout benchmark (`PJ_BUILD_DEMOS`).

## Docs

- [docs/ARCHITECTURE.md](./docs/ARCHITECTURE.md): threads and teardown, startup, file loading and progress, dataset
  removal, streaming, recording, layouts, cloud import, owned views, toolbox presentation, Custom Topics, Custom
  Widgets, Log panels, browser boundary and presets, MCP, tests, known gaps.
- [docs/TECHNICAL_NOTES.md](./docs/TECHNICAL_NOTES.md): the measurements and incidents behind browser, linking, export
  and packaging choices.
- Cross-module: [derived objects](../docs/derived_objects/ARCHITECTURE.md),
  [recording](../docs/RECORDING_AND_CACHING.md), [MCP server](../docs/MCP_SERVER.md),
  [browser presets](../docs/WASM_PRESETS.md), [localization](../docs/LOCALIZATION.md),
  [browser deployment](../docs/WASM_DEPLOYMENT.md),
  [UI design tokens](../resources/ui_framework.md), [visual guidelines](../resources/visual_guidelines.md).
