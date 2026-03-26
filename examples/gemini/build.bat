@echo off
setlocal
cd /d %~dp0

if not exist D:\Git\xllm\build mkdir D:\Git\xllm\build

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\gemini_stateless.c ^
    -o D:\Git\xllm\build\gemini_native_stateless.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\gemini_stream.c ^
    -o D:\Git\xllm\build\gemini_native_stream.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\gemini_session.c ^
    -o D:\Git\xllm\build\gemini_native_session.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\vertex_gemini_stateless.c ^
    -o D:\Git\xllm\build\vertex_gemini_native_stateless.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\vertex_gemini_stream.c ^
    -o D:\Git\xllm\build\vertex_gemini_native_stream.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\vertex_gemini_session.c ^
    -o D:\Git\xllm\build\vertex_gemini_native_session.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\gemini_tool_loop.c ^
    -o D:\Git\xllm\build\gemini_native_tool_loop.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\vertex_gemini_tool_loop.c ^
    -o D:\Git\xllm\build\vertex_gemini_native_tool_loop.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\gemini_multimodal.c ^
    -o D:\Git\xllm\build\gemini_native_multimodal.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\vertex_gemini_multimodal.c ^
    -o D:\Git\xllm\build\vertex_gemini_native_multimodal.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\gemini_json_schema.c ^
    -o D:\Git\xllm\build\gemini_native_json_schema.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\vertex_gemini_json_schema.c ^
    -o D:\Git\xllm\build\vertex_gemini_native_json_schema.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\gemini_reasoning.c ^
    -o D:\Git\xllm\build\gemini_native_reasoning.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

gcc -std=c11 -Wall -Wextra -I..\..\singlehead -I..\..\lib -DXRT_IMPLEMENTATION -DXLLM_IMPLEMENTATION ^
    D:\Git\xllm\examples\gemini\vertex_gemini_reasoning.c ^
    -o D:\Git\xllm\build\vertex_gemini_native_reasoning.exe ^
    -lws2_32 -liphlpapi -lshell32 -lcrypt32

if errorlevel 1 exit /b %errorlevel%

echo Built D:\Git\xllm\build\gemini_native_stateless.exe
echo Built D:\Git\xllm\build\gemini_native_stream.exe
echo Built D:\Git\xllm\build\gemini_native_session.exe
echo Built D:\Git\xllm\build\vertex_gemini_native_stateless.exe
echo Built D:\Git\xllm\build\vertex_gemini_native_stream.exe
echo Built D:\Git\xllm\build\vertex_gemini_native_session.exe
echo Built D:\Git\xllm\build\gemini_native_tool_loop.exe
echo Built D:\Git\xllm\build\vertex_gemini_native_tool_loop.exe
echo Built D:\Git\xllm\build\gemini_native_multimodal.exe
echo Built D:\Git\xllm\build\vertex_gemini_native_multimodal.exe
echo Built D:\Git\xllm\build\gemini_native_json_schema.exe
echo Built D:\Git\xllm\build\vertex_gemini_native_json_schema.exe
echo Built D:\Git\xllm\build\gemini_native_reasoning.exe
echo Built D:\Git\xllm\build\vertex_gemini_native_reasoning.exe
