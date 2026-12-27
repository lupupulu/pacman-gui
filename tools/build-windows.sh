#!/usr/bin/env bash
# 在 Linux 上交叉编译 x86_64 Windows 版，不改动系统的 SDL 安装。
set -euo pipefail
cd "$(dirname "$0")/.."
target=x86_64-w64-mingw32
cc=$target-gcc
sdk=windows/$target
app=windows/app
if [[ ${1:-} == --msi ]]; then
    app=$(mktemp -d windows/msi.XXXXXXXX)
    trap 'rm -rf "$app"' EXIT
fi
gui=src/sdlgui/src
mkdir -p "$app"

fetch_sdl(){
    local repo=$1 name=$2 version=$3 hash=$4
    local file="$name-devel-$version-mingw.tar.gz"
    if [[ ! -f windows/$file ]]; then
        curl -fsSL --retry 2 "https://github.com/libsdl-org/$repo/releases/download/release-$version/$file" -o "windows/$file.part"
        mv "windows/$file.part" "windows/$file"
    fi
    echo "$hash  windows/$file" | sha256sum -c -
    if [[ ! -f "$sdk/.$name-$version" ]]; then
        tar -xzf "windows/$file" -C windows --strip-components=1 --wildcards "*/$target/*"
        touch "$sdk/.$name-$version"
    fi
}
fetch_sdl SDL SDL3 3.4.22 ae41d22d9ce52214e9d691415caaa1205d9e3eedd0a903a87b0202dba73975c0
fetch_sdl SDL_image SDL3_image 3.4.10 d9ed0783f26544dc579875924783950be08bf93c808ce24b6a2c4ba974e1b0fd
fetch_sdl SDL_ttf SDL3_ttf 3.2.2 bb57f26787d6a2e108158562feb061fcdf6f68a110f9c8cf9af42ff343d4e41c

make prepare-cds prepare-sdlgui build/pacman_pixel_font.c build/lost_icon.c
rm -rf "$app/assets"
mkdir -p "$app/assets"
cp -R assets/. "$app/assets/"
cp -R src/sdlgui/assets/default "$app/assets/"
cp src/sdlgui/assets/theme.toml src/sdlgui/assets/PacmanPixel-ASCII.ttf "$app/assets/"
cp "$sdk"/bin/SDL3*.dll "$app/"
cp LICENSE "$app/"
cp -R "$sdk/share/licenses" "$app/"
cp "$(dirname "$($cc -print-file-name=libwinpthread.a)")/../bin/libwinpthread-1.dll" "$app/"
cp /usr/share/fonts/noto/NotoSans-Regular.ttf "$app/assets/"
cp /usr/share/licenses/noto-fonts/LICENSE "$app/assets/NotoSans-LICENSE"
# SDL 使用 C99 的 %zu 等格式，MinGW 默认按旧版 MSVCRT 检查。
"$cc" -std=c99 -O2 -mwindows -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -Wall -Wextra -Isrc -I"$gui" -I"$sdk/include" \
    -D__printf__=__gnu_printf__ -DSDLGUI_NO_GETTEXT -Itools/win32/compat-shared -include win_compat.h tools/win32/compat-shared/win_compat.c \
    src/{main,init,pacman,pacman_windows}.c src/CDS/cds.c "$gui"/*.c build/{pacman_pixel_font,lost_icon}.c \
    -L"$sdk/lib" -lSDL3_ttf -lSDL3_image -lSDL3 -ldwmapi -lcomctl32 -lgdi32 -static-libgcc -pthread -o "$app/pacman-gui.exe"
if [[ ${1:-} == --msi ]]; then
    python3 tools/win32/build_msi.py "$app" "$(cat VERSION)"
fi
