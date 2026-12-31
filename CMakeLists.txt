cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Override with -DCMAKE_OSX_ARCHITECTURES=x86_64")
# Version: -DMICCHAIN_VERSION, else env MICCHAIN_VERSION, else `git describe`, else 0.0.0-dev. A leading "v" is stripped.
set(_mc_version "${MICCHAIN_VERSION}")
unset(MICCHAIN_VERSION CACHE) # one-shot: a later configure without -D falls back to env/git instead of a stale cache value
if(NOT _mc_version STREQUAL "")
elseif(NOT "$ENV{MICCHAIN_VERSION}" STREQUAL "")
    set(_mc_version "$ENV{MICCHAIN_VERSION}")
else()
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND "${GIT_EXECUTABLE}" describe --tags --always --dirty
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" OUTPUT_VARIABLE _mc_version
            OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _mc_git_rc ERROR_QUIET)
        if(NOT _mc_git_rc EQUAL 0)
            set(_mc_version "")
        endif()
    endif()
    if(_mc_version STREQUAL "")
        set(_mc_version "0.0.0-dev")
    endif()
endif()
string(REGEX REPLACE "^[vV]" "" MICCHAIN_VERSION_FULL "${_mc_version}")
if(MICCHAIN_VERSION_FULL MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)")
    set(MICCHAIN_VERSION_NUMERIC "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}")
else()
    set(MICCHAIN_VERSION_NUMERIC "0.0.0")
endif()
message(STATUS "MicChain version: ${MICCHAIN_VERSION_FULL} (numeric ${MICCHAIN_VERSION_NUMERIC})")

project(MicChain VERSION ${MICCHAIN_VERSION_NUMERIC} LANGUAGES C CXX OBJCXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 20)

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.18-security GIT_SHALLOW ON)
FetchContent_Declare(Catch2 GIT_REPOSITORY https://github.com/catchorg/Catch2.git GIT_TAG v3.9.1 GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE Catch2)

set(MICCHAIN_JUCE_DEFS
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_AU=1 JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1)

# Inter fonts (SIL OFL, assets/fonts/OFL.txt) and UI icons; accessed via src/ui/Theme.h (theme::font / theme::icon).
juce_add_binary_data(micchain_assets HEADER_NAME MicChainAssets.h NAMESPACE MicChainAssets SOURCES
    assets/fonts/Inter-Regular.ttf assets/fonts/Inter-Bold.ttf
    assets/ui-icons/checkbox-on.svg assets/ui-icons/checkbox-off.svg assets/ui-icons/drag-handle.svg
    assets/ui-icons/dropdown-chevron.svg assets/ui-icons/edit.svg assets/ui-icons/remove.svg assets/ui-icons/question.svg)

# The app's identity: Info.plist, code signature, updater and status item. scripts/package.sh checks it independently.
set(MICCHAIN_BUNDLE_ID com.lacedon.micchain.app)
add_library(micchain_core STATIC src/core/Placeholder.cpp src/platform/mac/AggregateDevice.mm src/platform/mac/LoginItem.mm src/platform/mac/MicAccess.mm src/platform/mac/HotKey.mm src/platform/mac/StatusItem.mm src/platform/mac/DeviceWatcher.mm src/platform/mac/BlackHoleConsumers.mm src/engine/AutoListen.cpp src/engine/DeviceDecision.cpp src/app/MenuBar.cpp
    src/engine/Engine.cpp src/engine/Latency.cpp src/engine/Routing.cpp src/engine/DeviceSetup.cpp src/engine/Onset.cpp
    src/engine/Meter.cpp src/engine/NodeBase.cpp src/engine/NodeRegistry.cpp src/engine/Chain.cpp src/engine/ChainController.cpp
    src/nodes/GainNode.cpp src/nodes/GateNode.cpp src/nodes/CompressorNode.cpp src/nodes/LimiterNode.cpp src/nodes/EqNode.cpp src/nodes/DeEsserNode.cpp src/nodes/PitchNode.cpp src/nodes/BuiltInNodes.cpp
    src/engine/PluginScanner.cpp src/engine/PluginNode.cpp src/engine/PluginLoadGuard.cpp src/engine/PlaceholderNode.cpp src/persistence/ChainSerializer.cpp src/persistence/PresetStore.cpp src/persistence/PresetFile.cpp src/persistence/PresetLink.cpp src/persistence/AutoSaver.cpp src/persistence/SettingsStore.cpp src/app/AppMenu.cpp src/update/UpdateLogic.cpp src/update/UpdatePackage.cpp src/update/Updater.cpp src/platform/mac/BundleOps.mm src/platform/mac/Text.mm src/platform/mac/CommandPort.mm src/platform/mac/Keyboard.mm
    src/ui/NodeTile.cpp src/ui/NodeCanvas.cpp src/ui/EqCurveEditor.cpp src/ui/Inspector.cpp src/ui/PluginEditorWindow.cpp src/ui/PluginScanJob.cpp src/ui/HeaderBar.cpp
    src/ui/Theme.cpp src/ui/MicChainLookAndFeel.cpp src/ui/AddChainPanel.cpp)
target_include_directories(micchain_core PUBLIC src)
target_compile_definitions(micchain_core PUBLIC ${MICCHAIN_JUCE_DEFS} PRIVATE MICCHAIN_BUNDLE_ID="${MICCHAIN_BUNDLE_ID}")
target_link_libraries(micchain_core PUBLIC
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_gui_extra juce::juce_cryptography
    PRIVATE micchain_assets juce::juce_recommended_config_flags)
target_link_libraries(micchain_core PUBLIC "-framework CoreAudio" "-framework CoreFoundation" "-framework ServiceManagement" "-framework AppKit" "-framework CoreAudioKit" "-framework AVFoundation" "-framework Carbon")

juce_add_gui_app(MicChain
    PRODUCT_NAME "MicChain"
    BUNDLE_ID ${MICCHAIN_BUNDLE_ID}
    VERSION "${MICCHAIN_VERSION_FULL}"             # CFBundleShortVersionString
    BUILD_VERSION "${MICCHAIN_VERSION_NUMERIC}"    # CFBundleVersion (must be numeric)
    ICON_BIG ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon/MicChain-1024.png
    ICON_SMALL ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon/MicChain-1024.png
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "MicChain processes your microphone signal in real time.")
target_sources(MicChain PRIVATE src/app/Main.cpp src/app/MainWindow.cpp src/app/Cli.cpp src/app/AppUpdates.cpp)
target_compile_definitions(MicChain PRIVATE JUCE_APPLICATION_NAME_STRING="MicChain" JUCE_APPLICATION_VERSION_STRING="${MICCHAIN_VERSION_FULL}"
    MICCHAIN_BUNDLE_ID="${MICCHAIN_BUNDLE_ID}")
add_dependencies(MicChain micchain_scanner)
# Link again when the helper changes, so that POST_BUILD copies and signs it (add_dependencies only sets the order).
set_property(TARGET MicChain APPEND PROPERTY LINK_DEPENDS $<TARGET_FILE:micchain_scanner>)
# Bundle the scan helper next to the app executable (Main.cpp resolves it there); re-sign ad hoc since the bundle changed.
# The fixed designated requirement makes macOS treat every build as the same app (Launch at Login). Not for the scanner.
add_custom_command(TARGET MicChain POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:micchain_scanner> $<TARGET_FILE_DIR:MicChain>/micchain_scanner
    COMMAND codesign --force --sign - $<TARGET_FILE_DIR:MicChain>/micchain_scanner
    COMMAND codesign --force --sign - "-r=designated => identifier \"${MICCHAIN_BUNDLE_ID}\"" $<TARGET_BUNDLE_DIR:MicChain>
    VERBATIM)
target_link_libraries(MicChain PRIVATE micchain_core juce::juce_recommended_warning_flags)
# Plugins must not bind to our JUCE symbols (#74).
target_link_options(MicChain PRIVATE "LINKER:-no_exported_symbols")

juce_add_console_app(micchain_latency PRODUCT_NAME "micchain_latency")
target_sources(micchain_latency PRIVATE tools/latency/main.cpp)
target_compile_definitions(micchain_latency PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(micchain_latency PRIVATE micchain_core juce::juce_recommended_warning_flags)

juce_add_console_app(micchain_bench PRODUCT_NAME "micchain_bench")
target_sources(micchain_bench PRIVATE tools/bench/main.cpp)
target_compile_definitions(micchain_bench PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(micchain_bench PRIVATE micchain_core juce::juce_recommended_warning_flags)

juce_add_console_app(micchain_scanner PRODUCT_NAME "micchain_scanner")
target_sources(micchain_scanner PRIVATE tools/scanner/main.cpp)
target_compile_definitions(micchain_scanner PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 ${MICCHAIN_JUCE_DEFS})
target_link_libraries(micchain_scanner PRIVATE "-framework CoreAudioKit" juce::juce_audio_processors juce::juce_recommended_warning_flags)
target_link_options(micchain_scanner PRIVATE "LINKER:-no_exported_symbols")

# micchain_tests keeps its exports: AllocHook.cpp's operator new must also see allocations inside system libraries.
enable_testing()
add_executable(micchain_tests tests/SmokeTests.cpp tests/AggregateDeviceTests.cpp
    tests/LatencyTests.cpp tests/RoutingTests.cpp tests/EngineTests.cpp tests/OnsetTests.cpp tests/NodeTests.cpp
    tests/AllocHook.cpp tests/ChainTests.cpp tests/RtSafetyTests.cpp tests/ChainSwapTests.cpp tests/GainNodeTests.cpp tests/GateNodeTests.cpp tests/CompressorNodeTests.cpp tests/LimiterNodeTests.cpp tests/EqNodeTests.cpp tests/DeEsserNodeTests.cpp tests/PitchNodeTests.cpp tests/DefaultChainTests.cpp tests/ChainControllerTests.cpp tests/NodeCanvasTests.cpp tests/InspectorTests.cpp tests/PersistenceTests.cpp tests/PresetFileTests.cpp tests/MenuBarTests.cpp tests/DeviceDecisionTests.cpp tests/DeviceWatcherTests.cpp tests/AutoListenTests.cpp tests/BlackHoleConsumersTests.cpp tests/PluginScannerTests.cpp tests/PluginNodeTests.cpp tests/PluginLoadGuardTests.cpp tests/PluginUiTests.cpp tests/HeaderBarTests.cpp tests/LookAndFeelTests.cpp tests/ThemePaletteTests.cpp tests/SettingsStoreTests.cpp tests/HotKeyTests.cpp tests/ThemedUiTests.cpp tests/AppMenuTests.cpp tests/AddChainTests.cpp tests/MainWindowTests.cpp tests/KeyboardFocusTests.cpp tests/KeyboardTests.mm src/app/MainWindow.cpp tests/CommandPortTests.cpp tests/CliTests.cpp src/app/Cli.cpp tests/SnapshotTests.cpp tests/UpdateLogicTests.cpp tests/UpdatePackageTests.cpp tests/UpdaterTests.cpp tests/Main.cpp)
target_link_libraries(micchain_tests PRIVATE micchain_core Catch2::Catch2)
add_dependencies(micchain_tests micchain_scanner)
target_compile_definitions(micchain_tests PRIVATE MICCHAIN_SCANNER_PATH="$<TARGET_FILE:micchain_scanner>")
# same version define as the app (appVersionLabel), taken from the MicChain target so the two never diverge
get_target_property(MICCHAIN_APP_DEFS MicChain COMPILE_DEFINITIONS)
list(FILTER MICCHAIN_APP_DEFS INCLUDE REGEX "^JUCE_APPLICATION_VERSION_STRING=")
target_compile_definitions(micchain_tests PRIVATE ${MICCHAIN_APP_DEFS})
include(Catch)
catch_discover_tests(micchain_tests)
