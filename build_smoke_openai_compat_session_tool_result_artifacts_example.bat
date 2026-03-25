@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    examples\smoke_openai_compat_session_tool_result_artifacts.c ^
    -o build\smoke_openai_compat_session_tool_result_artifacts.exe ^
    -lws2_32 -liphlpapi -lshell32

if errorlevel 1 exit /b 1

build\smoke_openai_compat_session_tool_result_artifacts.exe
if errorlevel 1 exit /b 1

echo smoke_openai_compat_session_tool_result_artifacts ok
