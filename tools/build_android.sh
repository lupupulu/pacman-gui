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
sdlgui_tag=v0.0.3

# SDLGUI 源码走 v0.0.3 标签的依赖副本，Android 打包函数也由它提供。
sh tools/prepare_sdlgui.sh "$sdlgui_dir" "$sdlgui_tag"
if [ ! -f "$sdlgui_dir/tools/android/common.sh" ]; then
    echo "android: $sdlgui_dir 太旧，缺少 tools/android/common.sh" >&2
    exit 1
fi
# shellcheck disable=SC1090
. "$sdlgui_dir/tools/android/common.sh"
# 部分发行版的 ANDROID_HOME 只有 tools，优先采用带 NDK 的完整 SDK。
if [ -z "${ANDROID_SDK:-}" ] && [ ! -d "${ANDROID_SDK_ROOT:-}/ndk" ] &&
    [ ! -d "${ANDROID_HOME:-}/ndk" ] && [ -d "$HOME/Android/Sdk/ndk" ]; then
    ANDROID_SDK="$HOME/Android/Sdk"
fi
android_init
android_ensure_deps "$root/build/android-deps"

make -s prepare-cds build/pacman_pixel_font.c build/lost_icon.c
mkdir -p build/android
python3 tools/gen_android_assets.py assets \
    -o build/android/pacman_assets.c --symbol pacman_android_assets

cc=$(android_cc)
objdir=build/android/obj-$abi
rm -rf "$objdir"
mkdir -p "$objdir/sdlgui"

# 仅修补 Android 构建目录中的 SDLGUI，保持固定标签的依赖副本干净。
cp "$sdlgui_dir/src/sdlgui.c" "$sdlgui_dir/src/layout.c" "$objdir/sdlgui/"
patch -s -d "$objdir/sdlgui" -p1 < tools/patches/sdlgui-android-touch.patch

# shellcheck disable=SC2046
cflags="-std=c99 -O2 -g -fPIC -Wno-typedef-redefinition -D__ANDROID__=1 -DSDLGUI_NO_GETTEXT=1 \
 -Isrc -I$sdlgui_dir/src $(android_headers)"

sources=""
for src in src/*.c; do
    case "$src" in
        src/pacman_alpm.c|src/pacman_homebrew.c) continue ;;
    esac
    sources="$sources $src"
done
sources="$sources $sdlgui_dir/src/*.c src/CDS/cds.c \
 build/pacman_pixel_font.c build/lost_icon.c build/android/pacman_assets.c"

for src in $sources; do
    case "$src" in
        "$sdlgui_dir/src/sdlgui.c"|"$sdlgui_dir/src/layout.c") src="$objdir/sdlgui/${src##*/}" ;;
    esac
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
# 将原生软件管理入口与 SDLActivity 一起打包，保持依赖缓存不变。
sed -i -e 's/org.libsdl.app.SDLActivity/io.github.lupupulu.pacman_gui.PackageActivity/' \
    -e '/<application$/i\    <uses-permission android:name="android.permission.REQUEST_DELETE_PACKAGES" />\n    <queries><intent><action android:name="android.intent.action.MAIN" /><category android:name="android.intent.category.LAUNCHER" /></intent></queries>' \
    build/android/AndroidManifest.xml
mkdir -p build/android/java build/android/deps/SDL3
javac --release 8 -encoding UTF-8 -classpath "$ANDROID_JAR:$ANDROID_DEPS/SDL3/classes.jar" \
    -d build/android/java packaging/android/PackageActivity.java
cp "$ANDROID_DEPS/SDL3/classes.jar" build/android/deps/SDL3/classes.jar
jar uf build/android/deps/SDL3/classes.jar -C build/android/java .
ln -sfn "$ANDROID_DEPS/SDL3/aar" build/android/deps/SDL3/aar
for lib in SDL3_image SDL3_ttf; do
    ln -sfn "$ANDROID_DEPS/$lib" "build/android/deps/$lib"
done
android_debug_keystore >/dev/null
ln -sfn "$ANDROID_DEPS/debug.keystore" build/android/deps/debug.keystore
ANDROID_DEPS="$root/build/android/deps"
android_package "$root/build/android/pacman-gui-$abi.apk" pacman-gui \
    io.github.lupupulu.pacman_gui build/android/AndroidManifest.xml \
    assets "build/android/libmain-$abi.so" "$abi"
