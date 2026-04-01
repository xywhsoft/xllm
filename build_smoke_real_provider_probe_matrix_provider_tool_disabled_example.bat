@echo off
setlocal

gcc -std=c11 -Wall -Wextra -I. -Ilib examples\smoke_real_provider_probe_matrix_provider_tool_disabled.c -o build\smoke_real_provider_probe_matrix_provider_tool_disabled.exe
if not "%errorlevel%"=="0" exit /b %errorlevel%

build\smoke_real_provider_probe_matrix_provider_tool_disabled.exe
exit /b %errorlevel%
