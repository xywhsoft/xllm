@echo off
setlocal

gcc -std=c11 -Wall -Wextra -I. -Ilib examples\smoke_real_provider_probe_matrix_unknown_case.c -o build\smoke_real_provider_probe_matrix_unknown_case.exe
if not "%errorlevel%"=="0" exit /b %errorlevel%

build\smoke_real_provider_probe_matrix_unknown_case.exe
exit /b %errorlevel%
