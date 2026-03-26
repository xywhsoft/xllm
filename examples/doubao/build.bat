@echo off
setlocal
cd /d %~dp0

if not exist D:\Git\xllm\build mkdir D:\Git\xllm\build

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\doubao\doubao_stateless.c ^
    -o D:\Git\xllm\build\doubao_native_stateless.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32
if errorlevel 1 exit /b 1

echo Built D:\Git\xllm\build\doubao_native_stateless.exe

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\doubao\doubao_stream.c ^
    -o D:\Git\xllm\build\doubao_native_stream.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32
if errorlevel 1 exit /b 1

echo Built D:\Git\xllm\build\doubao_native_stream.exe

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\doubao\doubao_session.c ^
    -o D:\Git\xllm\build\doubao_native_session.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32
if errorlevel 1 exit /b 1

echo Built D:\Git\xllm\build\doubao_native_session.exe

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\doubao\doubao_json_schema.c ^
    -o D:\Git\xllm\build\doubao_native_json_schema.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32
if errorlevel 1 exit /b 1

echo Built D:\Git\xllm\build\doubao_native_json_schema.exe

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\doubao\doubao_reasoning.c ^
    -o D:\Git\xllm\build\doubao_native_reasoning.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32
if errorlevel 1 exit /b 1

echo Built D:\Git\xllm\build\doubao_native_reasoning.exe

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib ^
    -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\doubao\doubao_multimodal.c ^
    -o D:\Git\xllm\build\doubao_native_multimodal.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

echo Built D:\Git\xllm\build\doubao_native_multimodal.exe

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\doubao\doubao_tool_loop.c ^
    -o D:\Git\xllm\build\doubao_native_tool_loop.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32
if errorlevel 1 exit /b 1

echo Built D:\Git\xllm\build\doubao_native_tool_loop.exe
exit /b 0
