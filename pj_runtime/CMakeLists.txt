find_package(Qt6 REQUIRED COMPONENTS Core Network Xml)
find_package(nlohmann_json REQUIRED)
find_package(tsl-robin-map REQUIRED)
# Only the recording SINK is platform-bound: PjWasmDependencies provides no
# mcap package, and a browser has no recordings folder to write into.
if(NOT EMSCRIPTEN)
    find_package(mcap REQUIRED)  # session recorder: MCAP writer (header-only; Conan supplies lz4/zstd)
endif()
if(PJ_BUILD_TESTS)
    find_package(GTest REQUIRED)
endif()

add_library(pj_runtime STATIC
    src/AppSession.cpp
    src/CatalogModel.cpp
    src/CurveColorRegistry.cpp
    src/CustomTopicsPolicy.cpp
    src/DataProcessorService.cpp
    src/DatasetQualifiedName.cpp
    src/DerivedObjects.cpp
    src/DerivedRuntimeHosts.cpp
    src/DerivedTopics.cpp
    src/DataProcessorsKindRouter.cpp
    src/DataProcessorsRuntimeHost.cpp
    src/OnDemandRuntimeHost.cpp
    src/DataSourceRuntimeHost.cpp
    src/BatchEngine.cpp
    src/EnginePool.cpp
    src/GridRunner.cpp
    src/MarkerTopics.cpp
    src/MarkersRuntimeHost.cpp
    src/MaterializeQueue.cpp
    src/NodeScheduler.cpp
    src/ObjectIngestTap.cpp
    src/OnDemandService.cpp
    src/SeriesRunner.cpp
    src/TfRunner.cpp
    src/DiagnosticHistory.cpp
    src/ExtensionCatalogService.cpp
    src/HttpGet.cpp
    src/InFlightBudget.cpp
    src/InputStager.cpp
    src/PresetCatalog.cpp
    src/SourceConfigVariables.cpp
    src/PluginRuntimeCatalog.cpp
    src/PlaybackControlHost.cpp
    src/PlaybackEngine.cpp
    src/ParserRoutingService.cpp
    src/PauseBuffer.cpp
    src/PlotTabsRuntimeHost.cpp
    src/QSettingsBackend.cpp
    src/QtDiagnosticBridge.cpp
    src/RecipeGraph.cpp
    src/Recorder.cpp
    src/RecordingService.cpp
    src/ResultHistory.cpp
    src/ServiceRegistration.cpp
    src/SessionManager.cpp
    src/TelemetryIdentity.cpp
    src/TelemetryPing.cpp
    src/ToolboxRuntimeHost.cpp
    src/TopicDemandTracker.cpp
    src/TransformService.cpp
    src/UpdateChecker.cpp
    src/UsageCounters.cpp
    src/UsageReporter.cpp
    src/ViewportRuntimeHost.cpp
    src/WidgetRuntimeHost.cpp
    src/XmlStateOptions.cpp
    src/CanonicalObjectPayload.cpp
    src/ActiveWidgetsMarker.cpp
    include/pj_runtime/AppSession.h
    include/pj_runtime/CatalogModel.h
    include/pj_runtime/CurveColorRegistry.h
    include/pj_runtime/CurveDescriptor.h
    include/pj_runtime/DataProcessorService.h
    include/pj_runtime/HistoryScope.h
    include/pj_runtime/DataSourceRuntimeHost.h
    include/pj_runtime/DiagnosticEmit.h
    include/pj_runtime/DiagnosticHistory.h
    include/pj_runtime/ExtensionCatalogService.h
    include/pj_runtime/HttpGet.h
    include/pj_runtime/HttpUrl.h
    include/pj_runtime/PresetCatalog.h
    include/pj_runtime/SourceConfigVariables.h
    include/pj_runtime/PluginRuntimeCatalog.h
    include/pj_runtime/SourceCacheStore.h
    include/pj_runtime/IDataWidget.h
    include/pj_runtime/InFlightBudget.h
    include/pj_runtime/InputStager.h
    include/pj_runtime/BatchEngine.h
    include/pj_runtime/EnginePool.h
    include/pj_runtime/GridRunner.h
    include/pj_runtime/MaterializeQueue.h
    include/pj_runtime/SeriesRunner.h
    include/pj_runtime/TfRunner.h
    include/pj_runtime/TsanAnnotations.h
    include/pj_runtime/MarkersRuntimeHost.h
    include/pj_runtime/NodeScheduler.h
    include/pj_runtime/ObjectIngestTap.h
    include/pj_runtime/OnDemandService.h
    include/pj_runtime/PauseBuffer.h
    include/pj_runtime/PlaybackControlHost.h
    include/pj_runtime/PlaybackEngine.h
    include/pj_runtime/PlaybackRate.h
    include/pj_runtime/ParserRoutingService.h
    include/pj_runtime/PlotTabsRuntimeHost.h
    include/pj_runtime/PluginSettingsKeys.h
    include/pj_runtime/QSettingsBackend.h
    include/pj_runtime/QtDiagnosticBridge.h
    include/pj_runtime/RecipeGraph.h
    include/pj_runtime/RecordTap.h
    include/pj_runtime/Recorder.h
    include/pj_runtime/RecordingFormat.h
    include/pj_runtime/RecordingService.h
    include/pj_runtime/RecordingSink.h
    include/pj_runtime/RecordingTypes.h
    include/pj_runtime/ResultHistory.h
    include/pj_runtime/ServiceRegistration.h
    include/pj_runtime/SessionManager.h
    include/pj_runtime/TelemetryPing.h
    include/pj_runtime/ToolboxRuntimeHost.h
    include/pj_runtime/TopicDemandTracker.h
    include/pj_runtime/TransformService.h
    include/pj_runtime/UpdateChecker.h
    include/pj_runtime/UsageCounters.h
    include/pj_runtime/UsageReporter.h
    include/pj_runtime/ToolboxTags.h
    include/pj_runtime/XmlStateOptions.h
    include/pj_runtime/UpdateVersion.h
    include/pj_runtime/ViewportRuntimeHost.h
    include/pj_runtime/WidgetRuntimeHost.h
    include/pj_runtime/CanonicalObjectPayload.h
    include/pj_runtime/WidgetValue.h
    include/pj_runtime/WireTarget.h
    include/pj_runtime/ActiveWidgetsMarker.h
    include/pj_runtime/DiagnosticEmit.h
)

set_target_properties(pj_runtime PROPERTIES
    AUTOMOC ON
)

target_include_directories(pj_runtime PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

if(NOT EMSCRIPTEN)
    # The source cache is desktop-only (no persistent disk in the browser). The
    # feature catalog describes Marketplace state, and the browser build has no
    # Marketplace (nor the assistant agent that reads the catalog).
    target_sources(pj_runtime PRIVATE
        src/SourceCacheStore.cpp
        src/FeatureCatalogHost.cpp
        include/pj_runtime/FeatureCatalogHost.h)
endif()

if(EMSCRIPTEN)
    # The browser's streaming download (the page's fetch() into MEMFS).
    target_sources(pj_runtime PRIVATE src/BrowserFetch.cpp include/pj_runtime/BrowserFetch.h)
    # A static web build has no marketplace library, but its headers stay includable.
    target_include_directories(pj_runtime PRIVATE ${CMAKE_SOURCE_DIR}/pj_marketplace/include)
endif()

target_link_libraries(pj_runtime PUBLIC
    Qt6::Core
    Qt6::Network
    Qt6::Xml
    pj_datastore
    # TransformService.h owns the per-dataset pj::tf::TransformBuffer forest;
    # pj_tf's public glm types reach it transitively through this link.
    pj_tf
    $<$<NOT:$<BOOL:${EMSCRIPTEN}>>:pj_marketplace>
    plotjuggler_sdk::plugin_host
    nlohmann_json::nlohmann_json
    pj_scripting  # RecipeGraph.h exposes scripting::OutputSpec
  PRIVATE
    # Source-cache mechanics (per-identity locks, lease-then-validate lookup,
    # atomic publish, LRU cleanup) come from the SDK; SourceCacheStore wraps them.
    $<$<NOT:$<BOOL:${EMSCRIPTEN}>>:plotjuggler_sdk::source>
    tsl::robin_map
    pj_internal_fmt
    $<$<NOT:$<BOOL:${EMSCRIPTEN}>>:mcap::mcap>
)

# Only the MCAP sink is platform-bound (it links mcap and writes to a real
# filesystem). RecordingService and the recording interfaces are built
# everywhere; where no sink is compiled in, RecordingService::isSupported()
# reports false and the shell drops its Record affordances at runtime.
if(NOT EMSCRIPTEN)
    target_sources(pj_runtime PRIVATE
        src/McapRecordingWriter.cpp
        include/pj_runtime/McapRecordingWriter.h
        src/SourceCaptureService.cpp
        include/pj_runtime/SourceCaptureService.h
    )
endif()

# The agent tool layer (MIT): the tool registry and executors pj_app's MCP server
# runs over a toolbox's host views. Its own Qt-free library, so a consumer (pj_app's unit tests)
# links it without pj_runtime's closure.
add_library(pj_agent_tools STATIC
    src/agent_tools/derived_recipes.cpp
    src/agent_tools/derived_tools.cpp
    src/agent_tools/read_series.cpp
    src/agent_tools/tool_registry.cpp
    src/agent_tools/view_tools.cpp
    src/agent_tools/tools_internal.hpp
    include/pj_runtime/agent_tools/derived_recipes.hpp
    include/pj_runtime/agent_tools/object_ops_catalog.hpp
    include/pj_runtime/agent_tools/series_stats.hpp
    include/pj_runtime/agent_tools/tool_context.hpp
    include/pj_runtime/agent_tools/tool_registry.hpp
)
target_include_directories(pj_agent_tools PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_compile_options(pj_agent_tools PRIVATE ${PJ_WARNING_FLAGS})
target_link_libraries(pj_agent_tools PUBLIC
    plotjuggler_sdk::base
    nlohmann_json::nlohmann_json
)

if(PJ_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)

    # Discovery gives every case its own process while the static runtime
    # dependency closure is linked only once.
    set(PJ_RUNTIME_TEST_SOURCES
        tests/xml_state_options_test.cpp
        tests/source_cache_store_test.cpp
        tests/object_ingest_tap_test.cpp
        tests/time_test.cpp
        # EnginePool: compute off the GUI thread, bounded GUI-thread drain, run
        # tokens, the Python lane, destruction.
        tests/engine_pool_test.cpp
        # PJ_BENCH-gated: prints the GUI-thread stall of applying a transform or a
        # marker rule over a long series.
        tests/engine_freeze_bench_test.cpp
        # The streaming gate through a Luau LuaSisoTransform.
        tests/data_processor_service_test.cpp
        # links the shared marker engine (runMarkerScript) the service drives
        tests/batch_engine_test.cpp
        # Marker topics are recognized and routed by their metadata, never by name.
        tests/marker_topics_test.cpp
        # A derived object topic is registered with fixed metadata and recognized by it.
        tests/derived_topics_test.cpp
        # Derived-recipe layout persistence restores across the engines without MainWindow.
        tests/derived_objects_test.cpp
        tests/derived_objects_on_demand_test.cpp
        # A plugin binding's derived hosts: previews belong to the instance that made them.
        tests/derived_runtime_hosts_test.cpp
        # Who may delete a Custom Topics row: the editor's own recipes, never reaching another plugin's work.
        tests/custom_topics_policy_test.cpp
        # The on-demand recipe graph: bindings, the DAG, ownership, the protocol verbs, pins.
        tests/recipe_graph_test.cpp
        # On-demand results: the ring in the ObjectStore and the compute cache, one eviction rule.
        tests/result_history_test.cpp
        # On-demand inputs: staged by identity on the GUI thread, decoded on any thread.
        tests/input_stager_test.cpp
        # The in-flight memory budget: one line of waiters for both engines, served first in, first out.
        tests/in_flight_budget_test.cpp
        # On-demand scheduling under the result policy (one run in flight, one pending request per node),
        # through the facade.
        tests/node_scheduler_test.cpp
        # AppSession drives the on-demand engine: the playhead, demand, installs and findings.
        tests/on_demand_cursor_follow_test.cpp
        # The on-demand live edge: a live announcement requests demanded recipes at their inputs' newest stamp.
        tests/on_demand_live_edge_test.cpp
        # On-demand media: the real Luau run with an injected (fake) decoder and the stored pairing.
        tests/on_demand_media_test.cpp
        # Explicit evaluations: the window grid, chains with job-local upstream results, budgets and the report.
        tests/grid_runner_test.cpp
        # On-demand series: demand-gated replays into a DataEngine topic, live appends, the life cycle.
        tests/series_runner_test.cpp
        # Scripted TF creation: on-demand kFrameTransforms (TfRunner) and pinned static TF findings.
        tests/scripted_tf_test.cpp
        tests/scripted_tf_bench_test.cpp
        # links the shared marker engine the service drives
        tests/markers_runtime_host_test.cpp
        tests/data_processors_kind_router_test.cpp
        # The on-demand plugin bridge: typed create, list/config/remove, evaluations and their handles.
        tests/on_demand_runtime_host_test.cpp
        # Dataset-qualified input names ("dataset_source:topic/field") coming from a
        # plugin: the parse, and the ambiguity a bare topic leaves behind.
        tests/dataset_qualified_name_test.cpp
        # Plugin-created transforms compile a Luau script via the catalogue
        tests/data_processor_service_transform_test.cpp
        # The bridge compiles a Luau transform script through the service
        tests/data_processors_runtime_host_test.cpp
        # Pure header-only version math (UpdateVersion.h) — no networking, no lib.
        tests/update_version_test.cpp
        # Browser presets: the static index parser, and the size-capped GET it
        # downloads with (scripted loopback server).
        tests/preset_catalog_test.cpp
        tests/http_get_limit_test.cpp
        # Deployment variables (${deployment.ws_origin}) in saved source configurations.
        tests/source_config_variables_test.cpp
        # Drives UpdateChecker's reply state machine against a local QTcpServer.
        # Qt6::Test supplies QSignalSpy; Qt6::Network comes transitively via pj_runtime.
        tests/update_checker_test.cpp
        # Drives TelemetryPing's POST and reply handling against a local capturing QTcpServer; enforces the payload
        # privacy contract on the wire (the allowed-key set + salted-hash user id), no real network.
        tests/telemetry_ping_test.cpp
        # The per-day usage counters (persistence, pruning, opt-out deletion) and the usage report
        # upload: the payload's key set and the private-plugin fold are pinned on the wire.
        tests/usage_counters_test.cpp
        tests/usage_reporter_test.cpp
        tests/app_session_test.cpp
        # The streaming pause buffer: mirror, flush, reconcile against the primary, audit.
        tests/pause_buffer_test.cpp
        # A load's flush advances the processors in time slices; the settled state.
        tests/sliced_flush_advance_test.cpp
        # The playhead and time-origin policy table.
        tests/playhead_policy_test.cpp
        tests/playback_engine_test.cpp
        # Qt6::Test supplies QSignalSpy for the displayOffsetChanged emission test.
        tests/session_manager_test.cpp
        # Qt6::Test supplies QSignalSpy for signal verification tests.
        tests/session_manager_ingest_test.cpp
        # Qt6::Test supplies QSignalSpy for the advertised-topics idempotence test.
        tests/catalog_model_test.cpp
        # Qt6::Test supplies QSignalSpy for the activeTopicsChanged emission tests.
        tests/topic_demand_tracker_test.cpp
        tests/payload_anchor_test.cpp
        tests/curve_color_registry_test.cpp
        tests/qsettings_backend_test.cpp
        tests/toolbox_runtime_host_test.cpp
        # Env-gated integration test against the REAL parser_ros plugin (SKIPs
        # unless PJ_REAL_ROS_PARSER_DIR points at the built parser_ros .so dir).
        tests/toolbox_parser_ingest_real_ros_test.cpp
        tests/data_source_runtime_host_object_ingest_test.cpp
        tests/data_source_runtime_host_record_tap_test.cpp
        tests/data_source_runtime_host_stream_swap_test.cpp
        # notify_available_topics threading + a-priori classification fallback.
        tests/data_source_runtime_host_advertise_test.cpp
        # report_message → DiagnosticSink forwarding (levels, label, reporting thread).
        tests/data_source_runtime_host_message_test.cpp
        tests/data_source_runtime_host_settings_test.cpp
        # Route-aware parser selection: claim admission, lazy exact-claim
        # discovery, per-route winners, divergent-winner bindings, and the legacy
        # fallback for encodings outside the SDK claim registry.
        tests/extension_catalog_parser_routes_test.cpp
        tests/plugin_runtime_catalog_test.cpp
        # Widget family admission: needs QLibraryInfo (Qt6::Core) and the Qt-free widget fixtures below.
        tests/plugin_runtime_catalog_widget_test.cpp
        tests/widget_runtime_host_test.cpp
        tests/active_widgets_marker_test.cpp
        # Bundled-plugin seeding (share -> marketplace sync) + scan-tier precedence.
        tests/extension_catalog_seed_test.cpp
        # The runtime-side hosts a toolbox binding drives. Playback is
        # global; viewport and plot-tab operations are scoped to the calling
        # plugin's owned tabs.
        tests/playback_control_host_test.cpp
        tests/viewport_runtime_host_test.cpp
        tests/plot_tabs_runtime_host_test.cpp
        # An ephemeral (history-exempt) transform must still be visible in the
        # ABI catalog snapshot a plugin reads, and must vanish from it on remove.
        # pj_scripting: the Luau transform compiles via the transient-catalogue fallback.
        tests/data_processor_ephemeral_abi_visibility_test.cpp
    )

    if(NOT EMSCRIPTEN)
        list(APPEND PJ_RUNTIME_TEST_SOURCES
            tests/mcap_recording_writer_test.cpp
            # Qt6::Test supplies QSignalSpy; mcap::mcap only for reading back what
            # the service recorded.
            tests/recording_service_test.cpp
            # The whole recording pipeline end to end: the same host + real parser
            # plugin the record-tap test builds on, driven through RecordingService
            # into an MCAP file that is then read back. Desktop-only (mcap + the writer).
            tests/recording_pipeline_test.cpp
            # Source capture: the completion-contract gate + cache publish +
            # cache-first resolve, over the same real host/parser fixture.
            tests/source_capture_service_test.cpp
            # Owner wiring: ToolboxRuntimeHost's parser-ingest lifecycle
            # (create/release/discard/teardown) driving SourceCaptureService.
            tests/toolbox_capture_wiring_test.cpp
            # The "pj.feature_catalog.v1" document composed from fakes. Desktop
            # only, like FeatureCatalogHost.
            tests/feature_catalog_host_test.cpp
        )
    endif()

    # The agent tools against fake host views (tests/fake_*.hpp, recording_dp_host.hpp; MIT like
    # the code they test). Qt-free, so a plain main.
    if(TARGET pj_agent_tools)
        pj_add_test_runner(pj_agent_tools_tests MAIN plain WARNINGS
            SOURCES
                tests/agent_tools_derived_recipes_test.cpp
                tests/agent_tools_series_stats_test.cpp
                tests/agent_tools_tool_registry_test.cpp
            # plugin_sdk: the SDK's ToolboxTestStore (pj_plugins/testing) the read tools run against.
            LIBS pj_agent_tools plotjuggler_sdk::plugin_sdk
        )
    endif()

    # The Recorder is format-agnostic (it drives a fake RecordingSink) and links
    # no Qt, so the test compiles Recorder.cpp on its own against the SDK rather
    # than linking pj_runtime: it needs no mcap, builds for wasm, and runs in
    # the TSan job (build.sh TSAN_TESTS), which must compile no Qt code. The
    # ctest name equals the target name because that job filters on it.
    add_executable(recorder_test
        tests/recorder_test.cpp
        src/Recorder.cpp
    )
    target_compile_options(recorder_test PRIVATE ${PJ_WARNING_FLAGS})
    target_include_directories(recorder_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(recorder_test PRIVATE
        plotjuggler_sdk::base
        GTest::gtest_main
    )
    add_test(NAME recorder_test COMMAND recorder_test)
    set_tests_properties(recorder_test PROPERTIES TIMEOUT 60)

    # Keep this executable separate: its debug thread-affinity death test forks
    # and deliberately aborts in the child process.
    # TransformService's incremental UID-keyed TF ingest (live, scrubbable
    # streaming TF) and the bulk file path.
    # Pure logic against a SessionManager + a mock FrameTransforms parser; no GL,
    # no widgets. Custom main (QCoreApplication for the QObject service).
    add_executable(transform_service_test
        tests/transform_service_test.cpp
    )
    target_link_libraries(transform_service_test PRIVATE
        pj_runtime
        GTest::gtest
    )
    target_compile_options(transform_service_test PRIVATE ${PJ_WARNING_FLAGS})
    add_test(NAME transform_service_test COMMAND transform_service_test)

    add_library(runtime_host_object_parser_plugin SHARED
        tests/runtime_host_object_parser_plugin.cpp
    )
    target_compile_features(runtime_host_object_parser_plugin PRIVATE cxx_std_20)
    target_compile_options(runtime_host_object_parser_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(runtime_host_object_parser_plugin PRIVATE
        plotjuggler_sdk::plugin_sdk
    )

    # Streaming pause/resume two-engine lockstep at the DataSourceRuntimeHost integration layer: pj_datastore's
    # streaming_mirror_test covers the createTopicField/setSecondaryEngine MECHANISM; this verifies the host WIRES it
    # (setSecondaryEngine on the source and each parser binding) and that a plugin's cached TopicHandle/FieldHandle
    # survives a setDataEngineTarget pause/resume swap. The caching parser plugin covers the parser-path variant.
    add_library(streaming_caching_parser_plugin SHARED
        tests/streaming_caching_parser_plugin.cpp
    )
    target_compile_features(streaming_caching_parser_plugin PRIVATE cxx_std_20)
    target_compile_options(streaming_caching_parser_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(streaming_caching_parser_plugin PRIVATE
        plotjuggler_sdk::plugin_sdk
    )

    add_executable(extension_catalog_service_thread_safety_test
        tests/extension_catalog_service_thread_safety_test.cpp
    )
    target_compile_options(extension_catalog_service_thread_safety_test PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(extension_catalog_service_thread_safety_test PRIVATE
        pj_runtime
        GTest::gtest
    )
    # Test name matches the target so build.sh's TSAN_TESTS ctest -R filter
    # (which lists target names) picks it up under ./build.sh --tsan.
    add_test(NAME extension_catalog_service_thread_safety_test COMMAND extension_catalog_service_thread_safety_test)

    if(PJ_ENABLE_TSAN)
      # Deliberately racy, like pj_datastore's sanitizer_race_selftest: PASS only on a
      # race report naming the read, which one token shared across queued calls would hide.
      # A clean exit (lost instrumentation, or the over-synchronization back) fails.
      add_executable(tsan_invoke_queued_selftest tests/tsan_invoke_queued_selftest.cpp)
      target_compile_options(tsan_invoke_queued_selftest PRIVATE ${PJ_WARNING_FLAGS})
      target_link_libraries(tsan_invoke_queued_selftest PRIVATE pj_runtime)
      add_test(NAME tsan_invoke_queued_selftest COMMAND tsan_invoke_queued_selftest)
      set_tests_properties(tsan_invoke_queued_selftest PROPERTIES
        PASS_REGULAR_EXPRESSION "ThreadSanitizer: data race.*readWhatTheCallWasNotHandedOff"
        ENVIRONMENT "TSAN_OPTIONS=halt_on_error=1:exitcode=66:abort_on_error=0:suppressions=${CMAKE_CURRENT_SOURCE_DIR}/../cmake/sanitizers/tsan.supp"
        TIMEOUT 30
      )
    endif()

    # SDK example/test plugins the host tests dlopen. The SDK packages the
    # sources and builds them through pj_add_sdk_test_fixture(); the aliases
    # keep the <name>_plugin spelling every consumer here and in
    # pj_marketplace / pj_app already uses. An in-tree SDK build defines the
    # real targets itself, so the guard stays.
    if(NOT TARGET mock_data_source_plugin)
      foreach(name IN ITEMS mock_data_source mock_file_source mock_toolbox missing_id_data_source)
        pj_add_sdk_test_fixture(${name} fixture_target)
        add_library(${name}_plugin ALIAS ${fixture_target})
      endforeach()
    endif()

    # PluginRuntimeCatalog duplicate-resolution policy (version/compat/authoritative);
    # mock_data_source_plugin (v1) is the SDK example fixture above.
    add_library(mock_data_source_v2_plugin SHARED tests/mock_data_source_v2_plugin.cpp)
    target_compile_features(mock_data_source_v2_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_v2_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(mock_data_source_v2_plugin PRIVATE plotjuggler_sdk::base)

    # Widget-family fixtures: one Qt-free source, three libraries that differ in the Qt build they claim
    # in build_info(). The "host" one reports this build's Qt major.minor and compiler; the others fake
    # a library built against another Qt minor and another compiler family.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        set(PJ_TEST_HOST_COMPILER_FAMILY "msvc")
        set(PJ_TEST_OTHER_COMPILER_FAMILY "gcc")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set(PJ_TEST_HOST_COMPILER_FAMILY "clang")
        set(PJ_TEST_OTHER_COMPILER_FAMILY "msvc")
    else()
        set(PJ_TEST_HOST_COMPILER_FAMILY "gcc")
        set(PJ_TEST_OTHER_COMPILER_FAMILY "msvc")
    endif()
    math(EXPR PJ_TEST_OTHER_QT_MINOR "${Qt6_VERSION_MINOR} + 1")
    function(pj_add_runtime_widget_fixture target id qt_minor compiler)
        add_library(${target} SHARED tests/runtime_widget_plugin.cpp)
        target_compile_features(${target} PRIVATE cxx_std_20)
        target_compile_options(${target} PRIVATE ${PJ_WARNING_FLAGS})
        target_link_libraries(${target} PRIVATE plotjuggler_sdk::plugin_sdk)
        target_compile_definitions(${target} PRIVATE
            PJ_TEST_WIDGET_ID="${id}"
            PJ_TEST_WIDGET_QT_MAJOR=${Qt6_VERSION_MAJOR}
            PJ_TEST_WIDGET_QT_MINOR=${qt_minor}
            PJ_TEST_WIDGET_COMPILER="${compiler}")
    endfunction()
    pj_add_runtime_widget_fixture(runtime_widget_plugin "test-widgets"
        ${Qt6_VERSION_MINOR} ${PJ_TEST_HOST_COMPILER_FAMILY})
    pj_add_runtime_widget_fixture(runtime_widget_other_qt_plugin "test-widgets-other-qt"
        ${PJ_TEST_OTHER_QT_MINOR} ${PJ_TEST_HOST_COMPILER_FAMILY})
    pj_add_runtime_widget_fixture(runtime_widget_other_compiler_plugin "test-widgets-other-compiler"
        ${Qt6_VERSION_MINOR} ${PJ_TEST_OTHER_COMPILER_FAMILY})

    # v1/v2 builds of a mock whose image stays resident after dlclose. Two
    # mechanisms: -z nodelete (DF_1_NODELETE, compiler-independent) and a bound
    # STB_GNU_UNIQUE anchor (models real GCC plugin builds; needs default
    # symbol visibility). Consumed by extension_manager_test's staged promotion.
    add_library(mock_data_source_pinning_plugin SHARED tests/mock_data_source_pinning_plugin.cpp)
    target_compile_features(mock_data_source_pinning_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_pinning_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_compile_definitions(mock_data_source_pinning_plugin PRIVATE PIN_MOCK_VERSION="1.0.0")
    target_link_libraries(mock_data_source_pinning_plugin PRIVATE plotjuggler_sdk::base)

    add_library(mock_data_source_pinning_v2_plugin SHARED tests/mock_data_source_pinning_plugin.cpp)
    target_compile_features(mock_data_source_pinning_v2_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_pinning_v2_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_compile_definitions(mock_data_source_pinning_v2_plugin PRIVATE PIN_MOCK_VERSION="2.0.0")
    target_link_libraries(mock_data_source_pinning_v2_plugin PRIVATE plotjuggler_sdk::base)

    # ELF-only pin (ld64 has no -z nodelete); the residency canary that checks it is Linux-only too.
    if(NOT WIN32 AND NOT APPLE)
      target_link_options(mock_data_source_pinning_plugin PRIVATE -Wl,-z,nodelete)
      target_link_options(mock_data_source_pinning_v2_plugin PRIVATE -Wl,-z,nodelete)
    endif()

    add_library(mock_data_source_incompatible_plugin SHARED tests/mock_data_source_incompatible_plugin.cpp)
    target_compile_features(mock_data_source_incompatible_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_incompatible_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(mock_data_source_incompatible_plugin PRIVATE plotjuggler_sdk::base)

    add_library(mock_data_source_compatible_floor_plugin SHARED tests/mock_data_source_compatible_floor_plugin.cpp)
    target_compile_features(mock_data_source_compatible_floor_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_compatible_floor_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(mock_data_source_compatible_floor_plugin PRIVATE plotjuggler_sdk::base)

    add_library(mock_data_source_incompatible_low_plugin SHARED tests/mock_data_source_incompatible_low_plugin.cpp)
    target_compile_features(mock_data_source_incompatible_low_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_incompatible_low_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(mock_data_source_incompatible_low_plugin PRIVATE plotjuggler_sdk::base)

    add_library(mock_data_source_malformed_floor_plugin SHARED tests/mock_data_source_malformed_floor_plugin.cpp)
    target_compile_features(mock_data_source_malformed_floor_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_malformed_floor_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(mock_data_source_malformed_floor_plugin PRIVATE plotjuggler_sdk::base)

    add_library(mock_data_source_malformed_version_plugin SHARED tests/mock_data_source_malformed_version_plugin.cpp)
    target_compile_features(mock_data_source_malformed_version_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_malformed_version_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(mock_data_source_malformed_version_plugin PRIVATE plotjuggler_sdk::base)

    add_library(mock_data_source_agent_id_plugin SHARED tests/mock_data_source_agent_id_plugin.cpp)
    target_compile_features(mock_data_source_agent_id_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_agent_id_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(mock_data_source_agent_id_plugin PRIVATE plotjuggler_sdk::base)

    add_library(mock_data_source_newer_sdk_plugin SHARED tests/mock_data_source_newer_sdk_plugin.cpp)
    target_compile_features(mock_data_source_newer_sdk_plugin PRIVATE cxx_std_20)
    target_compile_options(mock_data_source_newer_sdk_plugin PRIVATE ${PJ_WARNING_FLAGS})
    target_link_libraries(mock_data_source_newer_sdk_plugin PRIVATE plotjuggler_sdk::base)

    # The parser-ingest tests in toolbox_runtime_host_test load the same stub
    # parser plugin the DataSource ingest test uses. Shared path definitions
    # keep every consumer pointed at the same fixture image.
    # no WARNINGS: not every test here is -Werror clean
    pj_add_test_runner(pj_runtime_tests MAIN core
        SOURCES ${PJ_RUNTIME_TEST_SOURCES}
        LIBS
            pj_runtime
            pj_scripting
            # mcap::mcap: recording_test_utils.h (the IsolatedQtSettings sandbox the
            # settings tests use) includes mcap/reader.hpp, which pj_runtime keeps
            # PRIVATE.
            mcap::mcap
            Qt6::Test
        DEFINES
            PJ_RUNTIME_HOST_OBJECT_PARSER_PATH="$<TARGET_FILE:runtime_host_object_parser_plugin>"
            PJ_STREAMING_CACHING_PARSER_PATH="$<TARGET_FILE:streaming_caching_parser_plugin>"
            PJ_MOCK_DATA_SOURCE_PLUGIN_PATH="$<TARGET_FILE:mock_data_source_plugin>"
            PJ_MOCK_DATA_SOURCE_V2_PLUGIN_PATH="$<TARGET_FILE:mock_data_source_v2_plugin>"
            PJ_MOCK_DATA_SOURCE_INCOMPATIBLE_PLUGIN_PATH="$<TARGET_FILE:mock_data_source_incompatible_plugin>"
            PJ_MOCK_DATA_SOURCE_INCOMPATIBLE_LOW_PLUGIN_PATH="$<TARGET_FILE:mock_data_source_incompatible_low_plugin>"
            PJ_MOCK_DATA_SOURCE_MALFORMED_FLOOR_PLUGIN_PATH="$<TARGET_FILE:mock_data_source_malformed_floor_plugin>"
            PJ_MOCK_DATA_SOURCE_MALFORMED_VERSION_PLUGIN_PATH="$<TARGET_FILE:mock_data_source_malformed_version_plugin>"
            PJ_MOCK_DATA_SOURCE_NEWER_SDK_PLUGIN_PATH="$<TARGET_FILE:mock_data_source_newer_sdk_plugin>"
            PJ_MOCK_DATA_SOURCE_AGENT_ID_PLUGIN_PATH="$<TARGET_FILE:mock_data_source_agent_id_plugin>"
            PJ_MOCK_TOOLBOX_PLUGIN_PATH="$<TARGET_FILE:mock_toolbox_plugin>"
            PJ_RUNTIME_WIDGET_PLUGIN_PATH="$<TARGET_FILE:runtime_widget_plugin>"
            PJ_RUNTIME_WIDGET_OTHER_QT_PLUGIN_PATH="$<TARGET_FILE:runtime_widget_other_qt_plugin>"
            PJ_RUNTIME_WIDGET_OTHER_COMPILER_PLUGIN_PATH="$<TARGET_FILE:runtime_widget_other_compiler_plugin>"
    )
    # pj_bench_stats.h: the Qt-free thread clock and statistics of the engine
    # freeze bench (pj_bench_probes would pull Qt Widgets into this core runner);
    # pj_test_store_dir.h: the temp dir every test store root lives in.
    target_include_directories(pj_runtime_tests PRIVATE "${PJ_TEST_MAINS_DIR}")
    if(TARGET pj_scripting_python_test_probe)
      target_link_libraries(pj_runtime_tests PRIVATE pj_scripting_python_test_probe)
      target_compile_definitions(pj_runtime_tests PRIVATE PJ_PYTHON_TEST_PROBE)
    endif()
    set_target_properties(pj_runtime_tests PROPERTIES AUTOMOC ON)
    add_dependencies(pj_runtime_tests
        runtime_host_object_parser_plugin streaming_caching_parser_plugin
        mock_data_source_plugin mock_data_source_v2_plugin
        mock_data_source_incompatible_plugin mock_data_source_incompatible_low_plugin
        mock_data_source_malformed_floor_plugin mock_data_source_malformed_version_plugin
        mock_data_source_newer_sdk_plugin mock_data_source_agent_id_plugin mock_toolbox_plugin
        runtime_widget_plugin runtime_widget_other_qt_plugin runtime_widget_other_compiler_plugin
    )
endif()
