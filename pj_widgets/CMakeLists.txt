find_package(Qt6 REQUIRED COMPONENTS Core Gui GuiPrivate Network Svg Widgets)

# Fnv1a.h alone: header-only and Qt-free, in an include root of its own, so a module that hashes
# but shows no widget (pj_custom_widgets core) links it without pulling in the widget library.
add_library(pj_fnv1a INTERFACE)
target_include_directories(pj_fnv1a INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/fnv1a/include>)
target_compile_features(pj_fnv1a INTERFACE cxx_std_20)

add_library(pj_widgets STATIC
    src/CheckButton.cpp
    src/DualOptionsWidget.cpp
    src/ColorPickerPopup.cpp
    src/ColorPickerWidget.cpp
    src/Colormap.cpp
    src/ComboBox.cpp
    src/ComboBoxGradientDelegate.cpp
    src/ConfigPanelHost.cpp
    src/CredentialsEditor.cpp
    src/CurveStylePickerPopup.cpp
    src/CurveTreeView.cpp
    src/DateRangePicker.cpp
    src/Dialog.cpp
    src/Dialog.ui
    src/DoubleScrubber.cpp
    src/FileDialog.cpp
    src/FrameworkTokens.cpp
    src/GraphicsApi.cpp
    src/RhiTestHooks.cpp
    src/FlowLayout.cpp
    src/HeaderDividerHighlight.cpp
    src/HeaderResizePolicy.cpp
    src/IngestProgressWidget.cpp
    src/IntScrubber.cpp
    src/LayerListView.cpp
    src/MarkerTimeline.cpp
    src/MessageBox.cpp
    src/OwnedMenu.cpp
    src/Search.cpp
    src/ProgressBar.cpp
    src/ProgressDialog.cpp
    src/RangeSlider.cpp
    src/RasterFrame.cpp
    src/RecentFilesMenu.cpp
    src/RenderingWarningLabel.cpp
    src/ScrubberBase.cpp
    src/SectionHeaderBand.cpp
    src/SideDrawer.cpp
    src/StateTransitionsView.cpp
    src/SvgButton.cpp
    src/Scrollbar.cpp
    src/TailFollowOverlay.cpp
    src/TimeFormat.cpp
    src/Timeline.cpp
    src/ToastManager.cpp
    src/ToastNotification.cpp
    src/ToggleSwitch.cpp
    src/VisualizationPlaceholderWidget.cpp
    include/pj_widgets/CheckButton.h
    include/pj_widgets/ColorContrast.h
    include/pj_widgets/ChromeMetrics.h
    include/pj_widgets/SideDrawer.h
    include/pj_widgets/DualOptionsWidget.h
    include/pj_widgets/ColorPickerPopup.h
    include/pj_widgets/ColorPickerWidget.h
    include/pj_widgets/Colormap.h
    include/pj_widgets/ComboBox.h
    include/pj_widgets/ComboBoxGradientDelegate.h
    include/pj_widgets/ConfigPanelHost.h
    include/pj_widgets/CredentialsEditor.h
    include/pj_widgets/CurveStylePickerPopup.h
    include/pj_widgets/CurveTreeView.h
    include/pj_widgets/DateRangePicker.h
    include/pj_widgets/Dialog.h
    include/pj_widgets/DoubleScrubber.h
    include/pj_widgets/ElidingLabel.h
    include/pj_widgets/FileDialog.h
    include/pj_widgets/FlowLayout.h
    include/pj_widgets/FrameworkTokens.h
    include/pj_widgets/GraphicsApi.h
    include/pj_widgets/RhiTestHooks.h
    include/pj_widgets/HeaderDividerHighlight.h
    include/pj_widgets/HeaderResizePolicy.h
    include/pj_widgets/IngestProgressWidget.h
    include/pj_widgets/IntScrubber.h
    include/pj_widgets/LayerListView.h
    include/pj_widgets/MarkerTimeline.h
    include/pj_widgets/TimeFormat.h
    include/pj_widgets/MessageBox.h
    include/pj_widgets/Search.h
    include/pj_widgets/ProgressBar.h
    include/pj_widgets/ProgressDialog.h
    include/pj_widgets/RealSlider.h
    include/pj_widgets/RangeSlider.h
    include/pj_widgets/RasterFrame.h
    include/pj_widgets/RecentFilesMenu.h
    include/pj_widgets/RenderingWarningLabel.h
    include/pj_widgets/RhiBlend.h
    include/pj_widgets/ScrubberBase.h
    include/pj_widgets/SectionHeaderBand.h
    include/pj_widgets/StateColors.h
    include/pj_widgets/StateTransitionsView.h
    include/pj_widgets/Style.h
    include/pj_widgets/SvgButton.h
    include/pj_widgets/AppSettings.h
    include/pj_widgets/SvgUtil.h
    include/pj_widgets/Scrollbar.h
    include/pj_widgets/TailFollowOverlay.h
    include/pj_widgets/Timeline.h
    include/pj_widgets/ToastManager.h
    include/pj_widgets/ToastNotification.h
    include/pj_widgets/ToggleSwitch.h
    include/pj_widgets/VisualizationPlaceholderWidget.h
)

# The easter egg GIFs are committed encrypted. Release CI passes the key (the PJ_EASTER_EGG_KEY GitHub secret) through
# the environment at configure time; without it the easter egg is off. The production browser build is configured
# locally, so the key must be in that shell's environment too. Set on one source file so a key change recompiles
# only it.
if(NOT "$ENV{PJ_EASTER_EGG_KEY}" STREQUAL "")
    set_property(SOURCE src/VisualizationPlaceholderWidget.cpp APPEND PROPERTY
        COMPILE_DEFINITIONS "PJ_EASTER_EGG_KEY=\"$ENV{PJ_EASTER_EGG_KEY}\"")
endif()
# The browser bundle leaves the GIFs out and fetches the one it shows from the asset host by file name.
if(EMSCRIPTEN)
    file(GLOB _pj_easter_eggs CONFIGURE_DEPENDS RELATIVE "${CMAKE_SOURCE_DIR}/resources/gif"
        "${CMAKE_SOURCE_DIR}/resources/gif/*.gif.enc")
    list(JOIN _pj_easter_eggs "," _pj_easter_egg_names)
    set_property(SOURCE src/VisualizationPlaceholderWidget.cpp APPEND PROPERTY
        COMPILE_DEFINITIONS "PJ_EASTER_EGG_NAMES=\"${_pj_easter_egg_names}\"")
endif()

# The retro helper uses QProcess, QLocalSocket, and QSharedMemory, none of which
# represent a browser capability. Browser rendering stays in-process.
if(NOT EMSCRIPTEN)
    target_sources(pj_widgets PRIVATE
        src/RasterStreamView.cpp
        include/pj_widgets/RasterStreamView.h)
endif()

set_target_properties(pj_widgets PROPERTIES
    AUTOMOC ON
    AUTOUIC ON
    AUTOUIC_SEARCH_PATHS ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_include_directories(pj_widgets PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/raster/ipc>
)

target_link_libraries(pj_widgets PUBLIC
    pj_fnv1a
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Svg
    Qt6::Widgets
)
# <rhi/qrhi.h> (backend logging); Qt 6.11 no longer leaks GuiPrivate transitively.
target_link_libraries(pj_widgets PRIVATE Qt6::GuiPrivate)

if(PJ_BUILD_TESTS)
    add_subdirectory(tests)
endif()

# Both demo trees are pj_widgets demo apps: demos/ (standalone widget demos) and demo/ (the framework demo).
# PJ_BUILD_WIDGET_DEMOS governs both, so --no-widget-demos removes all of them; demos/ also follows the global
# PJ_BUILD_DEMOS like every other module's demos.
option(PJ_BUILD_WIDGET_DEMOS "Build pj_widgets demo apps" ${PJ_BUILD_TESTS})
if(PJ_BUILD_DEMOS AND PJ_BUILD_WIDGET_DEMOS AND NOT EMSCRIPTEN)
    add_subdirectory(demos)
endif()

if(PJ_BUILD_WIDGET_DEMOS)
    add_subdirectory(demo)
endif()
