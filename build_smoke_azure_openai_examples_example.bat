@echo off
setlocal
pushd examples\openai\azure_openai
if not "%errorlevel%"=="0" exit /b %errorlevel%
call build.bat
set ERR=%errorlevel%
popd
exit /b %ERR%
