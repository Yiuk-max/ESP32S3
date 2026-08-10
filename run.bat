@echo off
rem ============================================
rem  ESP32 GIF 批量处理脚本
rem  用法: 双击本文件运行
rem  行为: 自动处理 input 文件夹里的所有 GIF
rem        每成功处理一个, 就删除该 GIF 源文件
rem ============================================
setlocal enabledelayedexpansion
cd /d "%~dp0"

rem --- 可在此调整传给 gif_prepare.py 的额外参数 ---
set "EXTRA_ARGS=--size 160 --fps 20 --threshold 0.015"

echo ============================================
echo  ESP32 GIF 批量处理工具
echo ============================================

rem --- 创建 input 文件夹 ---
if not exist "input" mkdir "input"

rem --- 查找 Python (python 或 py -3) ---
set "PY="
where python >nul 2>nul && set "PY=python"
if not defined PY (
    where py >nul 2>nul && set "PY=py -3"
)
if not defined PY (
    echo [错误] 未找到 Python，请先安装 Python 3 并勾选 "Add Python to PATH"
    echo.
    pause
    exit /b 1
)

rem --- 统计变量 ---
set /a TOTAL=0
set /a OK=0
set /a FAIL=0

echo.
echo 正在扫描 input 文件夹中的 GIF 文件 ...
echo.

rem --- 遍历 input 中所有 .gif (忽略大小写) ---
for /f "delims=" %%f in ('dir /b /a-d "input\*.gif" 2^>nul') do (
    set /a TOTAL+=1
    set "NAME=%%~nf"
    set "OUTDIR=output\!NAME!"

    echo [!TOTAL!] 处理: %%f
    echo     输出: !OUTDIR!

    !PY! gif_prepare.py "input\%%f" "!OUTDIR!" %EXTRA_ARGS%
    if errorlevel 1 (
        echo     [失败] 处理出错，已保留原文件，请检查后手动处理
        set /a FAIL+=1
    ) else (
        rem 二次确认: 输出里确实生成了 manifest.txt 才删除源文件
        if exist "!OUTDIR!\manifest.txt" (
            del /q "input\%%f"
            echo     [成功] 已处理并删除: %%f
            set /a OK+=1
        ) else (
            echo     [失败] 未生成 manifest.txt，已保留原文件
            set /a FAIL+=1
        )
    )
    echo.
)

rem --- 汇总 ---
echo ============================================
if %TOTAL% equ 0 (
    echo input 文件夹中没有找到 GIF 文件。
    echo 请把要处理的 GIF 放入 input 文件夹后重新运行本脚本。
) else (
    echo 处理完成: 共 %TOTAL% 个, 成功 %OK% 个, 失败 %FAIL% 个。
)
echo 输出目录: output\   (每个 GIF 一个子文件夹)
echo ============================================
pause
