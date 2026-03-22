@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    examples\smoke_public_error_ex.c ^
    -o build\smoke_public_error_ex.exe ^
    -lws2_32 -liphlpapi -lshell32

if errorlevel 1 exit /b 1

build\smoke_public_error_ex.exe
if errorlevel 1 exit /b 1

echo smoke_public_error_ex ok
