@echo off
setlocal

echo ========================================
echo   XLLM Single Header Builder
echo ========================================
echo.

set SCRIPT_DIR=%~dp0
set SCRIPT_DIR=%SCRIPT_DIR:~0,-1%
set OUTPUT_DIR=%SCRIPT_DIR%\singlehead
set TOOL_SRC=%SCRIPT_DIR%\tools\single_head_maker\single_head_maker.c
set TOOL_EXE=%OUTPUT_DIR%\single_head_maker.exe
set INPUT_FILE=%SCRIPT_DIR%\xllm.h
set OUTPUT_FILE=%OUTPUT_DIR%\xllm.h

if not exist "%OUTPUT_DIR%" (
    mkdir "%OUTPUT_DIR%"
)

echo Building tool...
gcc -std=c11 -O2 "%TOOL_SRC%" -o "%TOOL_EXE%"
if errorlevel 1 (
    echo.
    echo [ERROR] Failed to build single_head_maker
    exit /b 1
)

echo.
echo Generating single header...
"%TOOL_EXE%" -i "%INPUT_FILE%" -o "%OUTPUT_FILE%"
if errorlevel 1 (
    echo.
    echo [ERROR] Failed to generate single header
    exit /b 1
)

echo.
echo Output: %OUTPUT_FILE%
echo Done.
