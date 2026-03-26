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

gcc -std=c11 -Wall -Wextra -I. -Ilib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\minimax\minimax_session.c ^
    -o D:\Git\xllm\build\minimax_native_session.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

echo Built D:\Git\xllm\build\minimax_native_session.exe

gcc -std=c11 -Wall -Wextra -I. -Ilib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\minimax\minimax_json_schema.c ^
    -o D:\Git\xllm\build\minimax_native_json_schema.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

echo Built D:\Git\xllm\build\minimax_native_json_schema.exe

gcc -std=c11 -Wall -Wextra -I. -Ilib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\minimax\minimax_reasoning.c ^
    -o D:\Git\xllm\build\minimax_native_reasoning.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

echo Built D:\Git\xllm\build\minimax_native_reasoning.exe

gcc -std=c11 -Wall -Wextra -I. -Ilib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\minimax\minimax_tool_loop.c ^
    -o D:\Git\xllm\build\minimax_native_tool_loop.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

echo Built D:\Git\xllm\build\minimax_native_tool_loop.exe

gcc -std=c11 -Wall -Wextra -I. -Ilib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\minimax\minimax_multimodal.c ^
    -o D:\Git\xllm\build\minimax_native_multimodal.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

echo Built D:\Git\xllm\build\minimax_native_multimodal.exe

gcc -std=c11 -Wall -Wextra -I. -Ilib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\minimax\minimax_stream.c ^
    -o D:\Git\xllm\build\minimax_native_stream.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

echo Built D:\Git\xllm\build\minimax_native_stream.exe
