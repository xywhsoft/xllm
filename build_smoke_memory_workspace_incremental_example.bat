@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -Ilib\sqlite -Ilib\onnxruntime -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    examples\smoke_memory_workspace_incremental.c ^
    lib\sqlite\sqlite3.c ^
    -o build\smoke_memory_workspace_incremental.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

build\smoke_memory_workspace_incremental.exe
if errorlevel 1 exit /b %errorlevel%

echo smoke_memory_workspace_incremental ok
