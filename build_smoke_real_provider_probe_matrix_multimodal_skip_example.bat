@echo off
setlocal

gcc -std=c11 -Wall -Wextra -I. -Ilib examples\smoke_real_provider_probe_matrix_multimodal_skip.c -o build\smoke_real_provider_probe_matrix_multimodal_skip.exe
if errorlevel 1 exit /b %errorlevel%

build\smoke_real_provider_probe_matrix_multimodal_skip.exe
exit /b %errorlevel%
