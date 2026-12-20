@echo off
setlocal
pushd "%~dp0..\.."
set "ROOT=%CD%"
popd
cd /d "%ROOT%"
call tools\win32\prepare-sdlgui.bat
if errorlevel 1 exit /b 1
set "GUI=%ROOT%\src\sdlgui\src"
set "SDK=%ROOT%\windows\x86_64-w64-mingw32"
set "COMPAT=%ROOT%\tools\win32\compat-shared"
set "APP=%ROOT%\windows\app"

where gcc >nul 2>nul
if errorlevel 1 (
    if exist C:\msys64\mingw64\bin\gcc.exe set "PATH=C:\msys64\mingw64\bin;%PATH%"
)
where gcc >nul 2>nul
if errorlevel 1 (
    echo gcc not found: add MSYS2 mingw64\bin to PATH
    exit /b 1
)
if not exist "%SDK%\include\SDL3\SDL.h" (
    echo Missing SDL3 MinGW devel package: %SDK%
    echo Run tools/build-windows.sh first, or extract SDL3-devel-*-mingw.tar.gz into windows\
    exit /b 1
)

cd /d "%ROOT%"
if not exist "%APP%" mkdir "%APP%"
xcopy /e /i /y assets "%APP%\assets" >nul
xcopy /e /i /y "%ROOT%\src\sdlgui\assets\default" "%APP%\assets\default" >nul
copy /y "%ROOT%\src\sdlgui\assets\theme.toml" "%APP%\assets\" >nul
copy /y "%ROOT%\src\sdlgui\assets\PacmanPixel-ASCII.ttf" "%APP%\assets\" >nul
copy /y "%SDK%\bin\SDL3*.dll" "%APP%" >nul

for %%F in (gcc.exe) do copy /y "%%~dp$PATH:Flibwinpthread-1.dll" "%APP%" >nul
if not exist "%APP%\libwinpthread-1.dll" (
    echo Missing libwinpthread-1.dll
    exit /b 1
)

if not exist build\pacman_pixel_font.c (
    python tools\ttf_to_c.py src\sdlgui\assets\PacmanPixel-ASCII.ttf -o build\pacman_pixel_font.c --symbol pacman_pixel_ttf
    if errorlevel 1 exit /b 1
)
if not exist build\lost_icon.c (
    python tools\gen_lost_icon.py -o build\lost_icon.c
    if errorlevel 1 exit /b 1
)

echo building pacman-gui with MinGW...
gcc -std=c99 -O2 -mwindows -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -Wall -Wextra -DSDLGUI_NO_GETTEXT -I "%COMPAT%" -include win_compat.h -Isrc -I"%GUI%" -I"%SDK%\include" src\main.c src\init.c src\pacman.c src\pacman_windows.c src\CDS\cds.c @build\sdlgui-sources.rsp build\pacman_pixel_font.c build\lost_icon.c "%COMPAT%\win_compat.c" -L"%SDK%\lib" -lSDL3_ttf -lSDL3_image -lSDL3 -ldwmapi -lcomctl32 -lgdi32 -static-libgcc -pthread -o "%APP%\pacman-gui-mingw.exe"
if errorlevel 1 exit /b 1
echo output: %APP%\pacman-gui-mingw.exe
exit /b 0
