cmake_minimum_required(VERSION 3.22)
include("${CMAKE_CURRENT_LIST_DIR}/cmake/PjVersions.cmake")
pj_read_versions("${CMAKE_CURRENT_LIST_DIR}/versions.env")
if(NOT PJ_VERSION AND DEFINED ENV{PJ_VERSION} AND NOT "$ENV{PJ_VERSION}" STREQUAL "")
    set(PJ_VERSION "$ENV{PJ_VERSION}")
endif()
if(NOT PJ_VERSION)
    set(PJ_VERSION "${PJ_APP_VERSION}")
endif()
set(_PJ_PROJECT_VERSION_INPUT "${PJ_VERSION}")
string(REGEX REPLACE "^[vV]" "" _PJ_PROJECT_VERSION_INPUT "${_PJ_PROJECT_VERSION_INPUT}")
string(REGEX MATCH "^[0-9]+(\\.[0-9]+)?(\\.[0-9]+)?(\\.[0-9]+)?" PJ_PROJECT_VERSION "${_PJ_PROJECT_VERSION_INPUT}")
if(NOT PJ_PROJECT_VERSION)
    message(FATAL_ERROR "PJ_VERSION='${PJ_VERSION}' must start with a numeric version, optionally prefixed with v")
endif()
project(plotjuggler4 VERSION "${PJ_PROJECT_VERSION}" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# MainWindow.cpp exceeds MSVC's default object section limit (C1128), at least
# when built with embedded (/Z7) debug info.
add_compile_options($<$<CXX_COMPILER_ID:MSVC>:/bigobj>)

include(GNUInstallDirs)
# `cmake --install` finds the prefix's shared libraries (conda, distro prefixes)
# from the installed binaries; packagers that relocate set their own.
if(NOT DEFINED CMAKE_INSTALL_RPATH)
    if(APPLE)
        set(CMAKE_INSTALL_RPATH "@loader_path/../lib")
    else()
        set(CMAKE_INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
    endif()
endif()

# Packaging channel stamped into the anonymous telemetry ping. A channel token
# (like gcc_64/msvc2022_64), not a version — deliberately NOT in versions.env.
set(PJ_INSTALLATION "source" CACHE STRING "Packaging channel: source, appimage, deb, snap, windows, macos, or conda")

configure_file(cmake/pj_version.h.in ${CMAKE_BINARY_DIR}/generated/pj_version.h @ONLY)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------

option(PJ4_BUILD_APP "Build the pj_app desktop shell" ON)
# Standalone dev tools (pj_scene2D/tools, e.g. extract_frame). Off by default so
# they don't cost a default/CI build; configure with -DPJ_BUILD_TOOLS=ON to build.
option(PJ_BUILD_TOOLS "Build pj_scene2D dev tools" OFF)
# Standalone GPLv2 render helper (raster/helper, links vendored doomgeneric).
# Off by default: PlotJuggler links none of it, and compiling the doomgeneric C
# engine only costs time on a default/CI build. Configure with
# -DPJ_BUILD_RASTER_HELPER=ON to build it (also requires the vendored source).
option(PJ_BUILD_RASTER_HELPER "Build the standalone pj-raster-helper (doomgeneric)" OFF)

# Qt for WebAssembly is selected by the Qt/Emscripten toolchain. Keep this
# derived from EMSCRIPTEN so a cache option cannot accidentally create a
# desktop compiler + wasm source-guard combination (or the inverse).
if(EMSCRIPTEN)
    set(PJ_TARGET_WASM ON)
    add_compile_definitions(PJ_TARGET_WASM PJ_STATIC_PLUGINS)
    option(
        PJ_WASM_ENABLE_INGRESS_PROBE
        "Link internal observation probes used by browser acceptance tests"
        OFF)

    # Qt's wasm_multithread kit links one shared-memory module. Every object in
    # that module, including FetchContent dependencies with no Qt linkage, must
    # be compiled with the atomics/bulk-memory feature set selected by
    # Emscripten's -pthread flag.
    add_compile_options(-pthread)
    add_link_options(-pthread)

    # Emscripten compiles catch blocks out of every translation unit built without -fexceptions: a throw still
    # unwinds, but nothing catches it. The plugin SDK's C-ABI trampolines turn a plugin's exception into an error
    # only if they can catch it, and any module or dependency may rely on its own catch, so the whole module
    # catches.
    add_compile_options(-fexceptions)
    add_link_options(-fexceptions)

    # WASM SIMD lets LLVM vectorize loops. One SIMD instruction anywhere already makes the whole module fail to load
    # without WASM SIMD (Safari before 16.4), so it costs no further browser support; packaging/web/loading.html.in
    # checks for it before the download. Not -msse*: that would switch every library's __SSE2__ code paths to
    # emulated x86 intrinsics. Dependencies built by ExternalProject configure separately and get only the flags they
    # pass themselves.
    add_compile_options(-msimd128)
    add_link_options(-msimd128)

    # Conan packages in the desktop graph are native binaries. The wasm build
    # resolves its cross-compiled subset through a pinned FetchContent provider.
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PjWasmDependencies.cmake)
endif()

# Foundation build options. PJ_BUILD_TESTS feeds every PJ4 module (and the SDK
# when it is built in-tree). The rest stay off for the PJ4 app build: the
# SDK's ported-plugins collection, and pj_datastore's parquet example
# (PJ_BUILD_PARQUET_IMPORT_EXAMPLE is a pj_datastore option, pinned off here
# before that subdirectory is added).
# Desktop dev/CI builds default to tests ON; packaging pipelines (build_in_docker.sh,
# release CI) pass PJ_BUILD_TESTS=OFF; see cmake/PjDebugInfo.cmake and
# cmake/PjTests.cmake for debug-info policy and per-module runners.
if(EMSCRIPTEN)
    set(_PJ_BUILD_TESTS_DEFAULT OFF)
else()
    set(_PJ_BUILD_TESTS_DEFAULT ON)
endif()
set(PJ_BUILD_TESTS ${_PJ_BUILD_TESTS_DEFAULT} CACHE BOOL "Build foundation (SDK + pj_datastore) tests")
unset(_PJ_BUILD_TESTS_DEFAULT)
option(PJ_BUILD_DEMOS "Build the pj_scene3D standalone benchmarks" ON)
# The GPU widgets' test-only fault injection and QRhi lifecycle counters
# (pj_widgets/RhiTestHooks.h). Release builds configure PJ_BUILD_TESTS=OFF, so
# shipped binaries carry none of it.
if(PJ_BUILD_TESTS AND NOT EMSCRIPTEN)
    add_compile_definitions(PJ_RHI_TEST_HOOKS)
endif()
set(PJ_BUILD_PARQUET_IMPORT_EXAMPLE OFF CACHE BOOL "" FORCE)
set(PJ_BUILD_PORTED_PLUGINS OFF CACHE BOOL "" FORCE)

if(PJ_BUILD_TESTS)
    enable_testing()
    find_package(GTest REQUIRED)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PjTests.cmake)
endif()

# ---------------------------------------------------------------------------
# Compiler warnings
# ---------------------------------------------------------------------------

# Same option as the plotjuggler_sdk build (an in-tree SDK reads it too). Packagers
# turn it off: a compiler newer than CI's may add warnings to an otherwise fine build.
option(PJ_WARNINGS_AS_ERRORS "Treat compiler warnings as errors (-Werror / /WX)" ON)
if(MSVC)
    # C4702 (unreachable code) is a code-generation warning that Qt's own
    # headers raise once inlined (qnumeric.h's overflow helpers after their
    # intrinsic early return), so it cannot be scoped to our sources.
    set(PJ_WARNING_FLAGS /W4 /permissive- /wd4702)
    if(PJ_WARNINGS_AS_ERRORS)
        list(APPEND PJ_WARNING_FLAGS /WX)
    endif()
else()
    set(PJ_WARNING_FLAGS
        -Wall -Wextra -Wshadow -Wnon-virtual-dtor -Wold-style-cast
        -Wcast-qual -Wconversion -Woverloaded-virtual -Wpedantic
    )
    # Clang's -Wconversion also covers sign conversions, and its -Wall unused
    # constants (here often ones only a WASM #ifdef reads); GCC's, the reference
    # compiler, cover neither. Match GCC so both reject the same code.
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        list(APPEND PJ_WARNING_FLAGS -Wno-sign-conversion -Wno-unused-const-variable)
    endif()
    # GCC 12-14 at -O3 (Release, #1561) report false stringop-overflow /
    # array-bounds errors inside inlined std::vector range inserts (conda's
    # GCC 14 on depth_pipeline_source.cpp). Keep them visible as warnings, as
    # pj-official-plugins does; Clang has neither diagnostic.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        list(APPEND PJ_WARNING_FLAGS -Wno-error=stringop-overflow -Wno-error=array-bounds)
    endif()
    # wasm32 makes size_t 32-bit and surfaces the SDK's explicitly tracked
    # uint64_t ABI conversions. Keep the warnings visible, but do not turn the
    # cross-compile bring-up into an unrelated warning-cleanup project.
    if(PJ_WARNINGS_AS_ERRORS AND NOT EMSCRIPTEN)
        list(APPEND PJ_WARNING_FLAGS -Werror)
    endif()
endif()

# Directory options must be set before subdirectories and the in-tree SDK inherit them.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PjSanitizers.cmake)

# Keep frame pointers in all PJ4-owned targets so `perf record --call-graph fp`
# can unwind without DWARF.
if(NOT MSVC)
    add_compile_options(-fno-omit-frame-pointer)
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PjDebugInfo.cmake)

# ---------------------------------------------------------------------------
# Qt
# ---------------------------------------------------------------------------

if(EMSCRIPTEN)
    set(PJ_QT_REQUIRED_VERSION ${PJ_QT_VERSION})
    # The installed wasm kit is pinned by versions.env, like the desktop kit. OpenGLWidgets is
    # omitted: QOpenGLWidget is unsupported by Qt/WASM and accelerated browser
    # surfaces are ported to QRhiWidget/WebGL instead.
    find_package(Qt6 ${PJ_QT_REQUIRED_VERSION} REQUIRED COMPONENTS
        Core Gui GuiPrivate Widgets Concurrent Network Xml Svg SvgWidgets PrintSupport ShaderTools)
else()
    # versions.env pins the Qt kit of the release builds. A distribution that builds
    # against its own Qt 6 (conda-forge and RoboStack pin qt6-main 6.11) can lower
    # the floor: -DPJ_QT_MIN_VERSION=6.11.
    set(PJ_QT_MIN_VERSION "${PJ_QT_VERSION}" CACHE STRING "Oldest Qt 6 release the desktop build accepts")
    set(PJ_QT_REQUIRED_VERSION ${PJ_QT_MIN_VERSION})
    # OpenGLWidgets: no PJ4 code links it outside the display tests (pj_scene3D's
    # runners take the target from here), but Qt6UiTools (pj_dialog_host) depends
    # on it, so the kit, the app and its packages need it regardless.
    find_package(Qt6 ${PJ_QT_REQUIRED_VERSION} REQUIRED COMPONENTS Core Gui Widgets Network OpenGLWidgets Xml Svg SvgWidgets)
    # Header-only process and frame probes (cmake/test_mains/pj_bench_probes.h) of
    # every frame benchmark, with or without tests.
    find_package(Qt6 ${PJ_QT_REQUIRED_VERSION} REQUIRED COMPONENTS GuiPrivate)
    add_library(pj_bench_probes INTERFACE)
    target_include_directories(pj_bench_probes INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/test_mains")
    target_link_libraries(pj_bench_probes INTERFACE Qt6::Widgets Qt6::GuiPrivate)
endif()
find_package(fmt REQUIRED)

# ---------------------------------------------------------------------------
# Foundation (Level 0): the plotjuggler_sdk SDK (pj_base + pj_plugins), consumed
# as the `plotjuggler_sdk/<version>` Conan package pinned in conanfile.txt
# (recipe + binaries on the PlotJuggler JFrog remote). Build paths that do not
# run Conan (Qt for WebAssembly, pixi) fetch the same release tag from GitHub
# and build it in-tree; both expose plotjuggler_sdk::base / ::plugin_sdk /
# ::plugin_host. pj_datastore (the columnar store) lives in this repo: plugins
# reach it only through the pj_base C ABI, never by linking it.
# ---------------------------------------------------------------------------

file(STRINGS conanfile.txt _pj_sdk_require REGEX "^plotjuggler_sdk/")
string(REGEX REPLACE "^plotjuggler_sdk/([0-9][0-9A-Za-z.-]*).*" "\\1" PJ_SDK_VERSION "${_pj_sdk_require}")
set(_pj_sdk_url https://github.com/PlotJuggler/plotjuggler_sdk/archive/refs/tags/v${PJ_SDK_VERSION}.tar.gz)
# Pin the source build to bytes, not to a tag name: a tag can be moved, and the
# sanitizer lanes compile this tarball instead of the Conan package, so an
# unpinned fetch would make an instrumented build unreproducible. Update this
# hash in the same commit as any PJ_SDK_VERSION bump in conanfile.txt — a stale
# hash aborts the download loudly, which is the intended failure mode.
set(_pj_sdk_url_hash
    SHA256=a1b8cf3891ad876dce8a8af6d59127c8f3299fde52c3811af00ccc51176e60e9)  # v1.2.0
include(FetchContent)
# Timestamps on extracted archives. DOWNLOAD_EXTRACT_TIMESTAMP is a CMake 3.24
# keyword and the sanctioned builder image ships 3.22, where an unrecognised
# keyword is silently swallowed into the preceding argument's value — which made
# the source-SDK branch fail with "At least one entry of URL is a path". The
# policy below expresses the same intent and is simply absent on 3.22.
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
option(PJ_SDK_FORCE_SOURCE "Build plotjuggler_sdk from the pinned release sources instead of the Conan package" OFF)
# Local-SDK development mode (./build.sh --sdk-local): build the SDK from a
# working tree instead of the pinned Conan package, so testing an unreleased
# SDK change needs no release. Dev-only: not reproducible, refused in CI.
set(PJ_SDK_LOCAL_DIR "" CACHE PATH "Build plotjuggler_sdk from this local source tree instead of the Conan package")
if(PJ_SANITIZERS_ACTIVE AND NOT PJ_SDK_FORCE_SOURCE AND NOT PJ_SDK_LOCAL_DIR)
  message(FATAL_ERROR
    "An instrumented build must not link the prebuilt plotjuggler_sdk. "
    "Set PJ_SDK_FORCE_SOURCE=ON or PJ_SDK_LOCAL_DIR to build the SDK from source.")
endif()

if(PJ_SDK_LOCAL_DIR)
  if(DEFINED ENV{CI})
    message(FATAL_ERROR "PJ_SDK_LOCAL_DIR is a local development mode; refusing to run in CI")
  endif()
  if(PJ_SDK_FORCE_SOURCE)
    message(STATUS "PJ_SDK_LOCAL_DIR takes precedence over PJ_SDK_FORCE_SOURCE; using ${PJ_SDK_LOCAL_DIR}")
  endif()
  message(STATUS "==================================================================")
  message(STATUS " plotjuggler_sdk from LOCAL TREE: ${PJ_SDK_LOCAL_DIR}")
  message(STATUS " NOT reproducible — do not use for release artifacts")
  message(STATUS "==================================================================")
  FetchContent_Declare(plotjuggler_sdk SOURCE_DIR "${PJ_SDK_LOCAL_DIR}")
  # The same Python3 lookup guard as the pinned-release source build below.
  set(_pj_saved_disable_py3 "${CMAKE_DISABLE_FIND_PACKAGE_Python3}")
  set(CMAKE_DISABLE_FIND_PACKAGE_Python3 ON)
  FetchContent_MakeAvailable(plotjuggler_sdk)
  set(CMAKE_DISABLE_FIND_PACKAGE_Python3 "${_pj_saved_disable_py3}")
  set(plotjuggler_sdk_FOUND TRUE)
elseif(NOT PJ_SDK_FORCE_SOURCE)
  # EXACT: another installed SDK (a system or conda one) is passed over for the
  # pinned release below rather than linked. A pre-release pin is no CMake
  # version, so only Conan, which installs exactly the pin, vouches for it.
  if(PJ_SDK_VERSION MATCHES "^[0-9.]+$")
    find_package(plotjuggler_sdk ${PJ_SDK_VERSION} EXACT CONFIG QUIET)
  else()
    find_package(plotjuggler_sdk CONFIG QUIET)
  endif()
endif()
if(PJ_SDK_LOCAL_DIR)
  # Handled above; the blocks below serve the Conan and pinned-release paths.
elseif(PJ_SDK_FORCE_SOURCE OR NOT plotjuggler_sdk_FOUND)
  if(PJ_SDK_FORCE_SOURCE)
    message(STATUS "PJ_SDK_FORCE_SOURCE=ON: building plotjuggler_sdk v${PJ_SDK_VERSION} sources from GitHub")
  elseif(plotjuggler_sdk_CONSIDERED_VERSIONS)
    message(STATUS "plotjuggler_sdk: rejected ${plotjuggler_sdk_CONSIDERED_VERSIONS} at "
      "${plotjuggler_sdk_CONSIDERED_CONFIGS}, need exactly ${PJ_SDK_VERSION}: building v${PJ_SDK_VERSION} sources from GitHub")
  else()
    message(STATUS "plotjuggler_sdk Conan package not found: building v${PJ_SDK_VERSION} sources from GitHub")
  endif()
  FetchContent_Declare(plotjuggler_sdk URL ${_pj_sdk_url} URL_HASH ${_pj_sdk_url_hash})
  # The SDK's test block calls find_package(Python3) purely to register a
  # feature-floors check, and Conan's Python3Config raises a FATAL_ERROR on a
  # version mismatch that QUIET cannot suppress — so an in-tree SDK plus PJ4's
  # test suite fails to configure. Disable that ONE lookup across the subproject
  # rather than its whole test block: pj_runtime consumes SDK test fixtures via
  # pj_add_sdk_test_fixture(), which only exist when the SDK's tests are enabled.
  set(_pj_saved_disable_py3 "${CMAKE_DISABLE_FIND_PACKAGE_Python3}")
  set(CMAKE_DISABLE_FIND_PACKAGE_Python3 ON)
  FetchContent_MakeAvailable(plotjuggler_sdk)
  set(CMAKE_DISABLE_FIND_PACKAGE_Python3 "${_pj_saved_disable_py3}")
elseif(PJ_BUILD_TESTS)
  # Sources only (SOURCE_SUBDIR has no CMakeLists.txt, so nothing is added to
  # the build). Survives solely for pj_dialog_host's mock_dialog.cpp, the one
  # fixture the Conan package still does not ship — the data-source/toolbox
  # mocks now come from pj_add_sdk_test_fixture(). Drop this block once the
  # SDK packages mock_dialog.cpp too.
  # Offline / local SDK checkout: -DFETCHCONTENT_SOURCE_DIR_PLOTJUGGLER_SDK=<dir>.
  FetchContent_Declare(plotjuggler_sdk URL ${_pj_sdk_url} URL_HASH ${_pj_sdk_url_hash}
    SOURCE_SUBDIR pj_plugins/examples)
  FetchContent_MakeAvailable(plotjuggler_sdk)
endif()
# Header-only fmt for modules that format internally. The in-tree SDK build
# defines the same target; the Conan package keeps fmt private.
if(NOT TARGET pj_internal_fmt)
    add_library(pj_internal_fmt INTERFACE)
    target_compile_definitions(pj_internal_fmt INTERFACE FMT_HEADER_ONLY=1)
    if(TARGET fmt::fmt-header-only)
        target_link_libraries(pj_internal_fmt INTERFACE fmt::fmt-header-only)
    else()
        target_link_libraries(pj_internal_fmt INTERFACE fmt::fmt)
    endif()
endif()
if(EMSCRIPTEN)
    pj_wasm_include_official_plugins()
endif()
if(NOT EMSCRIPTEN)
    add_subdirectory(resources)
endif()
# pj_datastore: columnar store + IncrementalEngine + the data-processor execution
# substrate (DataProcessor base + ProcessorSisoAdapter).
add_subdirectory(pj_datastore)

# The MemorySanitizer lane stops here, and the cut is load-bearing rather than an
# optimisation. MSan reports reads of memory it never saw written, so a single
# uninstrumented writer in the process turns correct code into a stream of false
# reports — and MSan has no runtime suppressions to mute them. Everything below
# reaches prebuilt Qt or, through the scene modules, the GL stack that dlopens a
# GPU driver; neither can be rebuilt from these sources, so configuring them would
# produce a lane whose output could not be trusted. pj_datastore is Qt-free by
# design and its whole closure is instrumentable, which is what makes it the one
# subtree this lane can cover. See cmake/msan/conanfile.txt and docs/SANITIZERS.md.
if(PJ_ENABLE_MSAN)
    message(STATUS "MemorySanitizer lane: configuring pj_datastore only (Qt-free closure)")
    return()
endif()

# pj_tf: the TF frame tree (Transform/TransformBuffer), a Qt-free leaf linked by
# both pj_scene3d_core and pj_runtime. After the MSan cut because it needs glm,
# which that lane's closure does not carry; before pj_scene3D and pj_runtime so
# its target exists for both.
add_subdirectory(pj_tf)

# pj_scripting: Luau filter engine for Data Processors (self-describing filter
# classes). Depends on pj_datastore (added above) + Conan Luau. See its AGENTS.md.
if(NOT EMSCRIPTEN OR PJ_WASM_WITH_LUAU)
    add_subdirectory(pj_scripting)
endif()

# ---------------------------------------------------------------------------
# Vendored third-party
# ---------------------------------------------------------------------------

add_subdirectory(3rdparty/qwt)
# PJ_SYSTEM_NANOCDR / PJ_SYSTEM_ADS: use an installed nanocdr / Qt-Advanced-Docking
# (e.g. conda-forge's) instead of the vendored copies, as PJ_SYSTEM_QWT does for Qwt.
option(PJ_SYSTEM_NANOCDR "Use an installed nanocdr (find_package) instead of 3rdparty/nanocdr" OFF)
# PJ_SYSTEM_ADS needs a Qt-Advanced-Docking 5.x >= 5.1.1 (its package config
# rejects 6.x) patched with the fork's "keep inactive tabs parented" commit
# (conda-forge's 5.1.1 from build 3 on). Upstream unparents a hidden tab, so a
# QRhiWidget tab rebuilds its GPU resources on every switch; upstream #866 only
# spares widgets with a native window. `plotjuggler4 --selftest-docking` checks
# it. The default stays the fork, which also carries the WebAssembly guards.
option(PJ_SYSTEM_ADS "Use an installed Qt-Advanced-Docking >= 5.1.1 carrying the fork's 'keep inactive tabs parented' patch, instead of the 3rdparty/Qt-Advanced-Docking fork" OFF)
if(PJ_SYSTEM_NANOCDR)
  find_package(nanocdr CONFIG REQUIRED)
  add_library(nanocdr ALIAS nanocdr::nanocdr)
  set(_pj_nanocdr_target nanocdr::nanocdr)
else()
  add_subdirectory(3rdparty/nanocdr)
  set(_pj_nanocdr_target nanocdr)
endif()
# nanocdr's constexpr getCurrentEndianness() reads an inactive union member. GCC
# accepts it; Clang, which the sanitizer lanes use, reports -Winvalid-constexpr as
# an error by default. The function is never evaluated in a constant context, so
# its Clang consumers silence the diagnostic instead of patching 3rdparty/.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(${_pj_nanocdr_target} INTERFACE -Wno-invalid-constexpr)
endif()
unset(_pj_nanocdr_target)

if(PJ_SYSTEM_ADS)
  find_package(qtadvanceddocking-qt6 5.1.1 CONFIG REQUIRED)
  add_library(qt_advanced_docking ALIAS ads::qtadvanceddocking-qt6)
else()
  # Qt-Advanced-Docking submodule (PlotJuggler/Qt-Advanced-Docking-System fork,
  # branch pj/5.1.1: upstream v5.1.1 + the WASM Unix guards + inactive tabs kept
  # parented to their dock area). Build static and skip examples/demos.
  set(BUILD_STATIC ON CACHE BOOL "" FORCE)
  set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  # EXCLUDE_FROM_ALL: linked statically into the app, so its own install rules
  # (headers, static library, CMake package) stay out of `cmake --install`.
  add_subdirectory(3rdparty/Qt-Advanced-Docking EXCLUDE_FROM_ALL)
  add_library(qt_advanced_docking ALIAS qtadvanceddocking-qt6)
  # Qt 6.12 deprecates Q_ENUMS, which ADS's ads_globals.h still uses; as a
  # system include its warnings stay out of our -Werror targets.
  get_target_property(_pj_ads_includes qtadvanceddocking-qt6 INTERFACE_INCLUDE_DIRECTORIES)
  set_target_properties(qtadvanceddocking-qt6 PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_pj_ads_includes}")
  unset(_pj_ads_includes)
  # Target options follow the directory-inherited sanitizer flags on the command
  # line, so -fno-sanitize=all wins for this library only. See PJ_SANITIZE_QT_ADS.
  if(PJ_SANITIZERS_ACTIVE AND NOT PJ_SANITIZE_QT_ADS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(qtadvanceddocking-qt6 PRIVATE -fno-sanitize=all)
    message(STATUS "Sanitizers: Qt-Advanced-Docking excluded (PJ_SANITIZE_QT_ADS=OFF)")
  endif()
endif()

# Splot submodule (PlotJuggler/Splot): only the scale types, the scene that PlotRhiCanvas draws and the zoom, pan
# and wheel tools, not its renderer.
add_subdirectory(3rdparty/splot/axis EXCLUDE_FROM_ALL)
add_subdirectory(3rdparty/splot/scene EXCLUDE_FROM_ALL)
add_subdirectory(3rdparty/splot/interaction EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# Root-owned PlotJuggler modules
# ---------------------------------------------------------------------------

# pj_scene2D depends on pj_datastore, which is now always built (above).
if(NOT EMSCRIPTEN OR PJ_WASM_WITH_SCENE2D)
    add_subdirectory(pj_scene2D/core)
    add_subdirectory(pj_scene2D/widgets)
endif()
if(PJ_BUILD_TOOLS)
    add_subdirectory(pj_scene2D/tools)
endif()
if(NOT EMSCRIPTEN OR PJ_WASM_WITH_SCENE3D)
    add_subdirectory(pj_scene3D/core)
    add_subdirectory(pj_scene3D/widgets)
endif()
if(EMSCRIPTEN AND PJ_WASM_SCENE3D_CAPABILITY_PROBE)
    # W12 is a retained measurement executable, not part of the product and not
    # an implicit request to build the production Scene3D renderer.
    add_subdirectory(pj_scene3D/wasm_probe)
endif()
if(TARGET pj_scene2d_widgets)
    add_compile_definitions(PJ_WITH_SCENE2D)
endif()
if(TARGET pj_scene3d_widgets)
    add_compile_definitions(PJ_WITH_SCENE3D)
endif()
# The Scene3D standalone benchmarks.
if(PJ_BUILD_DEMOS AND NOT EMSCRIPTEN)
    add_subdirectory(pj_scene3D/demos)
endif()
add_subdirectory(pj_dialog_host)
add_subdirectory(pj_runtime)
# After pj_runtime: pj_marketplace's extension_manager_test guards itself with
# if(TARGET mock_data_source_v2_plugin ...), and that fixture is defined by
# pj_runtime. Configured earlier, the guard silently evaluated false and the test
# executable was never created. Link order is unaffected — CMake derives build
# order from the dependency graph (pj_runtime links pj_marketplace), so only
# configure-time target visibility depends on the position of this call.
if(NOT EMSCRIPTEN OR PJ_WASM_WITH_MARKETPLACE)
    add_subdirectory(pj_marketplace)
endif()
add_subdirectory(pj_widgets)
add_subdirectory(pj_scene_common)
add_subdirectory(pj_plotting)
add_subdirectory(pj_custom_widgets)
add_subdirectory(pj_log)

if(PJ4_BUILD_APP)
    add_subdirectory(pj_app)
endif()

# External GPL render helper (separate executable; PlotJuggler links none of it).
# Opt-in (PJ_BUILD_RASTER_HELPER, off by default) and only when the vendored
# engine source is present.
if(PJ_BUILD_RASTER_HELPER)
    if(EXISTS "${CMAKE_SOURCE_DIR}/3rdparty/doomgeneric/doomgeneric/doomgeneric.h")
        add_subdirectory(raster/helper)
    else()
        message(WARNING
            "PJ_BUILD_RASTER_HELPER=ON but 3rdparty/doomgeneric source is missing; "
            "run 'git submodule update --init --recursive'. Skipping pj-raster-helper.")
    endif()
endif()

if(TARGET pj-raster-helper)
    # Where MainWindow looks for it: applicationDirPath()/3rdparty/retro.
    install(TARGETS pj-raster-helper RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}/3rdparty/retro)
    # GPLv2 / shareware compliance: the helper binary must ship with its license
    # text, the written offer for its corresponding source, and the WAD's
    # shareware terms. These travel next to the binary in the installed bundle.
    install(FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/retro/COPYING"
        "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/retro/SOURCE-OFFER.txt"
        "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/retro/SHAREWARE-LICENSE.txt"
        "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/retro/README.md"
        DESTINATION ${CMAKE_INSTALL_BINDIR}/3rdparty/retro)
endif()
