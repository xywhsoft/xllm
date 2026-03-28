@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\smoke_real_provider_probe_vertex_gemini_image_file_id_alias_envs.c ^
    -o D:\Git\xllm\build\smoke_real_provider_probe_vertex_gemini_image_file_id_alias_envs.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

D:\Git\xllm\build\smoke_real_provider_probe_vertex_gemini_image_file_id_alias_envs.exe
exit /b %errorlevel%
