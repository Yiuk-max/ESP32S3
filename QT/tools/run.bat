@echo off
rem ============================================================
rem  ESP32 GIF single-file processor (called by Qt host tool)
rem  usage: run.bat <input_gif> <output_dir>
rem  output: <output_dir>/frames/*.png + manifest.txt + preview.gif
rem  deps: Python 3 + Pillow + numpy (with "Add Python to PATH")
rem ============================================================
setlocal
cd /d "%~dp0"

set "EXTRA_ARGS=--size 160 --fps 20 --threshold 0.015"

rem --- find python (prefer python, fallback py -3) ---
set "PY="
where python >nul 2>nul && set "PY=python"
if not defined PY (
    where py >nul 2>nul && set "PY=py -3"
)
if not defined PY (
    echo [ERROR] Python 3 not found. Please install Python and check "Add Python to PATH".
    exit /b 1
)

if "%~1"=="" (
    echo [ERROR] missing input gif path
    exit /b 1
)
if "%~2"=="" (
    echo [ERROR] missing output dir
    exit /b 1
)

echo [RUN] %PY% gif_prepare.py "%~1" "%~2" %EXTRA_ARGS%
%PY% gif_prepare.py "%~1" "%~2" %EXTRA_ARGS%
exit /b %errorlevel%
