@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    examples\smoke_anthropic_native_http_error.c ^
    -o build\smoke_anthropic_native_http_error.exe ^
    -lws2_32 -liphlpapi -lshell32

if errorlevel 1 exit /b 1

build\smoke_anthropic_native_http_error.exe
if errorlevel 1 exit /b 1

echo smoke_anthropic_native_http_error ok
