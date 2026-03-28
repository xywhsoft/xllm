@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\smoke_real_provider_probe_azure_openai_image_file_id.c ^
    -o D:\Git\xllm\build\smoke_real_provider_probe_azure_openai_image_file_id.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

D:\Git\xllm\build\smoke_real_provider_probe_azure_openai_image_file_id.exe
exit /b %errorlevel%
