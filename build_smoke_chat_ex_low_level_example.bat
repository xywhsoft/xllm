@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    examples\smoke_chat_ex_low_level.c ^
    -o build\smoke_chat_ex_low_level.exe ^
    -lws2_32 -liphlpapi -lshell32

if not "%errorlevel%"=="0" exit /b %errorlevel%

build\smoke_chat_ex_low_level.exe
if not "%errorlevel%"=="0" exit /b %errorlevel%

echo smoke_chat_ex_low_level ok
