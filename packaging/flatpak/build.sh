#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
id=io.github.lupupulu.pacman-gui
version=$(cat VERSION)
arch=$(flatpak --default-arch)
released=$(git log -1 --format=%cs -- VERSION 2>/dev/null || true)
released=${released:-$(date +%F)}
make BUILD=DEBUG -j"$(nproc)"
work=$(mktemp -d "$PWD/build/flatpak.XXXXXXXX")
app=$work/app
files=$app/files
flatpak build-init "$app" "$id" org.gnome.Sdk org.gnome.Platform 51
install -Dm755 packaging/flatpak/launch "$files/bin/pacman-gui"
install -Dm755 build/pacman-gui "$files/libexec/pacman-gui"
cp -R build/assets build/locale "$files/libexec/"
# 仅给主程序设置 RUNPATH，避免覆盖宿主包管理器的动态库搜索路径。
patchelf --set-rpath '$ORIGIN/../lib' "$files/libexec/pacman-gui"
mkdir -p "$files/share/licenses" "$files/lib" "$files/share/applications" "$files/share/metainfo"
for lib in libSDL3.so.0 libSDL3_ttf.so.0 libSDL3_image.so.0 libjson-c.so.5; do
    install -m755 "/usr/lib/$lib" "$files/lib/$lib"
done
for pkg in sdl3 sdl3_ttf sdl3_image json-c; do
    cp -R "/usr/share/licenses/$pkg" "$files/share/licenses/"
done
install -Dm644 LICENSE "$files/share/licenses/$id/LICENSE"
install -Dm644 src/CDS/LICENSE "$files/share/licenses/$id/CDS-LICENSE"
install -Dm644 src/sdlgui/LICENSE "$files/share/licenses/$id/SDLGUI-LICENSE"
install -Dm644 assets/icon.svg "$files/share/icons/hicolor/scalable/apps/$id.svg"
sed "s/^Icon=pacman-gui$/Icon=$id/" packaging/pacman-gui.desktop >"$files/share/applications/$id.desktop"
sed -e "s/@DATE@/$released/g" -e "s/@ID@/$id/g" -e "s/@VERSION@/$version/g" packaging/flatpak/metainfo.xml.in >"$files/share/metainfo/$id.metainfo.xml"
flatpak build-finish --command=pacman-gui --talk-name=org.freedesktop.Flatpak "$app"
flatpak build-export "$work/repo" "$app" stable
output="$PWD/build/pacman-gui-$version-$arch.flatpak"
flatpak build-bundle "$work/repo" "$work/app.flatpak" "$id" stable
mv "$work/app.flatpak" "$output"
printf '%s\n' "$output"
