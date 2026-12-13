@echo off
setlocal
set "SH=sh.exe"
if exist "C:\msys64\usr\bin\sh.exe" set "SH=C:\msys64\usr\bin\sh.exe"
if exist "%ProgramFiles%\Git\bin\sh.exe" set "SH=%ProgramFiles%\Git\bin\sh.exe"
"%SH%" tools/prepare_sdlgui.sh src/sdlgui
if errorlevel 1 exit /b 1
if not exist build mkdir build
(for %%F in (src\sdlgui\src\sdlgui\*.c) do echo "src/sdlgui/src/sdlgui/%%~nxF") >build\sdlgui-sources.rsp
exit /b %errorlevel%
