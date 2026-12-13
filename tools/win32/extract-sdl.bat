@echo off
setlocal
pushd "%~dp0..\.."
set "ROOT=%CD%"
popd
set "DEST=%ROOT%\windows\sdl3vc"
set "SRC=%ROOT%\windows"
if not exist "%SRC%" mkdir "%SRC%"
if not exist "%DEST%" mkdir "%DEST%"

if not exist "%SRC%\SDL3-devel-3.4.22-VC.zip" curl -fL "https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-devel-3.4.22-VC.zip" -o "%SRC%\SDL3-devel-3.4.22-VC.zip"
if not exist "%SRC%\SDL3_image-devel-3.4.10-VC.zip" curl -fL "https://github.com/libsdl-org/SDL_image/releases/download/release-3.4.10/SDL3_image-devel-3.4.10-VC.zip" -o "%SRC%\SDL3_image-devel-3.4.10-VC.zip"
if not exist "%SRC%\SDL3_ttf-devel-3.2.2-VC.zip" curl -fL "https://github.com/libsdl-org/SDL_ttf/releases/download/release-3.2.2/SDL3_ttf-devel-3.2.2-VC.zip" -o "%SRC%\SDL3_ttf-devel-3.2.2-VC.zip"

if exist "%DEST%\SDL3" rmdir /s /q "%DEST%\SDL3"
mkdir "%DEST%\SDL3"
tar -xf "%SRC%\SDL3-devel-3.4.22-VC.zip" -C "%DEST%\SDL3" --strip-components=1

if exist "%DEST%\SDL3_image" rmdir /s /q "%DEST%\SDL3_image"
mkdir "%DEST%\SDL3_image"
tar -xf "%SRC%\SDL3_image-devel-3.4.10-VC.zip" -C "%DEST%\SDL3_image" --strip-components=1

if exist "%DEST%\SDL3_ttf" rmdir /s /q "%DEST%\SDL3_ttf"
mkdir "%DEST%\SDL3_ttf"
tar -xf "%SRC%\SDL3_ttf-devel-3.2.2-VC.zip" -C "%DEST%\SDL3_ttf" --strip-components=1
exit /b 0
