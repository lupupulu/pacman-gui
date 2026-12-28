#!/bin/sh
# 构建 pacman-gui 的 Android APK（默认 x86_64，模拟器用）。
# 用法：sh tools/build_android.sh [abi]
# 需要：Android SDK（ndk、build-tools、platforms）、rsvg-convert（生成启动图标）、
# msgfmt（生成翻译表）；首次构建还需要网络下载 SDL3 预编译包。
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

abi=${1:-x86_64}
api=${ANDROID_MIN_API:-21}
sdlgui_dir=${SDLGUI_DEP_DIR:-src/sdlgui}
sdlgui_ref=1fd2122486a865a2e1eda768bbb4ab4c5f7902e6
ANDROID_VERSION_CODE=5
ANDROID_VERSION_NAME=$(cat VERSION)
if [ "${BUILD:-DEBUG}" = RELEASE ]; then
    signing_dir=${ANDROID_SIGNING_DIR:-$HOME/.local/share/pacman-gui/signing}
    test -r "$signing_dir/android.p12" && test -r "$signing_dir/android.pass" || {
        echo "缺少 Android 发布签名文件：$signing_dir" >&2
        exit 1
    }
fi

# SDLGUI 使用固定标签的依赖副本，Android 打包函数也由它提供。
sh tools/prepare_sdlgui.sh "$sdlgui_dir" "$sdlgui_ref"
if [ ! -f "$sdlgui_dir/tools/android/common.sh" ]; then
    echo "android: $sdlgui_dir 太旧，缺少 tools/android/common.sh" >&2
    exit 1
fi
mkdir -p build/android/sdlgui-android
cp "$sdlgui_dir/tools/android/common.sh" build/android/sdlgui-android/common.sh
patch -s -d build/android/sdlgui-android -p1 < tools/patches/sdlgui-android-package.patch
# shellcheck disable=SC1090
. build/android/sdlgui-android/common.sh
# 部分发行版的 ANDROID_HOME 只有 tools，优先采用带 NDK 的完整 SDK。
if [ -z "${ANDROID_SDK:-}" ] && [ ! -d "${ANDROID_SDK_ROOT:-}/ndk" ] &&
    [ ! -d "${ANDROID_HOME:-}/ndk" ] && [ -d "$HOME/Android/Sdk/ndk" ]; then
    ANDROID_SDK="$HOME/Android/Sdk"
fi
android_init
android_ensure_deps "$root/build/android-deps"

if ! command -v rsvg-convert >/dev/null 2>&1; then
    echo "android: 需要 rsvg-convert（librsvg）生成启动图标" >&2
    exit 1
fi
msgfmt_bin=${MSGFMT:-msgfmt}
if ! command -v "$msgfmt_bin" >/dev/null 2>&1; then
    echo "android: 需要 msgfmt（gettext）生成翻译表" >&2
    exit 1
fi

make -s prepare-cds build/pacman_pixel_font.c build/lost_icon.c
mkdir -p build/android
# 应用图标与 SDLGUI 默认主题/字体一起打入 APK，运行时统一解压到内部存储。
assets_dir=build/android/assets
rm -rf "$assets_dir"
mkdir -p "$assets_dir"
cp -R assets/. "$assets_dir/"
cp -R "$sdlgui_dir/assets/default" "$assets_dir/"
cp "$sdlgui_dir/assets/theme.toml" "$sdlgui_dir/assets/PacmanPixel-ASCII.ttf" "$assets_dir/"
python3 tools/gen_android_assets.py "$assets_dir" \
    -o build/android/pacman_assets.c --symbol pacman_android_assets

# 从 SVG 渲染 Android 启动图标，避免在仓库里保留多套 PNG。
res_dir=build/android/res
rm -rf "$res_dir"
mkdir -p "$res_dir"
cp -R packaging/android/res/. "$res_dir/"
for spec in mdpi:48 hdpi:72 xhdpi:96 xxhdpi:144 xxxhdpi:192; do
    density=${spec%%:*}
    size=${spec##*:}
    mkdir -p "$res_dir/mipmap-$density"
    rsvg-convert --width "$size" --height "$size" \
        --output "$res_dir/mipmap-$density/ic_launcher.png" assets/icon.svg
done

# 把 po/*.po 编译成 .mo，再生成内嵌到 libmain.so 的翻译查表。
locale_dir=build/android/locale
rm -rf "$locale_dir"
mkdir -p "$locale_dir"
for po in po/*.po; do
    [ -f "$po" ] || continue
    locale=${po##*/}
    locale=${locale%.po}
    mkdir -p "$locale_dir/$locale/LC_MESSAGES"
    "$msgfmt_bin" --endianness=little --no-hash \
        -o "$locale_dir/$locale/LC_MESSAGES/pacman-gui.mo" "$po"
done
python3 tools/gen_android_locales.py "$locale_dir" \
    -o build/android/pacman_locales.c

cc=$(android_cc)
objdir=build/android/obj-$abi
rm -rf "$objdir"
mkdir -p "$objdir"

# shellcheck disable=SC2046
cflags="-std=c99 -O2 -fPIC -Wno-typedef-redefinition -D__ANDROID__=1 \
 -Isrc -Ipackaging/android -I$sdlgui_dir/src $(android_headers)"

sources=""
for src in src/*.c; do
    case "$src" in
        src/pacman_alpm.c|src/pacman_aur.c|src/pacman_homebrew.c) continue ;;
    esac
    sources="$sources $src"
done
sources="$sources $sdlgui_dir/src/*.c src/CDS/cds.c \
 build/pacman_pixel_font.c build/lost_icon.c build/android/pacman_assets.c \
 packaging/android/pacman_i18n.c build/android/pacman_locales.c"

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
    io.github.lupupulu.pacman_gui "pacman-gui" "" "@mipmap/ic_launcher"
# 将原生软件管理入口与 SDLActivity 一起打包，保持依赖缓存不变。
sed -i -e 's/org.libsdl.app.SDLActivity/io.github.lupupulu.pacman_gui.PackageActivity/' \
    -e '/<application$/i\    <uses-permission android:name="android.permission.REQUEST_DELETE_PACKAGES" />\n    <queries><intent><action android:name="android.intent.action.MAIN" /><category android:name="android.intent.category.LAUNCHER" /></intent></queries>' \
    build/android/AndroidManifest.xml
mkdir -p build/android/java build/android/deps/SDL3
javac --release 11 -encoding UTF-8 -classpath "$ANDROID_JAR:$ANDROID_DEPS/SDL3/classes.jar" \
    -d build/android/java packaging/android/PackageActivity.java
cp "$ANDROID_DEPS/SDL3/classes.jar" build/android/deps/SDL3/classes.jar
jar uf build/android/deps/SDL3/classes.jar -C build/android/java .
ln -sfn "$ANDROID_DEPS/SDL3/aar" build/android/deps/SDL3/aar
for lib in SDL3_image SDL3_ttf; do
    ln -sfn "$ANDROID_DEPS/$lib" "build/android/deps/$lib"
done
if [ "${BUILD:-DEBUG}" = RELEASE ]; then
    sed -i 's/android:debuggable="true"/android:debuggable="false"/' build/android/AndroidManifest.xml
else
    android_debug_keystore >/dev/null
    ln -sfn "$ANDROID_DEPS/debug.keystore" build/android/deps/debug.keystore
fi
ANDROID_DEPS="$root/build/android/deps"
android_package "$root/build/android/pacman-gui-$abi.apk" pacman-gui \
    io.github.lupupulu.pacman_gui build/android/AndroidManifest.xml \
    "$assets_dir" "build/android/libmain-$abi.so" "$abi" "$res_dir"
