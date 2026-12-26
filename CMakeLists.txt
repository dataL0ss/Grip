cmake_minimum_required(VERSION 3.24)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

project(Grip VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_TESTING "Build Grip tests" ON)
option(BUILD_APP "Build the Grip desktop app" ON)

if(WIN32)
    include(FetchContent)
    FetchContent_Declare(nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
        URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
    )
    set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
    set(JSON_Install OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(nlohmann_json)

    FetchContent_Declare(ViGEmClient
        URL https://github.com/nefarius/ViGEmClient/archive/b66d02d57e32cc8595369c53418b843e958649b4.tar.gz
    )
    set(ViGEmClient_DLL OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(ViGEmClient)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi-hidraw)
    pkg_check_modules(LIBUDEV REQUIRED IMPORTED_TARGET libudev)
    pkg_check_modules(SDBUSCPP REQUIRED IMPORTED_TARGET sdbus-c++)
    find_package(nlohmann_json REQUIRED)
endif()

function(grip_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(grip_common STATIC
    src/common/keycodes.cpp
    src/common/report_decoder.cpp
    src/common/analog_math.cpp
    src/common/rumble_mixer.cpp
    src/common/profile.cpp
    src/common/remapper.cpp
)
target_include_directories(grip_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(grip_common PUBLIC nlohmann_json::nlohmann_json)
if(WIN32)
    target_link_libraries(grip_common PUBLIC ole32 shell32 advapi32)
endif()
grip_warnings(grip_common)

if(WIN32)
    add_executable(gripctl
        src/cli/gripctl.cpp
        src/platform/win32/win_pipe_ipc.cpp
    )
    target_include_directories(gripctl PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(gripctl PRIVATE grip_common advapi32)
    grip_warnings(gripctl)

    if(BUILD_APP)
        find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Svg Widgets)
        qt_standard_project_setup(REQUIRES 6.5)
        qt_policy(SET QTP0004 NEW)
        qt_add_executable(Grip WIN32
            src/app/theme_watcher.cpp
            src/app/backend_bridge.cpp
            src/app/backend_bridge_win.cpp
            src/app/tray_icon.cpp
            src/app/main.cpp
            src/daemon/bragi_client.cpp
            src/platform/win32/win_hid.cpp
            src/platform/win32/vigem_output.cpp
            src/platform/win32/wasapi_audio.cpp
            src/platform/win32/win_window_watcher.cpp
            src/platform/win32/win_pipe_ipc.cpp
            src/platform/win32/win_engine.cpp
            packaging/windows/grip.rc
        )
        qt_add_qml_module(Grip
            URI Grip
            VERSION 1.0
            QML_FILES
                src/app/qml/Main.qml
                src/app/qml/GripButton.qml
                src/app/qml/GripIcon.qml
                src/app/qml/ControllerVisual.qml
                src/app/qml/CalibrationWizard.qml
                src/app/qml/DashboardTab.qml
                src/app/qml/MappingsTab.qml
                src/app/qml/SticksTriggersTab.qml
                src/app/qml/LightingAudioTab.qml
                src/app/qml/ProfilesTab.qml
                src/app/qml/StickPlot.qml
                src/app/qml/CurveEditor.qml
            RESOURCES
                src/app/assets/scuf_front.png
                src/app/assets/scuf_back.png
        )
        target_include_directories(Grip PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(Grip PRIVATE
            grip_common
            ViGEmClient::ViGEmClient
            Qt6::Core
            Qt6::Gui
            Qt6::Quick
            Qt6::QuickControls2
            Qt6::Svg
            Qt6::Widgets
            setupapi
            hid
            cfgmgr32
            ole32
            uuid
            user32
            advapi32
            shell32
        )
        grip_warnings(Grip)
    endif()
else()
    add_executable(grip-probe
        src/probe/grip_probe.cpp
    )
    target_link_libraries(grip-probe PRIVATE PkgConfig::HIDAPI PkgConfig::LIBUDEV)
    grip_warnings(grip-probe)

    add_executable(gripd
        src/daemon/device_discovery.cpp
        src/daemon/bragi_client.cpp
        src/daemon/uinput_output.cpp
        src/daemon/audio_controller.cpp
        src/daemon/hyprland_watcher.cpp
        src/daemon/dbus_server.cpp
        src/daemon/main.cpp
    )
    target_include_directories(gripd PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(gripd PRIVATE
        grip_common
        PkgConfig::LIBUDEV
        PkgConfig::SDBUSCPP
        pthread
    )
    grip_warnings(gripd)

    add_executable(gripctl
        src/cli/gripctl.cpp
    )
    target_include_directories(gripctl PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(gripctl PRIVATE
        PkgConfig::SDBUSCPP
        nlohmann_json::nlohmann_json
    )
    grip_warnings(gripctl)

    if(BUILD_APP AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/app/main.cpp")
        find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Svg)
        qt_standard_project_setup(REQUIRES 6.5)
        qt_policy(SET QTP0004 NEW)
        qt_add_executable(grip-app
            src/app/theme_watcher.cpp
            src/app/backend_bridge.cpp
            src/app/main.cpp
        )
        qt_add_qml_module(grip-app
            URI Grip
            VERSION 1.0
            QML_FILES
                src/app/qml/Main.qml
                src/app/qml/GripButton.qml
                src/app/qml/GripIcon.qml
                src/app/qml/ControllerVisual.qml
                src/app/qml/CalibrationWizard.qml
                src/app/qml/DashboardTab.qml
                src/app/qml/MappingsTab.qml
                src/app/qml/SticksTriggersTab.qml
                src/app/qml/LightingAudioTab.qml
                src/app/qml/ProfilesTab.qml
                src/app/qml/StickPlot.qml
                src/app/qml/CurveEditor.qml
            RESOURCES
                src/app/assets/scuf_front.png
                src/app/assets/scuf_back.png
        )
        target_include_directories(grip-app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(grip-app PRIVATE
            grip_common
            PkgConfig::SDBUSCPP
            Qt6::Core
            Qt6::Gui
            Qt6::Quick
            Qt6::QuickControls2
            Qt6::Svg
        )
        grip_warnings(grip-app)
    endif()
endif()

if(BUILD_TESTING)
    enable_testing()
    if(WIN32)
        FetchContent_Declare(googletest
            URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
        )
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
        set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(googletest)
    else()
        find_package(GTest REQUIRED)
    endif()

    add_executable(grip_unit_tests
        tests/unit/test_common.cpp
    )
    target_link_libraries(grip_unit_tests PRIVATE grip_common GTest::gtest_main)
    grip_warnings(grip_unit_tests)
    include(GoogleTest)
    if(WIN32)
        gtest_discover_tests(grip_unit_tests DISCOVERY_MODE PRE_TEST)
    else()
        gtest_discover_tests(grip_unit_tests)
    endif()

    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    if(WIN32)
        add_test(
            NAME Grip.E2E_Pipe
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/test_e2e_pipe.py
                    $<TARGET_FILE:Grip> $<TARGET_FILE:gripctl>
        )
        set_tests_properties(Grip.E2E_Pipe PROPERTIES TIMEOUT 60)
    else()
        add_test(
            NAME Grip.E2E_Dbus_CLI_And_App
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/test_e2e_dbus.py ${CMAKE_CURRENT_BINARY_DIR}
        )
    endif()
endif()
