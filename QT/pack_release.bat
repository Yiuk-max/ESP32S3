@echo off
setlocal enabledelayedexpansion
rem ============================================================
rem  pack_release.bat - one-click build & package host app
rem
rem  Steps:
rem    1. locate Qt / MinGW / CMake  (auto-detect, or set overrides below)
rem    2. configure + build Esp32TelemetryPanel in Release
rem    3. run windeployqt to collect Qt runtime DLLs
rem    4. assemble everything into  .\release\
rem    5. create  .\release\Esp32TelemetryPanel_v<VER>.zip
rem
rem  Output: .\release\  (runnable app + tools\ + usage.txt + zip)
rem ============================================================

cd /d "%~dp0"
set "SRC_DIR=%~dp0"
set "SRC_DIR=%SRC_DIR:~0,-1%"

rem ---------- optional manual overrides (edit here if auto-detect fails) ----------
set "QT_PREFIX_OVERRIDE="
set "MINGW_BIN_OVERRIDE="
set "CMAKE_BIN_OVERRIDE="

rem ---------- build / output locations ----------
set "BUILD_DIR=%SRC_DIR%\build\Desktop_Qt_6_11_1_MinGW_64_bit-Release"
set "RELEASE_DIR=%SRC_DIR%\release"

echo.
echo ==================================================
echo   Esp32TelemetryPanel  release packager
echo ==================================================

rem ---------- 1. locate toolchain ----------
echo.
echo  [1/5] Locating toolchain ...

set "QT_PREFIX="
if defined QT_PREFIX_OVERRIDE set "QT_PREFIX=%QT_PREFIX_OVERRIDE%"
if not defined QT_PREFIX (
    for %%r in (D:\QT C:\Qt E:\Qt) do call :find_qt "%%r"
    goto :after_find_qt
)
:find_qt
if defined QT_PREFIX exit /b 0
set "_root=%~1"
if not exist "%_root%\" exit /b 0
for /f "delims=" %%v in ('dir /b /ad "%_root%" 2^>nul ^| findstr /r "^[0-9]"') do (
    if not defined QT_PREFIX if exist "%_root%\%%v\mingw_64\bin\qmake.exe" set "QT_PREFIX=%_root%\%%v\mingw_64"
)
exit /b 0
:after_find_qt
if not defined QT_PREFIX (
    echo   [ERROR] Qt ^(mingw_64^) not found. Set QT_PREFIX_OVERRIDE at top of this script.
    goto :fail
)
echo   Qt      : %QT_PREFIX%

set "MINGW_BIN="
if defined MINGW_BIN_OVERRIDE set "MINGW_BIN=%MINGW_BIN_OVERRIDE%"
if not defined MINGW_BIN (
    for /d %%d in ("D:\QT\Tools\mingw*_64" "C:\Qt\Tools\mingw*_64" "%QT_PREFIX%\..\..\Tools\mingw*_64") do (
        if not defined MINGW_BIN if exist "%%~d\bin\g++.exe" set "MINGW_BIN=%%~d\bin"
    )
)
if not defined MINGW_BIN (
    echo   [ERROR] MinGW ^(g++^) not found. Set MINGW_BIN_OVERRIDE at top of this script.
    goto :fail
)
echo   MinGW   : %MINGW_BIN%

set "CMAKE_EXE="
if defined CMAKE_BIN_OVERRIDE set "CMAKE_EXE=%CMAKE_BIN_OVERRIDE%\cmake.exe"
if not defined CMAKE_EXE if exist "D:\QT\Tools\CMake_64\bin\cmake.exe" set "CMAKE_EXE=D:\QT\Tools\CMake_64\bin\cmake.exe"
if not defined CMAKE_EXE if exist "%QT_PREFIX%\..\..\Tools\CMake_64\bin\cmake.exe" set "CMAKE_EXE=%QT_PREFIX%\..\..\Tools\CMake_64\bin\cmake.exe"
if not defined CMAKE_EXE (
    where cmake >nul 2>nul
    if not errorlevel 1 set "CMAKE_EXE=cmake"
)
if not defined CMAKE_EXE (
    echo   [ERROR] cmake not found. Set CMAKE_BIN_OVERRIDE at top of this script.
    goto :fail
)
echo   CMake   : %CMAKE_EXE%

set "WINDEPLOYQT=%QT_PREFIX%\bin\windeployqt.exe"
if not exist "%WINDEPLOYQT%" (
    echo   [ERROR] windeployqt.exe not found in %QT_PREFIX%\bin
    goto :fail
)

rem put Qt + MinGW on PATH so cmake finds mingw32-make and windeployqt finds g++
set "PATH=%QT_PREFIX%\bin;%MINGW_BIN%;%PATH%"

rem ---------- 2. configure ----------
echo.
echo  [2/5] CMake configure ^(Release^) ...
"%CMAKE_EXE%" -S "%SRC_DIR%" -B "%BUILD_DIR%" -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="%QT_PREFIX%" -DCMAKE_CXX_COMPILER="%MINGW_BIN%\g++.exe"
if errorlevel 1 (
    echo   [ERROR] CMake configure failed.
    goto :fail
)

rem ---------- 3. build ----------
echo.
echo  [3/5] Building ...
"%CMAKE_EXE%" --build "%BUILD_DIR%" --parallel
if errorlevel 1 (
    echo   [ERROR] Build failed.
    goto :fail
)

set "EXE=%BUILD_DIR%\Esp32TelemetryPanel.exe"
if not exist "%EXE%" (
    echo   [ERROR] %EXE% not found after build.
    goto :fail
)

rem ---------- 4. deploy Qt runtime ----------
echo.
echo  [4/5] Deploying Qt runtime ^(windeployqt^) ...
if exist "%RELEASE_DIR%" rmdir /s /q "%RELEASE_DIR%"
mkdir "%RELEASE_DIR%"
copy /y "%EXE%" "%RELEASE_DIR%\" >nul

"%WINDEPLOYQT%" --release --no-translations --no-opengl-sw --no-system-d3d-compiler --compiler-runtime "%RELEASE_DIR%\Esp32TelemetryPanel.exe"
if errorlevel 1 (
    echo   [WARN] windeployqt reported an error - continuing anyway.
)

rem ---------- 5. assemble ----------
echo.
echo  [5/5] Copying tools + docs, creating zip ...
xcopy /e /i /y "%SRC_DIR%\tools" "%RELEASE_DIR%\tools" >nul
if exist "%SRC_DIR%\usage.txt" copy /y "%SRC_DIR%\usage.txt" "%RELEASE_DIR%\" >nul

set "VER="
for /f "tokens=3" %%v in ('findstr /c:"VERSION 1.0.0" "%SRC_DIR%\CMakeLists.txt"') do set "VER=%%v"
if not defined VER set "VER=1.0.0"

set "ZIP=%RELEASE_DIR%\Esp32TelemetryPanel_v%VER%.zip"
set "ZIP_TMP=%TEMP%\Esp32TelemetryPanel_v%VER%.zip"
if exist "%ZIP_TMP%" del /q "%ZIP_TMP%"
powershell -NoProfile -ExecutionPolicy Bypass -Command "Compress-Archive -Path '%RELEASE_DIR%\*' -DestinationPath '%ZIP_TMP%' -Force"
if exist "%ZIP_TMP%" move /y "%ZIP_TMP%" "%ZIP%" >nul
if not exist "%ZIP%" echo   [WARN] zip creation failed - app folder is still complete.

echo.
echo ==================================================
echo   Done!
echo   App folder : %RELEASE_DIR%
echo   Zip        : %ZIP%
echo ==================================================
pause
exit /b 0

:fail
echo.
echo   Packaging aborted. See messages above.
pause
exit /b 1

