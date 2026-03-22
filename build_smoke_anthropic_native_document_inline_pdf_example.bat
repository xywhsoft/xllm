@echo off
setlocal

if not exist build mkdir build

gcc -std=c11 -Wall -Wextra -I. -Ilib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    examples\smoke_anthropic_native_document_inline_pdf.c ^
    -o build\smoke_anthropic_native_document_inline_pdf.exe ^
    -lws2_32 -liphlpapi -lshell32

if errorlevel 1 exit /b 1

build\smoke_anthropic_native_document_inline_pdf.exe
if errorlevel 1 exit /b 1

echo smoke_anthropic_native_document_inline_pdf ok
