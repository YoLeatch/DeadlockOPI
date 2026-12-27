@echo off
setlocal enabledelayedexpansion

set BUILD_DIR=build-win
set RUN_TESTS=0
if /I "%~1"=="tests" set RUN_TESTS=1

if exist "third_party\webview2\build\native\include\WebView2.h" (
    set WV2_ARG=-DOPI_WEBVIEW2_DIR=%CD%\third_party\webview2
) else (
    set WV2_ARG=
)

cmake -S . -B "%BUILD_DIR%" -A x64 -DCMAKE_BUILD_TYPE=Release %WV2_ARG%
if errorlevel 1 exit /b 1

cmake --build "%BUILD_DIR%" --config Release --parallel
if errorlevel 1 exit /b 1

if "%RUN_TESTS%"=="1" (
    ctest --test-dir "%BUILD_DIR%" -C Release --output-on-failure
    if errorlevel 1 exit /b 1
)

echo Build succeeded: %BUILD_DIR%\Release\DeadlockOPI.exe
