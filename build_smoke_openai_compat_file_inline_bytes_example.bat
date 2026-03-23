@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    examples\smoke_openai_compat_file_inline_bytes.c ^
    -o build\smoke_openai_compat_file_inline_bytes.exe ^
    -lws2_32 -liphlpapi -lshell32

if errorlevel 1 exit /b 1

build\smoke_openai_compat_file_inline_bytes.exe
if errorlevel 1 exit /b 1

echo smoke_openai_compat_file_inline_bytes ok
