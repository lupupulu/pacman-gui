# tools

## `build_android.sh`

构建 Android APK（默认 `x86_64`，模拟器用）。不使用 Gradle：用 NDK 交叉编译
`libmain.so`，再调用 Android SDK 里的 aapt2、d8、zipalign、apksigner 打包。
打包函数由 `src/sdlgui/tools/android/common.sh` 提供（SDL3 预编译包也在那里下载）。

```sh
make android                  # 等价于 sh tools/build_android.sh
sh tools/build_android.sh arm64-v8a
```

需要 `ANDROID_SDK_ROOT`/`ANDROID_HOME`（含 ndk、build-tools、platforms），可用
`ANDROID_NDK_HOME` 单独指定 NDK；启动图标由 `rsvg-convert`（librsvg）从
`assets/icon.svg` 渲染，翻译表需要 `msgfmt`（gettext）。首次构建会下载 SDL3、
SDL3_ttf、SDL3_image 的 Android 预编译包到 `build/android-deps/`。

需要 `patch` 命令。Android 构建把 SDLGUI 的打包函数复制到 `build/android/` 后应用
`patches/sdlgui-android-package.patch`，使 APK 能声明并打包启动图标，并让清单显示系统状态栏。
该补丁不修改依赖仓库，也不参与桌面构建。

脚本会先同步 `src/sdlgui/` 的 `v0.0.4` 依赖，再编译 `src/*.c`（不含 alpm/Homebrew 后端）、
SDLGUI 源码、CDS、嵌入字体和图标，最后生成 `build/android/pacman-gui-<abi>.apk`。
`build_android.sh` 会把 `assets/` 与 SDLGUI 的默认主题/字体合并到 `build/android/assets/`，
再由 `gen_android_assets.py` 生成清单；`src/main.c` 启动时调用
`sdlgui_prepare_assets()` 解压到内部存储后设置 `SDLGUI_THEME_PATH`。

## `gen_android_locales.py`

把 `po/*.po` 经 `msgfmt` 编译出的 `.mo` 转成内嵌 C 查表，供 Android 运行时按系统语言选择翻译。
`packaging/android/pacman_i18n.c` 提供最小的 gettext 兼容接口；APK 的清单与打包由 SDLGUI 的
Android 公共脚本经 `patches/sdlgui-android-package.patch` 后生成。

## `gen_android_assets.py`

扫描 assets 目录，把文件相对路径生成成 C 字符串数组，供 Android 启动时按清单解压
APK 资源（APK 里的 assets 不能用 fopen 读取，CDS 等库只认文件系统路径）。

```sh
python3 tools/gen_android_assets.py build/android/assets -o build/android/pacman_assets.c \
  --symbol pacman_android_assets
```

`build_android.sh` 会自动调用；assets 增删文件后重新构建即可。

## `ttf_to_c.py`

把 TTF/OTF 直接转成一个可编译的 C 文件：字体字节变成一个 `const unsigned char`
数组，链接进可执行文件后运行时不再需要外部字体文件。

```sh
python3 tools/ttf_to_c.py src/sdlgui/assets/PacmanPixel-ASCII.ttf \
  -o build/pacman_pixel_font.c \
  --symbol pacman_pixel_ttf
```

会生成：

```c
const unsigned char pacman_pixel_ttf[];
const size_t pacman_pixel_ttf_len;
```

本项目不自动生成 `.h`；把这两行声明加到手写源码里（例如 `sdlgui.c`）：

```c
extern const unsigned char pacman_pixel_ttf[];
extern const size_t pacman_pixel_ttf_len;
```

在 C 里通过 SDL3_ttf 打开：

```c
#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

SDL_IOStream *io = SDL_IOFromConstMem(pacman_pixel_ttf,
                                      pacman_pixel_ttf_len);
TTF_Font *font = TTF_OpenFontIO(io, true, 20.0f);
/* closeio=true：TTF_CloseFont() 时会一并关闭 io */
```

常用参数：

| 参数 | 说明 |
| --- | --- |
| `input` | 输入 `.ttf` / `.otf` |
| `-o, --output` | 输出的 `.c`，默认和输入同目录、同名 |
| `--header` | 可选：额外生成带 `extern` 声明的 `.h`；本项目不使用 |
| `--symbol` | 数组符号名，默认由文件名推导 |
| `--line-width` | 每行字节数，默认 12 |
| `--quiet` | 只输出错误 |

生成结果按内容比较：内容没变时不改 mtime，避免无意义的重编译。
生成物放在 `build/` 下，不进入源码树；`make clean` 会一起清掉。

`Makefile` 里有两条相关规则：

- `build/pacman_pixel_font.c` 由 TTF 和 `tools/ttf_to_c.py` 生成；
- `build/obj/pacman_pixel_font.o` 编译后再加入 `OBJS`，参与最终链接。
- 不生成 `.h`；符号声明直接写在使用它的手写源码里。

普通 `make` 会在 TTF 或脚本变化时自动重新生成；也可以显式运行：

```sh
make font
```

构建机需要 Python 3.9+（只在生成嵌入源时用，生成后就是普通 C 文件；
脚本也兼容 macOS 自带的 3.9）。

### 当前项目里的结果

- 字体：`src/sdlgui/assets/PacmanPixel-ASCII.ttf`（5,292 字节，来自 SDLGUI 依赖）
- 构建时生成：`build/pacman_pixel_font.c`（约 33 KB 文本）
- 可执行文件中的符号：`pacman_pixel_ttf`（5,292 字节）、`pacman_pixel_ttf_len`
- 已验证：`TTF_OpenFontIO(SDL_IOFromConstMem(...))` 可直接渲染
- `sdlgui_init()` 会把该字体以 20 pt 装入默认主题的 `theme.fonts[0]`

## `gen_ascii_font.py`

生成 `PacmanPixel-ASCII.ttf` 本身（5×7 等宽像素体，仅 ASCII）。
该字体由 SDLGUI 仓库提供，本项目构建时读取依赖中的副本。
需要 Python 3.9+ 和 fontTools：

```sh
python3 tools/gen_ascii_font.py
```

## `make_icon.py`

生成 `assets/icon.png`（256×256）、`assets/icon-64.png`（兼容旧窗口图标）和
`assets/icon-1024.png`（macOS `.icns` 母版）。需要 `rsvg-convert`：

```sh
python3 tools/make_icon.py
```

先按 4 倍尺寸绘制再缩小，做超采样抗锯齿。运行时窗口图标已经由 SDL3_image
直接读取 `assets/icon.svg`，不再依赖 `icon-64.png`。

## `make_icns.sh`

用 macOS 自带的 `sips` 和 `iconutil` 把 PNG 转成 `.icns`。`make app` 会自动调用：

```sh
sh tools/make_icns.sh assets/icon-1024.png build/icon.iconset build/icon.icns
```

## `merge_compdb.py`

把 `clang -MJ` 写出的编译片段合并成标准的 `compile_commands.json`，
供 VS Code 的 C/C++ 扩展或 clangd 使用。`make compdb` 会自动调用：

```sh
make compdb
# 等价于：make clean && make COMPDB=1 && python3 tools/merge_compdb.py build/compdb compile_commands.json
```

## `gen_lost_icon.py`

生成内置主题的 lost 图标：64×64 的 RGBA 问号，输出成可编译的
`build/lost_icon.c`。`make` 会自动调用，不需要 Pillow：

```sh
python3 tools/gen_lost_icon.py -o build/lost_icon.c
```

加 `--png` 可以同时输出一份 PNG 副本；默认主题运行时优先直接加载
SDLGUI 的 `assets/default/icon/lost.svg`，一般不需要再用这个参数覆盖它。

生成的数据由 `src/sdlgui/src/theme.c` 通过 `SDL_CreateSurfaceFrom()` 直接使用，
作为没有外部主题图标时的最终回退。

## `gen_switch_icon.py`

旧脚本：生成一个独立的 64×64 白色抗锯齿圆 PNG。默认主题的旋钮现在以
SDLGUI 的 `assets/default/icon/knob.svg` 为源，由 SDL3_image 在运行时直接加载。

```sh
python3 tools/gen_switch_icon.py --png /tmp/knob.png
```

## `render_icons.sh`

默认主题图标以 SDLGUI 的 `assets/default/icon/*.svg` 为源文件，运行时由 SDL3_image
直接加载。此脚本把同名 PNG 导出到指定目录，只在需要兼容回退时使用：

```sh
sh tools/render_icons.sh build/theme-icons
```

需要 `rsvg-convert`（librsvg）。SVG 源文件保留在 SDLGUI 仓库中。

### Android 发布签名

`make BUILD=RELEASE android ABI=arm64-v8a` 生成不可调试的签名 APK。
`ANDROID_SIGNING_DIR` 默认为 `~/.local/share/pacman-gui/signing`，目录内需提供
单密钥的 `android.p12` 和密码文件 `android.pass`。请私下备份两者，后续升级需沿用同一证书。
本地调试使用 `make BUILD=DEBUG android ABI=arm64-v8a`。
