@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -Ilib\sqlite -Ilib\onnxruntime ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION -DXLLM_MEMORY_IMPLEMENTATION ^
    D:\Git\xllm\examples\smoke_memory_ingest_workspace_ignore_patterns.c ^
    D:\Git\xllm\lib\sqlite\sqlite3.c ^
    -o D:\Git\xllm\build\smoke_memory_ingest_workspace_ignore_patterns.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

D:\Git\xllm\build\smoke_memory_ingest_workspace_ignore_patterns.exe
if errorlevel 1 exit /b %errorlevel%

echo Built and ran D:\Git\xllm\build\smoke_memory_ingest_workspace_ignore_patterns.exe
