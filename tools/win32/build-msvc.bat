@echo off
setlocal
pushd "%~dp0..\.."
set "ROOT=%CD%"
popd
cd /d "%ROOT%"
call tools\win32\prepare-sdlgui.bat
if errorlevel 1 exit /b 1
set "GUI=%ROOT%\src\sdlgui\src"
if "%SDL3VC%"=="" set "SDL3VC=%ROOT%\windows\sdl3vc"
set "COMPAT=%ROOT%\tools\win32\compat"
set "COMPAT_SHARED=%ROOT%\tools\win32\compat-shared"
set "OUT=%ROOT%\windows\app-msvc"

if not exist "%SDL3VC%\SDL3\include\SDL3\SDL.h" (
    echo Missing SDL3 VC devel package: %SDL3VC%
    echo Run tools\win32\extract-sdl.bat first
    exit /b 1
)

set "VSDIR=C:\VS"
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=C:\Program Files\Microsoft Visual Studio\2022\BuildTools"
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" (
    echo MSVC not found. Install VS Build Tools C++ workload or set VSDIR.
    exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

cd /d "%ROOT%"
if not exist build\pacman_pixel_font.c (
    python tools\ttf_to_c.py src\sdlgui\assets\PacmanPixel-ASCII.ttf -o build\pacman_pixel_font.c --symbol pacman_pixel_ttf
    if errorlevel 1 exit /b 1
)
if not exist build\lost_icon.c (
    python tools\gen_lost_icon.py -o build\lost_icon.c
    if errorlevel 1 exit /b 1
)

if not exist "%OUT%" mkdir "%OUT%"
xcopy /e /i /y assets "%OUT%\assets" >nul
xcopy /e /i /y "%ROOT%\src\sdlgui\assets\default" "%OUT%\assets\default" >nul
copy /y "%ROOT%\src\sdlgui\assets\theme.toml" "%OUT%\assets\" >nul
copy /y "%ROOT%\src\sdlgui\assets\PacmanPixel-ASCII.ttf" "%OUT%\assets\" >nul
if not exist "%OUT%\SDL3.dll" copy /y "%SDL3VC%\SDL3\lib\x64\SDL3.dll" "%OUT%" >nul
if not exist "%OUT%\SDL3_image.dll" copy /y "%SDL3VC%\SDL3_image\lib\x64\SDL3_image.dll" "%OUT%" >nul
if not exist "%OUT%\SDL3_ttf.dll" copy /y "%SDL3VC%\SDL3_ttf\lib\x64\SDL3_ttf.dll" "%OUT%" >nul

echo building pacman-gui with MSVC...
cl /nologo /O2 /W3 /std:c11 /D_CRT_SECURE_NO_WARNINGS /DSDLGUI_NO_GETTEXT /utf-8 /FI"%COMPAT%\msvc_force.h" /I "%COMPAT%" /I "%COMPAT_SHARED%" /I src /I "%GUI%" /I "%SDL3VC%\SDL3\include" /I "%SDL3VC%\SDL3_image\include" /I "%SDL3VC%\SDL3_ttf\include" src\main.c src\init.c src\pacman.c src\pacman_windows.c src\CDS\cds.c @build\sdlgui-sources.rsp build\pacman_pixel_font.c build\lost_icon.c "%COMPAT_SHARED%\win_compat.c" /link /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup /LIBPATH:"%SDL3VC%\SDL3\lib\x64" /LIBPATH:"%SDL3VC%\SDL3_image\lib\x64" /LIBPATH:"%SDL3VC%\SDL3_ttf\lib\x64" SDL3.lib SDL3_image.lib SDL3_ttf.lib user32.lib dwmapi.lib comctl32.lib gdi32.lib shell32.lib ole32.lib oleaut32.lib uuid.lib advapi32.lib winmm.lib imm32.lib setupapi.lib version.lib ws2_32.lib /OUT:"%OUT%\pacman-gui-msvc.exe"
if errorlevel 1 exit /b 1
echo output: %OUT%\pacman-gui-msvc.exe
exit /b 0
