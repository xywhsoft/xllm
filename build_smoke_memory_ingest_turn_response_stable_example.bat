@echo off
setlocal
cd /d "%~dp0"

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -Ilib\sqlite -Ilib\onnxruntime -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    examples\smoke_memory_ingest_turn_response_stable.c ^
    lib\sqlite\sqlite3.c ^
    -o build\smoke_memory_ingest_turn_response_stable.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if not "%errorlevel%"=="0" exit /b %errorlevel%

build\smoke_memory_ingest_turn_response_stable.exe
if not "%errorlevel%"=="0" exit /b %errorlevel%

echo smoke_memory_ingest_turn_response_stable ok
