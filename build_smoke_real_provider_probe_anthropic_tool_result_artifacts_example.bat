@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    examples\smoke_real_provider_probe_anthropic_tool_result_artifacts.c ^
    -o build\smoke_real_provider_probe_anthropic_tool_result_artifacts.exe ^
    -lws2_32 -liphlpapi -lshell32

if errorlevel 1 exit /b 1

build\smoke_real_provider_probe_anthropic_tool_result_artifacts.exe
if errorlevel 1 exit /b 1

echo smoke_real_provider_probe_anthropic_tool_result_artifacts ok
