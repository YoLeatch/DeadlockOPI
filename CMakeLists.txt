cmake_minimum_required(VERSION 3.22)
project(DeadlockOPI VERSION 0.1.0 LANGUAGES CXX)

if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(OPI_ENABLE_SANITIZERS "Enable ASan + UBSan on GCC/Clang" OFF)
option(OPI_BUILD_TESTS "Build C++ unit tests" ON)
set(OPI_WEBVIEW2_DIR "" CACHE PATH "Optional path to extracted Microsoft.Web.WebView2 NuGet package")

add_library(opi_core STATIC
    src/core/src/Sha256.cpp
    src/core/src/Kv1AstPatcher.cpp
    src/core/src/HardwareProfile.cpp
    src/core/src/BackendSelector.cpp
    src/core/src/CpuTopologyPlanner.cpp
    src/core/src/ConVarCatalog.cpp
    src/core/src/SteamDiscovery.cpp
    src/core/src/PlatformAdapter.cpp
    src/core/src/SnapshotTx.cpp
    src/core/src/TelemetryModel.cpp
    src/core/src/BottleneckClassifier.cpp
    src/core/src/BenchmarkHarness.cpp
    src/core/src/ShaderCachePolicy.cpp
    src/core/src/PrivacySanitizer.cpp
    src/core/src/SettingsStore.cpp
    src/core/src/OpiOrchestrator.cpp
    src/core/src/VpkSidecarClient.cpp
)

target_include_directories(opi_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

if(MSVC)
    target_compile_options(opi_core PRIVATE /W4 /EHsc /utf-8 /D_CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(opi_core PRIVATE -Wall -Wextra -Wpedantic)
    if(OPI_ENABLE_SANITIZERS)
        target_compile_options(opi_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(opi_core PUBLIC -fsanitize=address,undefined)
    endif()
endif()

add_executable(opi_cli src/cli/main.cpp)
target_link_libraries(opi_cli PRIVATE opi_core)
if(MSVC)
    target_compile_options(opi_cli PRIVATE /W4 /EHsc /utf-8 /D_CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(opi_cli PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
    add_executable(DeadlockOPI WIN32
        src/platform/windows/LauncherMain.cpp
        src/platform/windows/WinPlatformAdapter.cpp
        src/platform/windows/PresentMonBridge.cpp
        src/platform/windows/EmbeddedUiAssets.cpp
        src/platform/windows/resources.rc
    )
    target_include_directories(DeadlockOPI PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/windows)
    target_compile_definitions(DeadlockOPI PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    target_link_libraries(DeadlockOPI PRIVATE opi_core dxgi ole32 shell32 advapi32 user32 gdi32)

    if(OPI_WEBVIEW2_DIR AND EXISTS "${OPI_WEBVIEW2_DIR}/build/native/include/WebView2.h")
        target_include_directories(DeadlockOPI PRIVATE "${OPI_WEBVIEW2_DIR}/build/native/include")
        target_compile_definitions(DeadlockOPI PRIVATE OPI_HAS_WEBVIEW2=1)
        if(EXISTS "${OPI_WEBVIEW2_DIR}/build/native/x64/WebView2LoaderStatic.lib")
            target_link_libraries(DeadlockOPI PRIVATE "${OPI_WEBVIEW2_DIR}/build/native/x64/WebView2LoaderStatic.lib")
        endif()
    endif()

    if(MSVC)
        target_compile_options(DeadlockOPI PRIVATE /W4 /EHsc /utf-8 /D_CRT_SECURE_NO_WARNINGS)
        # app.manifest is already embedded by resources.rc
        target_link_options(DeadlockOPI PRIVATE /MANIFEST:NO)
    endif()
endif()

if(OPI_BUILD_TESTS)
    enable_testing()
    set(OPI_TEST_NAMES
        sha256_test
        kv1_ast_patcher_test
        convar_catalog_policy_test
        steam_discovery_test
        snapshot_tx_test
        hw_recommender_backend_test
        cpu_topology_planner_test
        telemetry_classifier_test
        benchmark_harness_test
        privacy_settings_test
        vpk_sidecar_client_test
    )
    foreach(t ${OPI_TEST_NAMES})
        add_executable(${t} tests/cpp/${t}.cpp)
        target_link_libraries(${t} PRIVATE opi_core)
        target_compile_definitions(${t} PRIVATE
            OPI_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
            OPI_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
        )
        if(MSVC)
            target_compile_options(${t} PRIVATE /W4 /EHsc /utf-8 /D_CRT_SECURE_NO_WARNINGS)
        else()
            target_compile_options(${t} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME ${t} COMMAND ${t})
    endforeach()
endif()
