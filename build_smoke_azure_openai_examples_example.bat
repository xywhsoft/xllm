@echo off
setlocal
pushd examples\openai\azure_openai
if errorlevel 1 exit /b %errorlevel%
call build.bat
set ERR=%errorlevel%
popd
exit /b %ERR%
