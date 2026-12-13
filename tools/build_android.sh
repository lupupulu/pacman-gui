#!/bin/sh
# 构建 pacman-gui 的 Android APK（默认 x86_64，模拟器用）。
# 用法：sh tools/build_android.sh [abi]
# 需要：Android SDK（ndk、build-tools、platforms）和网络（首次下载 SDL3 预编译包）。
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

abi=${1:-x86_64}
api=${ANDROID_MIN_API:-21}
sdlgui_dir=${SDLGUI_DEP_DIR:-src/sdlgui}

# SDLGUI 源码走 dev 分支的依赖副本，Android 打包函数也由它提供。
sh tools/prepare_sdlgui.sh "$sdlgui_dir"
if [ ! -f "$sdlgui_dir/tools/android/common.sh" ]; then
    echo "android: $sdlgui_dir 太旧，缺少 tools/android/common.sh" >&2
    exit 1
fi
# shellcheck disable=SC1090
. "$sdlgui_dir/tools/android/common.sh"
android_init
android_ensure_deps "$root/build/android-deps"

make -s prepare-cds build/pacman_pixel_font.c build/lost_icon.c
mkdir -p build/android
python3 tools/gen_android_assets.py assets \
    -o build/android/pacman_assets.c --symbol pacman_android_assets

cc=$(android_cc)
objdir=build/android/obj-$abi
rm -rf "$objdir"
mkdir -p "$objdir"

# shellcheck disable=SC2046
cflags="-std=c99 -O2 -g -fPIC -Wno-typedef-redefinition -D__ANDROID__=1 -DSDLGUI_NO_GETTEXT=1 \
 -Isrc -I$sdlgui_dir/src/sdlgui $(android_headers)"

sources=""
for src in src/*.c; do
    case "$src" in
        src/pacman_alpm.c|src/pacman_homebrew.c) continue ;;
    esac
    sources="$sources $src"
done
sources="$sources $sdlgui_dir/src/sdlgui/*.c src/CDS/cds.c \
 build/pacman_pixel_font.c build/lost_icon.c build/android/pacman_assets.c"

for src in $sources; do
    name=$(basename "$src" .c)
    if [ -f "$objdir/$name.o" ]; then
        name="$name-$(basename "$(dirname "$src")")"
    fi
    "$cc" --target="$abi-linux-android$api" $cflags -c "$src" -o "$objdir/$name.o"
done

# shellcheck disable=SC2046
"$cc" --target="$abi-linux-android$api" -shared -o "build/android/libmain-$abi.so" \
    "$objdir"/*.o $(android_link_flags "$abi")

android_write_manifest build/android/AndroidManifest.xml \
    io.github.lupupulu.pacman_gui "pacman-gui"
android_package "$root/build/android/pacman-gui-$abi.apk" pacman-gui \
    io.github.lupupulu.pacman_gui build/android/AndroidManifest.xml \
    assets "build/android/libmain-$abi.so" "$abi"
