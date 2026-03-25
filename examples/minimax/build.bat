@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\minimax\minimax_stateless.c ^
    -o D:\Git\xllm\build\minimax_native_stateless.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

echo Built D:\Git\xllm\build\minimax_native_stateless.exe
