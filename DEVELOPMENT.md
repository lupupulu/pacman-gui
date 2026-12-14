# pacman-gui 开发文档

本文保留详细的控件、布局、主题和后端实现说明，以及开发/调试命令。
面向用户的安装、许可与贡献入口见 [README.md](README.md)。

## 依赖

- C99 编译器（gcc / clang）
- SDLGUI（构建前通过 Git 同步 `dev` 分支）
- SDL3 + SDL3_ttf + SDL3_image 开发包
- make
- git（首次构建时克隆 CDS v0.4.1）
- Python 3.9+（构建时运行 `tools/ttf_to_c.py`，把字体嵌成 C）
- 字体解析：macOS 用系统 CoreText；Linux 用 fontconfig
- gettext（可选，仅用于本地化）
- libalpm（可选，Linux 上用于读取 pacman 已安装包；Arch 的 `pacman` 包提供）

Arch Linux：

```sh
sudo pacman -S sdl3 sdl3_ttf sdl3_image fontconfig pacman
```

macOS（Homebrew）：

```sh
brew install sdl3 sdl3_ttf sdl3_image # 必需
brew install pkgconf gettext      # 可选：pkg-config；gettext 用于本地化
```

macOS 不需要 fontconfig：`src/sdlgui/src/sdlgui/fontlookup.c` 直接调用系统 CoreText，
还能把 `monospace` / `sans-serif` / `serif` 这类通用族名映射到 Menlo、SF Pro、
Times New Roman。没有 gettext 时 `_()` 会退化成英文原文，程序照常编译运行。

## 编译与运行

```sh
make          # 生成 build/pacman-gui
make run      # 编译并运行
make debug    # ASan/UBSan 版本，查内存问题
make app      # macOS：生成 build/pacman-gui.app
make run-app  # macOS：生成并用 Finder 打开 .app
make font     # 重新生成嵌入字体的 build/pacman_pixel_font.c
make locale   # 编译 po/*.po 到 build/locale
make clean    # 清理

# 优化级别 / 链接时优化；切换时 Makefile 会自动重建对象文件
make OPT=-O2 LTO=1
make OPT=-Os LTO=1
make OPT=-O3 LTO=1
```

首次构建用 Git 从同级 `../CDS` 或上游克隆 CDS `v0.4.1` 到 `src/CDS/`，可用 `CDS_REPO` 指定来源；
如果当前提交已经是 `v0.4.1`，`prepare-cds` 会跳过拉取。

`make prepare-sdlgui` 可单独同步 SDLGUI。普通构建会从
`https://github.com/lupupulu/sdlgui.git` 获取最新的 `dev`，也可用 `SDLGUI_REPO` 指定其他 Git 地址或本地路径。
请在独立仓库开发，`src/sdlgui/` 是构建副本。有未提交修改或无法获取分支时会停止构建。
`build/sdlgui.mk` 记录本次使用的提交，版本变化时 Make 会重新收集源文件。`make clean` 无需联网。

`make` 在 macOS 上没有装 pkg-config 也能工作：Makefile 会退回
`$(brew --prefix)` 下的 `include/` 和 `lib/`；装了 pkg-config 则自动使用
`sdl3`、`sdl3-ttf`（或 `SDL3_ttf`）和 `sdl3-image`（或 `SDL3_image`）模块。
Linux 上如果 `pkg-config` 能找到
`libalpm`，Makefile 会定义 `HAVE_LIBALPM`、编译 alpm 后端并链接 `-lalpm`；
找不到时不编译该后端，`pacman.c` 里对应的注册分支也不会生效。

macOS 上 `make app` 会生成标准应用包：

```
build/pacman-gui.app/Contents/
├── Info.plist
├── MacOS/pacman-gui
└── Resources/
    ├── assets/           主题配置与图标
    └── pacman-gui.icns   由 assets/icon-1024.png 生成
```

Dock 图标、菜单栏名称和高分屏支持都来自这个包；直接运行
`build/pacman-gui` 时系统仍会给它一个普通窗口，但不会有自定义图标。

这个 `.app` 默认仍然链接 Homebrew 里的 SDL3 / SDL3_ttf / SDL3_image / gettext，适合在本机
开发和测试。要分发到没有 Homebrew 的机器，需要用 `dylibbundler` 或
`install_name_tool` 把依赖的 `.dylib` 放进 `Contents/Frameworks/` 并改写
install name，然后做正式签名/公证。

## GUI 性能基准

`make test` 使用 `tests/Makefile` 构建输入框测试程序和三套 GUI 基准，并自动输出
SDLGUI、GTK 4 和 Qt 6 Widgets 的内存对比。交互式输入测试仍可用 `make test-input` 启动。
`make benchmark` 同时输出耗时与内存。GTK 与 Qt 开发包通过
`pkg-config` 的 `gtk4` 和 `Qt6Widgets` 模块查找，Qt 还需要 C++17 编译器。
GTK 需要显示服务来创建隐藏窗口，Linux 可以在桌面会话或 Xvfb 中运行。

```sh
make test
make -C tests
GDK_BACKEND=x11 xvfb-run -a make test
make test BENCH_ARGS='--rows 100 1000 5000 10000 --frames 90 --repeats 5'

make benchmark-build
python3 tests/benchmark/run.py --memory --memory-metric uss
python3 tests/benchmark/run.py --rows 100 1000 5000 10000 --frames 90 --repeats 5 --json
```

三套程序都在 800×480 的视口内滚动相同的非虚拟化列表。每行高 40 px，包含一个
文字标签和一个按钮。滚动从列表中段开始，每帧移动 17 px。基准先校验滚动前后的
像素，再预热 24 帧。SDLGUI 使用 SDL 软件渲染器，GTK 使用 Cairo 绘制快照，
Qt Widgets 渲染到 QImage。三者均同步绘制到内存，测量范围不包含窗口合成和 VSync。

每轮使用独立进程，在空视口、建表、首帧、滚动和销毁列表行后取样。
滚动耗时只测连续移动，随后再访问全列表中均匀分布的 48 个位置，并取滚动后的内存。
内存表的 `Growth` 是同一进程的滚动后读数减去空视口读数，可用于估算列表增量开销。
保留空视口时测得的 `Cleared` 包括框架缓存和分配器尚未归还的内存。

Linux 从 `/proc/self/smaps_rollup` 读取 RSS、PSS 和 USS。PSS 按共享比例分摊驻留页，
USS 是私有干净页与私有脏页之和。表格优先显示 PSS，缺少时使用 RSS。
可用 `--memory-metric` 切换，`--json` 保留所有阶段、匿名 PSS 和逐轮数据。
峰值 RSS 取系统高水位和各阶段 RSS 的最大值。macOS 报告 RSS。
[Linux 内核的进程内存指标说明](https://docs.kernel.org/filesystems/proc.html)

报告轮换工具包的执行顺序，表格取各轮指标的中位数。耗时表给出从初始化到空视口
首次绘制、建表、首个列表画面以及连续滚动单帧的 P50、P95。评估首次出现列表的
耗时，可以合看初始化、建表和首个列表画面三段。

结果适用于这组完整控件和 CPU 绘制路径。GPU 运行、GTK/Qt 的模型视图列表、
SDLGUI 实际包卡片和后端搜索属于不同工作负载。
[GTK 渲染接口](https://docs.gtk.org/gsk4/method.RenderNode.draw.html) ·
[Qt Widgets 渲染接口](https://doc.qt.io/qt-6/qwidget.html#render)

## VS Code / clangd

VS Code 的 C/C++ 扩展不会读取 Makefile 里的 `-I`，所以终端能编译时，
编辑器里仍然可能对 `<SDL3/SDL.h>` 报“找不到头文件”。

仓库里的 `.vscode/c_cpp_properties.json` 已经补上：

- `/opt/homebrew/include`（Apple Silicon）和 `/usr/local/include`（Intel）
- `src/`、`src/CDS/`
- `SDLGUI_USE_CORETEXT=1`、`cStandard: c99`

Intel Mac 把 `intelliSenseMode` 从 `macos-clang-arm64` 改成 `macos-clang-x64`。
改完后在命令面板执行 **C/C++: Reset IntelliSense Database**，或者重新打开窗口。

如果使用 clangd，先生成编译数据库：

```sh
make compdb   # 内部会 make clean，然后用 clang -MJ 重建并合并
```

根目录的 `compile_commands.json` 会被 clangd 自动读取；之后执行
**clangd: Restart language server**。`make clean` 会删掉这个文件，新增源文件后
重新运行 `make compdb` 即可。

也可以直接在终端查看真实参数：

```sh
pkg-config --cflags sdl3 sdl3-ttf sdl3-image
```

## 目录结构

```
Makefile       构建规则（macOS 用 Homebrew 前缀 + CoreText，Linux 用 pkg-config + fontconfig）
src/main.c     程序入口与主循环
src/init.c/.h  主界面导航项和页面创建
src/pacman.c   包管理器后端注册表、统一包视图与软件包卡片
src/pacman.h    package_t、pacman_t 和后端接口
src/pacman_linux.c/.h     Linux 后端注册及 Wine、Waydroid 只读枚举
src/pacman_flatpak.c      Flatpak 应用枚举、搜索和操作
src/pacman_alpm.c/.h      libalpm 已安装包后端
src/pacman_homebrew.c/.h  Homebrew 后端（已安装枚举与可安装包搜索）
src/sdlgui/src/sdlgui/
  sdlgui.c/.h       窗口、鼠标、绘制、事件循环与高 DPI 处理
  layout.c/.h       布局树、draft、label、list、tab、bbox 与 layout button
  input.c/.h        layout_input 与输入框控件 widget_input
  widget.c/.h       按钮、开关、选择器、侧栏、滑块与设置行控件
  theme.c/.h        主题、配色、字体缓存与 TOML 配置
  fontlookup.c/.h   字体族名 -> 字体文件（macOS CoreText / Linux fontconfig）
  sdlgui_i18n.h     本地化入口
src/CDS/       构建时克隆的 CDS v0.4.1（不纳入本仓库）
src/CDS/cds.c  CDS 实现单元（Windows 下由 SDLGUI 的 input.c 补充行编辑实现）
tools/prepare_cds.sh  克隆、校验并切换 CDS 标签
packaging/macos/Info.plist   macOS 应用包信息
build/pacman_pixel_font.c    构建时生成的嵌入字体源（已被 .gitignore 忽略）
build/lost_icon.c            构建时生成的内置 lost 图标源（已被 .gitignore 忽略）
build/locale/<lang>/LC_MESSAGES/pacman-gui.mo  由 po/*.po 编译的翻译（已被 .gitignore 忽略）
po/*.po                      界面翻译源文件
assets/theme.toml            主题名映射（theme 参数 -> 主题目录名）
assets/default/config.toml   默认主题的共享设置与切片文件映射
assets/default/light.toml    浅色配色
assets/default/dark.toml     深色配色
assets/default/icon/*.svg     默认主题图标源文件，运行时由 SDL3_image 直接加载
assets/default/icon/*.png     可选 PNG 回退资源
assets/icon.svg               应用窗口图标，运行时直接加载
assets/icon.png               桌面/打包用 PNG 图标
assets/icon-1024.png          macOS ICNS 母版
tools/         字体、图标、icns 与编译数据库生成脚本
assets/        主题、字体、图标
build/         构建产物（已被 .gitignore 忽略）
```

`Makefile` 分别编译 `src/*.c` 和 `$(SDLGUI_DEP_DIR)/src/sdlgui/*.c`，并显式加入
`src/CDS/cds.c`。所有对象都依赖 `prepare-cds`：首次构建会先克隆 CDS 并切换到
`v0.4.1`；当前提交已经是 `v0.4.1` 时跳过拉取。

## 代码要点

- SDL3 用返回值判断成败（`bool` + `SDL_GetError()`），没有 SDL2 那种 `int` 返回码。
- `SDL_Window *` / `SDL_Renderer *` 在 SDL3 里已经是不透明指针，创建时传 `&window`。
- `SDL_SetRenderVSync(renderer, 1)` 让主循环跟着显示器刷新走，否则会空转占满一个核。
- 主循环固定三段：`SDL_PollEvent` 收事件 → `sdlgui_handle_event()` 处理事件 →
  `SDL_RenderClear` / 绘制 / `SDL_RenderPresent`。`sdlgui_handle_event()` 封装了
  退出、Escape、窗口尺寸、系统主题、鼠标状态和输入框事件；返回 0 时退出主循环。
  `SDL_PollEvent` 本身仍留在 `main.c`。
- 自定义布局在 `layout_create` 中传入一个事件处理函数，按 `layout_event_t` 分派更新、绘制、鼠标和清理。未处理的事件返回 `LAYOUT_EVENT_UNHANDLED`。
- 用 `layout_set_animation(layout,1)` 启动或重启动画，传入 0 停止。
  自定义更新调用 `layout_update(layout)` 后，布局先对齐，再分派 `LAYOUT_EV_ANIMATE`。
  动画已过的毫秒数为 `SDL_GetTicks()-layout->animation_start`。
- 窗口创建时带 `SDL_WINDOW_HIGH_PIXEL_DENSITY`：macOS 的 Retina 显示器上，
  窗口尺寸按“点”算，drawable 是它的 2 倍像素。布局、鼠标坐标统一用窗口逻辑尺寸，
  `SDL_SetRenderLogicalPresentation(..., SDL_LOGICAL_PRESENTATION_STRETCH)` 负责把
  逻辑坐标映射到物理像素；`theme_obtain_font()` 内部再按 `sdlgui_get_scale()` 放大字号，
  所以文字不会在 Retina 上变小或发虚。
- `SDL_GetWindowSize()` 返回逻辑尺寸，`SDL_GetWindowSizeInPixels()` 返回物理尺寸；
  hi-DPI 下两者不同，混用会让控件看起来缩水一半。

## 系统字体与嵌入字体

`assets/PacmanPixel-ASCII.ttf` 在构建时由 `tools/ttf_to_c.py` 转成
`build/pacman_pixel_font.c`，随后编译并自动链接进可执行文件，运行时不需要外部字体文件。
生成物只留在 `build/` 下，`make clean` 会一起清掉；修改字体后普通 `make` 会自动重新生成，
也可以显式运行 `make font`。

`sdlgui_init()` 先用内嵌字体预热第一个字号（20 pt），然后加载主题。
配置里的 `fonts` 数组是逻辑族名，`theme_obtain_font()` 把“族名 + 字号”当缓存键：

- macOS：CoreText 找到字体文件；`.ttc` 集合会读 `name` 表匹配 PostScript 名，
  从而打开正确的 face（例如 `Helvetica Neue:style=Bold` 会命中 `HelveticaNeue-Bold`）。
- Linux：fontconfig 匹配，`FC_INDEX` 直接给出 face 序号。
- 找不到字体、或字体打不开时，回退到内嵌的像素字体。

具体用法和 SDL3_ttf 打开方式见 `tools/README.md`。

## 应用图标与默认布局

应用图标的矢量源文件为 `assets/icon.svg`，使用原创的蓝色软件包和安装箭头。
窗口图标由 SDL3_image 在运行时直接加载 SVG；`tools/make_icon.py` 仍可导出
`icon.png`（256px）、`icon-64.png`（兼容旧窗口图标）与 `icon-1024.png`（ICNS 母版）。

默认界面使用 Breeze 风格的侧栏、固定搜索工具栏和独立滚动列表；
默认窗口为 960×640，最小为 640×420。窄窗口中的软件包来源会移到包名下方，
避免与名称重叠。侧栏通过 `widget_tabs_select()` 即时切换页面。拖动侧栏右边缘
可调整宽度，剩余内容区至少保留 400 px。顶部按钮可切换到图标模式；再次展开时恢复
之前的宽度。应用通过 `widget_sidebar_create()` 定义导航项，再给侧栏的 tabs 挂接对应页面。
侧栏的尺寸和配色由独立的 `[sidebar]` 表配置，`sidebar.width` 设置首次展开宽度，
`sidebar.animation_time` 控制展开/紧凑切换的动画时长。`[slider]` 配置列表滚动条。

## 主题图标

图标和字体一样按文件和尺寸缓存：

- 配置根层可选 `icon_path`，相对 `config.toml` 所在目录；不写时默认
  `<配置目录>/icon`。只有不带目录的图标名会相对它解析。
- `theme_obtain_icon(file,size)` 取图标，`file` 可以是绝对路径、带目录的相对路径或
  图标名。带目录的路径直接使用，图标名没有扩展名时优先加载 `name.svg`，
  其次加载 `name.png`；纹理按请求的逻辑边长乘 UI 缩放后栅格化，缓存键是
  `(file,size)`。返回的纹理由主题缓存管理，主题切换或退出后失效。
- 找不到或加载失败时直接回退到内嵌 lost 问号，不再查找主题自己的 lost。
  `theme_init()` 在 `sdlgui_init()` 中调用，负责预热默认字体和这个占位图标。
- `widget_switch_create()` 按 `"knob"` 取旋钮，侧栏导航项、内联 `\name`
  标记以及 `widget_sidebar_create()` 的 `.icon` 字段都直接传图标名或文件。
  不再需要预先注册图标规则或分配下标。

内置主题的 `icon_path` 为 `NULL`，它的 lost 图标是一个 64×64 的白色问号，
由 `tools/gen_lost_icon.py` 在构建时生成到 `build/lost_icon.c`，和嵌入字体一样
链接进可执行文件，运行时不需要外部图片。

开关旋钮图标是纯运行时主题资源，默认文件为 `assets/default/icon/knob.svg`；
它不会嵌入可执行文件。实际加载的旋钮保持原色，如果主题没有提供旋钮，则回退到
lost 问号并按文字色着色。其余图标都按当前 `TEXT_CONTEXT` 的文字颜色着色，
因此浅色和深色配色下都能看清。默认主题提供 `lost`、`knob`、`package`、
`installed`、`install`、`update`、`delete`、`settings` 和 `warning` 图标。

默认主题直接加载 `assets/default/icon/*.svg`，不需要预先渲染 PNG。仓库保留的
同名 PNG 仅用于兼容旧主题或作为可选回退；确实需要导出时可运行：

```sh
sh tools/render_icons.sh
```

重新生成内置 lost 图标时：

```sh
python3 tools/gen_lost_icon.py -o build/lost_icon.c \
    --png assets/default/icon/lost.png
```

### 图标 + 文字

`draft_create_icon_with_text(align_pos,align_size,font,context,wl,hl,color)` 把图标和单行文字
合成到一张纹理里，`context` 支持内联图标：

- `\name`：取 `name` 的最长合法字符串（`[A-Za-z0-9_]*`）查图标并插入；
  找不到时回退到 lost 问号
- `\\`：输出一个反斜杠
- 末尾单独的 `\`：忽略
- 其他 `\x`：保留反斜杠，继续按普通文字处理

图标名按最长合法串解析：`\lostB` 会把 `lostB` 当成名字；要让 `B` 作为普通文字，
写成 `\lost B` 或 `\lost,B`。

文字不会自动换行；`wl` 大于 0 时按逻辑宽度裁剪。
`hl` 是图标高度（逻辑坐标）：`hl > 0` 时图标按这个高度渲染，宽度按原比例缩放；
`hl <= 0` 时退回字体行高。整体画布高度取字体行高和图标高度中的较大值，
图标和文字都垂直居中。
返回的 `draft_texture_t` 自己持有合成纹理，销毁 draft 时一并释放。

## 开关控件

开关控件是独立的 `widget_switch_t`，不共用按钮结构，点击后在开/关之间切换：

```c
#include "widget.h"

static void on_switch(int on,void *data){
    // on: 0=关，1=开
}

widget_switch_t *sw = widget_switch_create(
    layout_root_get_layout(),
    ALIGN_POS_CENTER,ALIGN_SIZE_FIXED,
    on_switch,
    NULL
);

widget_switch_set(sw,1);          // 程序化打开，不触发 callback
int on = sw->on;
```

点击回调的参数是切换后的状态（0/1），不是 `button_status_t`。

开关总长由 `switch.width` 控制，高度沿用 `button.height`，圆角取 `switch.rrect`。
旋钮图标边长由 `switch.icon_height` 控制，`0` 表示跟随轨道高度。
轨道从当前切片读取 `switch.off` 和 `switch.on`。

开关悬停时不会额外高亮，只保留开/关两种轨道颜色。

旋钮使用主题图标 `knob`（默认文件 `assets/default/icon/knob.svg`），
通过 `theme_obtain_icon("knob",knob_height)` 取得；按原图颜色绘制，不再按颜色字段
着色。图标默认铺满开关高度，因此圆形边缘与开关上下外沿对齐；主题没有提供该
图标时回退到 lost 问号。

旋钮滑动时长由 `switch.animation_time` 控制（默认 150 ms）。

不依赖主题的 raw 版本：

```c
widget_switch_t *sw = widget_switch_create_raw(
    parent,
    width,          // 轨道总长
    track_height,   // 轨道高度
    knob_height,    // 旋钮图标高度
    radius,         // 圆角半径；0=直角，<0 取轨道高度/2
    align_pos,align_size,
    off_color,      // 关闭轨道颜色
    on_color,       // 打开轨道颜色
    animation_ms,   // 滑动动画时长
    knob_texture,   // 调用方提供的旋钮纹理，开关不负责释放
    on_switch,
    NULL
);
```

`widget_switch_create()` 只负责从主题取尺寸、颜色、动画时长和旋钮纹理，
然后调用 `widget_switch_create_raw()`。

## 复选框

```c
widget_checkbox_t *cb=widget_checkbox_create(
    parent,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL_WIDTH,on_switch,NULL
);
if(cb!=NULL){
    widget_checkbox_set_text(cb,_("Explicit installs"));
    widget_checkbox_set(cb,1);
}
```

固定尺寸下默认显示一个方框。带文字的行可用 `ALIGN_SIZE_FILL_WIDTH` 给标签留出空间。
`widget_checkbox_set_text()` 复制文字，传入 NULL 清除。点击整行触发一次切换并回调新状态。
`widget_checkbox_set()` 只设置状态并启动动画。快速反向切换会从当前进度继续。
设置 `controllable=0` 可禁止用户切换。运行 `make test-checkbox` 检查绘制、点击和动画。

勾号使用主题图标 `check`，默认文件为 `assets/default/icon/check.svg`，颜色由 `checkbox.check` 指定。
侧栏每组默认全选。点击第一项可全选或清空本组，逐项勾选时第一项同步反映是否全选。
同组取并集，来源与安装原因取交集。全选表示不限，空选不匹配任何包。

## 设置行控件

`widget_item_t` 是设置页常见的“左侧说明 + 右侧控件”行：

```c
widget_item_t *s = widget_item_switch_create(
    layout_root_get_layout(), row_align,
    "\\settings Enable feature",
    on_switch, NULL
);

widget_item_t *b = widget_item_with_button_create(
    layout_root_get_layout(), row_align,
    "\\package Open settings",
    "\\settings Open",
    on_button, NULL
);

widget_item_t *sel = widget_item_selector_create(
    layout_root_get_layout(), row_align,
    "Theme",
    on_theme,
    NULL,
    "Light", "Dark", NULL
);
```

- 左侧文字使用 `draft_create_icon_with_text()`，因此支持 `\icon` 标记
- 右侧控件自动靠右、垂直居中
- 按钮宽度取 `switch.width`
- selector 每一项宽度取 `selector.item_width`
- 行高度取 `item_height`
- `widget_item_create_raw()` 接受现成的文字 draft 和右侧控件，适合自定义行

配置示例：

```toml
[switch]
width = 32.0

[selector]
item_width = 72.0
```

`widget_item_create_raw()` 成功后接管文字 draft；右侧控件会被挂到行布局下。

## 选择器控件

选择器是一条排列若干项的轨道。滑块标出当前选中项，点击后滑块平滑移动。

```c
static void on_select(size_t now,size_t from,void *data){
    printf("select %zu (from %zu)\n",now,from);
}

widget_selector_t *selector = widget_selector_create(
    layout_root_get_layout(),
    ALIGN_POS_CENTER_X,ALIGN_SIZE_FIXED,
    140.0f,                              // 每项宽度
    on_select,
    NULL,
    "\\lost Home",
    "\\knob Settings",
    "\\lost Profile",
    NULL                                 // 可变参数以 NULL 结尾
);
```

- 文字全部使用 `draft_create_icon_with_text()` 渲染，因此支持 `\icon` 标记。
- 轨道和选中滑块取切片的 `selector.track` 和 `selector.selected`，圆角取主配置的 `selector.rrect`。
- 点击后 `callback(now,from,data)`，`now` 是当前项下标，`from` 是原下标。
- 滑动动画时长取 `switch.animation_time`。
- 高度取 `button.height`，并保证至少容纳一行字体；`controllable=0` 时忽略点击。
- `widget_selector_create_title()` 参数相同，但文字使用 `TEXT_TITLE`，高度取标题
  行高（至少 `button.height`），适合顶栏/底栏的大号选择器。
主题版本仍使用可变参数；不依赖主题的 raw 版本才使用数组 + 数量：

```c
widget_selector_t *selector = widget_selector_create_raw(
    parent,
    align_pos,align_size,
    item_width,      // 每项宽度
    height,          // 选择器高度
    radius,          // 圆角半径；0=直角，<0 取高度/2
    font,
    items,           // const char *const *，可为 NULL
    count,
    track_color,     // 轨道颜色
    selected_color,  // 选中滑块颜色
    text_color,
    animation_ms,
    callback,
    data
);
```

setter：

```c
widget_selector_set_item(selector, 1, "\\installed Installed");
widget_selector_set_item_width(selector, 180.0f);
```

- `widget_selector_set_item()` 会复制并替换第 i 项文字，重建该项文字纹理。
- `widget_selector_set_item_width()` 会重设所有项目的宽度、对齐和文字换行宽度。
- `widget_selector_create()` / `_title()` 只负责从主题取字体、颜色和动画时长，
  然后调用 `widget_selector_create_raw()`。
- `widget_slider_vertical_create()` 将选项竖向排列。选中滑块按
  `slider.vertical.animation_time` 指定的时长移动，默认 0 ms，立即切换。

## 滑块控件

滑块用于长列表的垂直滚动。滑块高度由“视口高度 / 内容总高度”比例决定，
并受 `slider_least_height` 限制；拖动时回调收到**绝对滚动偏移**，可直接交给
`layout_list_set_slide()`：

```c
#include "widget.h"

static void on_slide(float offset,void *data){
    layout_list_set_slide((layout_list_t *)data,offset);
}

layout_list_t *list = layout_list_create(...);
widget_slider_t *slider = widget_slider_create(
    layout_root_get_layout(),
    ALIGN_POS_RIGHT,ALIGN_SIZE_FILL_HEIGHT, // 父布局右侧
    ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
    list_content_height,                  // 内容总长度
    0,                                    // 0=竖向，1=横向
    on_slide,
    list
);

// 滚轮/代码滚动列表后，把滑块位置同步过去
widget_slider_set(slider,layout_list_get_slide(list));

// 内容总长度未知时可以直接查询 list
float content_height=layout_list_get_content_height(list);
```

- `front_offset` / `back_offset` 是列表内容的前/后留白：滚动为 0 时第一个
  item 从 `front_offset` 之后开始，滚到末尾时最后一个 item 在 `back_offset`
  之前结束；`layout_list_get_content_height()` 和滚动范围都包含这两段空间。
- 需要让内容从悬浮控件底下经过时，把列表铺满父布局，再用
  `front_offset` 给第一个 item 让位；父布局裁剪到整块区域，悬浮控件最后绘制。

- 滑块厚度取 `slider.width`，最小长度取 `slider.least_height`，圆角取 `slider.rrect`。
  竖向时占父布局高度，横向时占父布局宽度。
- `all_height` 大于当前视口长度时才显示并响应鼠标；内容不足时自动隐藏且不触发回调。
- `lasting_time` 为鼠标停止操作后保持显示的毫秒数，`0` 表示始终显示；
  超过该时间后使用 `color_gradient()` 从滑块颜色渐变到全透明，时长由
  `slider.animation_time` 控制。
- 普通和拖动时的颜色分别取当前切片的 `slider.normal` 和 `slider.highlight`。

## 可滚动 Tab 布局

`layout_tab_create()` 创建一个整页内容可以上下滚动的页面布局（`layout_tab_t`）。
它和 `layout_list_t` 的区别是：list 负责一维排列子项；tab 的子布局是普通布局，
按 align 相对**整页内容**（宽度等于页面宽度，高度等于整页高度）定位，适合设置页、
详情页这类带任意子控件的可滚动页面。

```c
layout_tab_t *page = layout_tab_create(
    parent,
    0.0f,
    0.0f,
    ALIGN_POS_CENTER,ALIGN_SIZE_FILL,
    1200.0f,          // 整页高度；<=0 表示按子布局自动计算
    header,           // 子布局的 align 相对整页计算
    form,
    footer,
    NULL
);
page->front_offset = 24.0f;
page->back_offset = 24.0f;
```

- `l` 是可视区域；`to_draw` 是整页内容布局，子布局挂在 `to_draw` 下。
- `content_height` 固定整页高度；传 0/负数时自动取
  `max(视口高度, 子布局下边界)`。
- 使用 `ALIGN_POS_FREE` 的子布局按整页相对坐标处理，会随内容一起滚动。
- `layout_tab_add()` 追加子布局；`layout_tab_slide()` / `layout_tab_set_slide()` / `layout_tab_get_slide()`
  负责滚动；`layout_tab_get_content_height()` 返回含前后留白的总长度，可直接交给 slider。
- 视口裁剪由 `l` 负责；完全在视口外的子布局不参与鼠标命中，滚轮优先由
  子布局消费，没人消费时 tab 自己滚动。
- 自动高度适合按 y 堆叠的固定高度子布局；如果子布局的高度或垂直位置
  依赖整页高度，请使用固定 `content_height`，避免高度和子布局互相影响。

## 位置与尺寸对齐

构造布局、draft 和 bbox 时依次传入位置和尺寸。例如，`ALIGN_POS_TOP_RIGHT,ALIGN_SIZE_FIXED`
把固定大小的对象贴到父布局右上角。`ALIGN_POS_OUT_TOP`、`ALIGN_POS_OUT_BOTTOM`、
`ALIGN_POS_OUT_LEFT` 和 `ALIGN_POS_OUT_RIGHT` 贴在父布局外侧，另一轴居中。
要把子布局放在父布局右侧并与顶边对齐，中间留 8 个逻辑像素，可写
`ALIGN_POS(ALIGN_AFTER,ALIGN_START,8,0)`。外侧子布局仍受祖先视口裁剪。

`ALIGN_SIZE_FILL` 填满父布局，`ALIGN_SIZE_FILL_WIDTH` 和 `ALIGN_SIZE_FILL_HEIGHT`
只填充一个方向。`ALIGN_SIZE_SCALE(0.5f,1.0f)` 取父布局一半宽度和全部高度，
`ALIGN_SIZE_OFFSET(-16,0)` 取父布局宽度减 16、高度不变。

## Label 布局

`layout_label_create()` 在 `layout.c` 里提供了一个简单的文字标签布局：

```c
TTF_Font *font = theme_obtain_font(theme_get_font(TEXT_CONTEXT),
                             theme_get_text_size(TEXT_CONTEXT));

layout_label_t *label = layout_label_create(
    parent,
    300.0f, 80.0f,                         // 标签宽高
    ALIGN_POS_CENTER,ALIGN_SIZE_FIXED, // 标签自身位置
    ALIGN_POS_CENTER,                 // 文字在标签内居中
    font,
    "标签文字",
    theme_get_text_color(TEXT_CONTEXT)
);
```

- `text_align` 只接受位置参数，例如 `ALIGN_POS_LEFT` 表示靠左并垂直居中。
- 文字会按标签宽度自动换行，并在标签高度处裁剪
- 传入的文字会被复制，调用方可以立即释放临时字符串
- 标签自身通过 `align_pos` 和 `align_size` 参与布局更新，`text_align` 控制文字在标签内的对齐

## Package 卡片

`layout_package_create(package_t *package)` 创建一个高 104 的软件包卡片。
卡片实现放在 `pacman.c` 里（原来的 `pacman_gui.c/.h` 已合并进去），
`pacman.h` 只暴露这一个构造函数：

- 包名：`TEXT_SUBTITLE`
- 版本、来源、维护者/提交者、许可证：`TEXT_CONTEXT`
- 来源显示在首行右侧：普通后端取 `pacman_t.name`；alpm 后端里非 AUR 包
  显示为 `pacman`，AUR/`pacman -Qm` 标记的外部包显示为 `aur`
- 右侧按钮上下排列且等宽：
  - 未安装：`\\install install`
  - 已安装且检测到新版本：上方 `\\update update`，下方 `\\delete delete`
  - 已安装且已是最新：上方 `\\install reinstall`，下方 `\\delete delete`
- 版本行在可更新时显示 `Version: 旧版本 -> 新版本`
- maintainer 和 submitter 都为空时，整行人员信息不创建、不显示
- `licenses` 为空时不创建许可证行
- 只有 `package->from->official` 为 1，且
  `package->foreign == 0 || package->from->foreign_manageable == 1`
  的卡片才创建按钮：alpm 找到 AUR helper 后 `foreign_manageable` 为 1，
  AUR 包也能操作；没有包管理能力的后端只显示信息。按钮通过
  `pacman_action_start()` 把操作交给后台线程，不会在回调里直接跑 pacman。
- 内核、驱动、基础库等关键包在 `pkg_add()` / `pkg_available_add()` 时通过
  `pacman_package_is_critical()` 写入 `package_t.need_warning`：第一次点击
  只把按钮文字改成 `\\warning + 原操作`（例如 `\\warning \\install reinstall`），
  第二次点击才真正启动操作；操作被后端拒绝时按钮恢复原文。图标名是
  `warning`，默认主题提供 `assets/default/icon/warning.svg`。
- 关键包规则在 `pacman.c` 的 `package_critical_rules[]`，按名字前缀 +
  `-` 边界匹配，包含 `linux*`、`nvidia*`、`xf86-video*`、`mesa*`、
  `amdgpu*`、`dkms*`、`systemd*`、`glibc*`、`gcc-libs*`、`grub*`、
  `refind*`、`zfs*`、`virtualbox-host-modules*`、`pacman*`、`filesystem*`、
  `pam*`、`openssl*`、`dbus*`、`mkinitcpio*`、`dracut*`、`plymouth*`、
  `sudo*`、`bash*`、`coreutils*`。

`init.c` 里创建 tabs 和页面布局，`main.c` 只负责初始化和事件循环：
- `package` 页：搜索可安装包，结果卡片带 install 按钮
- `installed` 页：所有已注册后端的已安装包列表，可滚动，右侧带滑块
- `settings` 页：空矩形

installed 页是一个容器，里面放 `layout_list_t`、右侧 `widget_slider_t`，
顶部还有一行搜索框（`widget_search_input_create()`）和空结果提示；
滑块通过 `layout_list_get_content_height()` 获取内容总长度，并在页面更新时同步
`layout_list_get_slide()`。卡片宽度由所在的 `layout_list_t` 决定，内部标签和按钮会在
`package_update()` 中按卡片宽度重新定位。后端没有提供 maintainer/submitter 时，
人员信息行会被省略。UI 初始化时列表为空；后台枚举每完成一个后端，
`pacman_installed_progress()` 就递增一次。主循环发现进度变化后调用
`init_ui_begin_refresh_packages()`：它从当前注册表取一份稳定指针快照
`pacman_package_snapshot()`，清空旧卡片后从快照补卡片；每帧同时受
`PAGE_CARDS_PER_FRAME` 和 4 ms 时间预算限制，避免输入时长时间占用主线程。因此 alpm 先枚举完时可以先显示 alpm 的包，不必等
Homebrew 或其他后端全部结束；后续后端完成时再取新快照重建。包操作完成后的
整表重建会先记下滚动位置，等卡片重新长到足够高再恢复，更新单个包不会跳回顶部。

搜索框的 `change_callback` 只记录过滤词和脏标记，清空列表并重新扫描放在
`installed_page_update()` 里做，避免在遍历子布局的过程中删除列表项。
过滤不区分 ASCII 大小写，只匹配包名；没有命中时显示 “No matching packages”。

### packages 搜索

`package` 页走的是后端搜索，不依赖本地已安装列表：

- 输入停顿 `PACKAGES_SEARCH_DELAY`（350 ms）后自动搜索，回车立即搜索；
  输入一旦变化就把旧结果标记为过期并清空，立即显示“正在搜索软件包...”，
  不再继续展示上一个关键词的卡片
- UI 线程先调用 `pacman_search_begin(keyword)` 清空旧注册表，再在
  `pthread` 里调用 `pacman_search_run()`；结果写进独立的可安装包注册表
  `pkg_available`。每完成一批（后端或后端内部检查点），搜索线程按相关性
  排序并推进 `pacman_search_progress()`
- 主线程发现进度变化后用 `pacman_available_snapshot()` 取稳定指针快照，
  按 `PAGE_CARDS_PER_FRAME` 和 4 ms 时间预算每帧补卡片；一个后端结束就先
  列出它的结果，不必等所有后端都搜完，所以结果很多时界面也不卡
- 相关性顺序：包名完全匹配 > 包名前缀匹配 > 包名子串匹配 > 来源/描述命中；
  同分时按名称、官方包优先、后端名的顺序稳定排列
- 搜索注册表保留全部候选项；侧栏筛选来源和安装原因后，页面按相关性最多创建 300 张卡片。
  调整筛选使用已有的快照，保留输入框中的关键词。
- 结果里已经安装过的包会被标记为 `PKG_STAT_INSTALLED` 并补上本地版本号，
  有更新时同步 `update_available/new_version`，卡片显示 update/delete 或
  reinstall/delete 按钮
- 已安装快照同时包含显式安装与依赖安装的包。两页共享来源与安装原因条件，
  未安装或安装原因未知的结果在“全部软件包”下显示。
- 已安装列表装载完成前（`pacman_installed_ready()` 为 0）不会读取
  `pkg_installed` 的完整状态；搜索完成后如果 loader 还没结束，主线程会在
  loader 完成后刷新一次 packages 页，补上已安装标记
- 关键词为空时只清空结果，不启动线程；没有结果时显示 “No matching packages”，
  还没搜索时显示输入提示

两个包页面使用独立的工具栏与滚动视口。`page_update_view()` 按搜索框的实际高度
计算列表顶部，并让滚动条跟随视口。拖动或收起侧栏时，当前页面内容与工具栏同步调整。

## 包管理器后端

`pacman.c` 维护已注册后端列表，以及一个所有后端共用的全局已安装包数组
`pkg_installed`。installed 页不直接引用具体后端，而是通过 `pacman.h` 的
统一接口遍历：

```c
size_t count=pacman_package_count();
for(size_t i=0;i<count;i++){
    package_t *pkg=pacman_package_at(i);
}
```

`pkg_installed` 以 `package_t.name` 升序排列，增删由 `pacman.c` 统一负责。
数组里存的是独立 malloc 的 `package_t *`，追加/排序只移动指针，不移动
`package_t` 本身；因此 UI 卡片可以持有稳定指针，后台线程继续加载也不会失效。
注册表数组由 `registry_lock` 保护，`pacman_package_snapshot()` 在锁内复制一份
指针快照供 UI 逐帧建卡。

- `package_t.from` 现在是指向所属后端的 `pacman_t *`；它不再是字符串，
  AUR 后端将来只需要提供自己的 `pacman_t`，注册表就能区分来源。
- `pkg_add()` 把包插入有序位置；如果 `from/name/meta_data/variant/version` 全部相同
  的包已经存在，说明该后端的缓存过期，会先 `pkg_del_from(pkg->from)` 再调用
  `pkg->from->list_installed()` 重建。
- `pkg_del()` 按这四项精确匹配并删除；找不到时同样触发对应后端的重建。
- `pkg_del_from(pacman_t *from)` 删除来自给定后端的全部包。
- `pkg_add()` 接管 `name/version/new_version/description/licenses/submitter/variant`
  的所有权。`from` 是借用的后端指针。`meta_data` 默认借用，设置 `owns_meta_data` 时由注册表释放。

`pacman_backend_find("alpm")` 按 `pacman_t.name` 查找已注册后端。

### 可安装包视图

`package` 页用另一套注册表 `pkg_available`，和已安装列表完全分开：

- 后端实现 `pacman_t.search(keyword)`，通过 `pkg_available_add()` 把搜索结果
  放进来，字段所有权与 `pkg_add()` 相同。
- `pkg_available_add()` 按 `from/name/meta_data/variant` 去重，和 `pkg_add()` 不同，
  它不会触发 `pkg_resync()`，避免在搜索线程里回头写已安装数组；
- 新条目先追加，每个检查点由 `pacman_search_commit()` 在锁内按相关性
  qsort：包名完全匹配 > 前缀 > 子串 > 来源/描述命中；同分时官方包优先；
- `pacman_search_begin(keyword)` 在 UI 线程清空注册表并重置进度；
  `pacman_search_run()` 在后台线程依次调用所有支持搜索的后端，每完成一批
  就通过 `pacman_search_commit()` 排序、推进 `pacman_search_progress()`，
  最后置 `pacman_search_done()`。清空必须发生在 UI 释放旧快照之后，否则
  后台线程释放 `package_t` 会让页面拿到悬空指针。alpm 在官方
  仓库结果解析完、开始 AUR 网络搜索前会先 commit 一次，所以官方结果可以先
  显示；Homebrew 的 formula/cask 也各 commit 一次；
- 主线程按进度变化调用 `pacman_available_snapshot()`，从有序快照逐帧生成卡片；
  搜索线程继续追加下一批结果时，旧快照里的 `package_t` 指针仍然有效；
- 窗口关闭时先调用 `pacman_search_cancel()`，再 join 搜索/枚举线程；
  `alpm_run()` 用 `poll(...,100ms)` 轮询并在取消时 `SIGKILL` 子进程，
  避免 `pacman`/`yay` 网络卡住导致窗口无法退出；
- `pacman_installed_find(package->from,name)` 用来判断搜索结果是否已安装；
- `pacman_quit_all()` 会一并释放可安装注册表。

默认注册逻辑在 `register_default_backends()` 中：

- `pacman_alpm_available()` 为真时注册 libalpm 后端；
- `pacman_homebrew_available()` 为真时注册 Homebrew 后端；
- Linux 还会调用 `pacman_register_linux()`，按运行环境注册以下三个后端。

因此没有安装 Homebrew 的系统不会注册 Homebrew 后端，也不会执行 `brew` 命令。

### Linux 上的 Flatpak、Wine 和 Waydroid

Flatpak 使用 PATH 中的 `flatpak`，通过 SDL 子进程传递参数。只列出应用，分别查询
`--user` 和 `--system`。`name` 仅保留最后一个点之后的短名，`meta_data` 保存完整应用 ID，`variant` 保存范围、仓库、架构与分支。
检查更新仅读取缓存。搜索按应用 ID 或名称匹配，缺少缓存时尝试在线获取仓库索引。
安装使用指定仓库和完整 ref，更新与卸载使用对应范围及完整 ref。卸载保留应用数据。

Wine 读取当前前缀下的 `system.reg` 与 `user.reg`，跳过隐藏卸载项。
Waydroid 从 `$XDG_DATA_HOME/waydroid/data/system/packages.list` 读取包名，
无法读取时改用 `applications/waydroid.*.desktop`。数据目录默认是 `~/.local/share`。
两者均不启动运行环境，不提供安装、更新或卸载回调。

Linux 下运行 `make test-backends`，测试用临时目录和模拟命令验证枚举、权限与操作参数。

### libalpm 后端

`pacman_alpm.c` 用于读取本机 pacman 本地数据库：

- 只有编译时检测到 `libalpm`，并且 `/var/lib/pacman/local` 可读时才启用；
- `init()` 用 `alpm_initialize("/","/var/lib/pacman/",&err)` 打开数据库；
- `list_installed()` 通过 `alpm_get_localdb()` / `alpm_db_get_pkgcache()`
  遍历已安装包，并用 `pkg_add()` 加入全局数组；
- 通过 `alpm_pkg_get_reason()` 记录显式安装或依赖安装，按包名搜索覆盖两者；
- 填入名称、版本、描述、许可证、packager、安装大小；
- `stat = PKG_STAT_INSTALLED`，`from` 指向 `pacman_alpm()` 返回的后端。

### 官方仓库搜索、更新检查与包操作

`pacman_alpm.c` 的本地数据库仍用 libalpm，同步数据库查询和需要 root 的
安装事务交给 `pacman` 命令本身，避免在 GUI 里重复解析 `pacman.conf`：

- `search(keyword)` 执行
  `pacman -Ss --color never -- <keyword>`，解析官方同步仓库的结果；
  每行的 `repo/name version` 变成 `package_t`，`from` 指向 alpm 后端，
  `meta_data` 为 NULL，`stat = PKG_STAT_NULL`。之后如果找到了 AUR helper，
  再追加 AUR 搜索（见下面的“AUR 支持”）。
- `list_installed()` 结束后执行 `pacman -Qm --color never`，把不在官方同步
  仓库里的 AUR/手动安装包标记为 `foreign = 1`；`pacman -Qm` 失败时保守地
  把所有 alpm 包标成 foreign，避免误操作。
- `check_updates()` 执行 `pacman -Qu --color never`，把可升级包的
  `new_version` 和新版本标记写入已安装注册表；foreign 包不参与更新检查。
  安装列表加载后会自动调用一次，所以官方包卡片能显示 `旧版本 -> 新版本`。
- `install_package()` / `update_package()` / `uninstall_package()` 分别执行
  `pacman -S --asexplicit`、`pacman -S --asexplicit`、`pacman -R`
  （均带 `--noconfirm`）。显式安装不使用 `--needed`：如果目标已经作为依赖
  安装，`pacman -S` 会重装，而 `--asexplicit` 保证安装原因变为 explicit，
  刷新后可在“显式安装”条件下找到该包。
  普通用户下优先用 `pkexec` 触发 polkit；没有 pkexec 时退回
  `sudo -n`，没有提权工具就报错。命令通过 argv 传给 `execvp`，不经过 shell。
  动作不捕获 pacman 的 stdout/stderr，只看退出码：pacman hook 可能 fork 出
  继承管道的后台进程，如果等待 pipe EOF，包已经删掉但后台线程会一直不结束，
  主循环就不会重新枚举注册表。
- `official = 1` 且（包本身不是 foreign，或后端的 `foreign_manageable = 1`）
  时才允许这些操作；alpm 设置 official，并在找到 AUR helper 时设置
  `foreign_manageable`，把 foreign 包的安装/更新交给 helper。
- 所有命令都在后台线程执行。`pacman_action_start()` 会复制包名等字段，
  不继续持有注册表里的 `package_t`；主循环用 `pacman_action_poll()` 等待
  完成，然后清空旧卡片、重新枚举并重建 UI。
- 测试时可以设置 `PACMAN_GUI_DRY_RUN=1` 只记录命令不执行；
  `PACMAN_GUI_PACMAN=/path/to/fake-pacman` 可以替换 pacman 命令做解析测试。

### AUR 支持

AUR 没有独立的 libalpm 仓库，安装事务必须由 helper 完成；这里不新建一个
会重复枚举 installed 的后端，而是让 alpm 后端在找到 helper 时获得
`foreign_manageable = 1`：

- helper 按 `PACMAN_GUI_AUR_HELPER`、`yay`、`paru`、`pikaur` 的顺序查找，
  常见目录和 `PATH` 都会检查；找不到时 AUR 搜索跳过，foreign 包保持只读；
- `search()` 在 `pacman -Ss` 之后追加
  `helper -Ss --aur --color never -- <keyword>`，解析 `aur/name version`
  行；结果 `from` 仍指向 alpm 后端、`foreign = 1`、`meta_data = "aur"`，
  同名官方结果已存在时跳过，避免重复卡片；
- 卡片来源因此显示 `aur`，`foreign_manageable` 让 AUR 包也显示按钮；
  `pacman_action_start()` 和 `package_update()` 使用同一条件判断；
- `check_updates()` 在 pacman 官方更新之后追加
  `helper -Qu --aur --color never`，只给 foreign 包写 `new_version`；
- foreign 包的 install/update/reinstall 走
  `helper -S [--needed|--rebuild] --noconfirm <name>`，由 helper 自己提权；
  以 root 运行时拒绝执行（AUR 构建不能以 root 进行）；删除仍走
  `pacman -R`，因为 AUR 包在 pacman 本地数据库里就是普通包；
- helper 失败不会破坏注册表，主循环仍按原有流程重新枚举已安装包。
- AUR helper 的安装/更新动作与 pacman 一样不捕获 stdout/stderr，避免提权
  子进程继承管道导致操作线程永久等待；搜索和更新检查仍捕获输出并解析。

Makefile 通过 `pkg-config --exists libalpm` 做编译期判断：找到时定义
`HAVE_LIBALPM=1`、编译 `pacman_alpm.c` 并链接 `-lalpm`；没找到时不把该源文件
加入 `SRCS`。`pacman.c` 用 `#ifdef HAVE_LIBALPM` 决定是否包含头文件并注册后端。

### Homebrew 后端

Makefile 在构建时检查 `PATH`、`HOMEBREW_PREFIX`、`/opt/homebrew`、
`/usr/local` 和 `/home/linuxbrew` 下有没有 `brew`：找到就定义
`HAVE_HOMEBREW=1` 并编译 `pacman_homebrew.c`，否则不把该源文件加入 `SRCS`。
交叉编译或打包机没装 brew 时，可以用 `make HAVE_HOMEBREW=1` 强制编入；
想明确排除时用 `make HAVE_HOMEBREW=0`。

`pacman_homebrew.c` 实现了 `pacman_t` 的 Homebrew 版本。`official=1`，
因此已安装页会显示安装/更新/删除按钮：

- `pacman_homebrew_available()` 依次检查 `HOMEBREW_PREFIX/bin/brew`、
  `/opt/homebrew/bin/brew`、`/usr/local/bin/brew`、
  `/home/linuxbrew/.linuxbrew/bin/brew` 和 `PATH`；
- 找到 brew 才会注册后端，`init()` 只检查 brew 是否可用，
  `list_installed()` 调用 `brew list --versions --formula` 和
  `brew list --versions --cask`，从安装收据读取安装原因，再通过 `pkg_add()` 加入全局数组；
- 每个包创建一条 `package_t`，`stat` 统一设为 `PKG_STAT_INSTALLED`，
  `from` 指向 Homebrew 后端，`meta_data` 标记 `formula` 或 `cask`；
- `check_updates()` 清空本后端的更新标记后运行
  `brew outdated --verbose`，解析 `name (old) < new` / `name (old) != new`，
  写入 `update_available` 和 `new_version`；
- `query_installed()` 在已安装注册表里按后端+名字查找，补全版本、`stat`
  并清掉更新字段；
- `install_package` / `update_package` / `uninstall_package` 分别调用
  `brew install|upgrade|uninstall --formula|--cask <name>`，
  包名先过 `[A-Za-z0-9@._+-/]` 白名单，命令带 `HOMEBREW_NO_AUTO_UPDATE=1`；
- `update()` / `update_all()` 分别对应 `brew update` / `brew upgrade`；
- Homebrew CLI 文本没有 licenses、maintainer、submitter、描述等字段，这些内容
  使用卡片的空值回退；
- `search(keyword)` 调用 `brew search --formula <keyword>` 和
  `brew search --cask <keyword>`（带 `HOMEBREW_NO_AUTO_UPDATE=1`，避免搜索时
  触发自动更新），逐行取包名并通过 `pkg_available_add()` 加入可安装视图；
- 搜索关键词只保留 `[A-Za-z0-9@._+-/]`，确保不会被拼进 shell 命令；
- 搜索结果没有版本号，先填 `unknown`；命中已安装列表时由页面补上本地版本号。

`pacman_init_all()` 只初始化各后端，不再枚举软件包。`main()` 在
`sdlgui_init()` 之前调用它；`init_ui()` 完成后，主线程创建一个 pthread 执行
`pacman_list_installed_all()`，该线程通过各后端的 `list_installed()` /
`pkg_add()` 填充全局数组。每完成一个后端，`pacman_installed_progress()`
递增；主循环发现进度变化就调用 `init_ui_begin_refresh_packages()` 取当前
快照并重建列表，之后每帧按 `PAGE_CARDS_PER_FRAME` 补卡片。因此第一个后端
结束时就能看到它的包，不必等所有后端完成。

后台线程只追加注册表项；UI 读取的是快照指针，`package_t` 本身不会因数组
扩容而移动。退出时主线程会先 join 枚举线程，再调用 `pacman_quit_all()`
释放后端和包数据。

## Tabs 控件

Tabs 只负责页面切换，不再创建 selector。调用方先创建 selector，再传给 tabs：

```c
static void on_tab(size_t now,size_t from,void *data){
    // now: 新页下标，from: 旧页下标
}

static void tabs_size(float *w,float *h){
    *w = layout_root_width();
    *h = layout_root_height();
}

widget_selector_t *selector = widget_selector_create_title(
    layout_root_get_layout(), selector_align, 200.0f,
    on_tab, NULL,                       // 用户 callback 留在 selector 上
    "\\package 软件包",
    "\\installed 已安装",
    "\\settings 设置",
    NULL
);

widget_tabs_t *tabs = widget_tabs_create(
    layout_root_get_layout(),
    ALIGN_POS_FREE,ALIGN_SIZE_FIXED,
    tabs_size,
    selector
);

layout_t *pages[] = { package_page, installed_page, settings_page };
widget_set_tabs(tabs, pages, 3);
```

- selector 的 parent 为 `NULL` 时，tabs 才把它挂到自己下面并管理宽度
- selector 参数可为 `NULL`，这时由调用方通过 `widget_tabs_select()` 切换页面
- selector 已经挂在其他父布局下时，tabs 保持它的位置和宽度不变；页面与 tabs
  等大，tabs 会把 selector 标记为 `draw_last`，让它绘制在页面之上
- tabs 会保存 selector 原来的 callback/data，覆盖为内部转发函数：
  先切换页面，再调用原 callback
- 删除 tabs 时，外部 selector 的 callback/data 会恢复
- tabs 不再接收自己的 callback 参数
- `get_size` 每次 update 都会被调用，返回 tabs 的总宽高；返回 0 的字段沿用布局尺寸
- 只有当前页 `enable/active=1`，其余页不更新、不绘制、不接收鼠标
- 页面布局由 tabs 接管，删除 tabs 时一并释放
- `widget_tabs_select(tabs, index)` 可程序化切换；有 selector 时同步其选中状态
- `widget_set_tab(tabs, page, index)` 可单独设置/替换某一页

## 输入框布局

`layout_input_create()` 负责输入框的交互和文字显示：

- 鼠标进入布局时切换为 I-beam 文本光标
- 鼠标离开时恢复默认光标
- 左键点击布局后获取焦点，开始接收键盘输入
- 点击输入框外部时自动失去焦点
- 文本和光标由 CDS `input_buffer_t` 维护（`data`/`pos`）：布局只借用它的
  行编辑函数（`input_insert`/`input_backspace`/`input_delete`/`input_left`…），
  创建时关掉终端回显和终端模式切换，不启动 CDS 的输入循环
- 支持选区：`anchor` + `pos`，配合 Shift 扩展、全选、复制/剪切/粘贴
- 维护 UTF-8 文本、光标位置、最大字节数和焦点状态
- 内部用文字 draft 绘制输入内容，缓冲区变化时立即重建纹理
- 聚焦和光标/滚动变化时调用 `SDL_SetTextInputArea()`，把 IME 候选窗锚定到
  当前光标的小矩形，而不是窗口角落
- 背景和文字光标仍由调用方绘制

```c
static void on_submit(const char *text,void *data){
    printf("submit: %s\n",text);
}

TTF_Font *font = theme_obtain_font(theme_get_font(TEXT_CONTEXT),
                             theme_get_text_size(TEXT_CONTEXT));

layout_input_t *input = layout_input_create(
    layout_root_get_layout(),
    320.0f,                     // 宽
    44.0f,                      // 高
    ALIGN_POS_CENTER_X,ALIGN_SIZE_FIXED,
    "",                         // 初始文字
    font,
    theme_get_text_color(TEXT_CONTEXT),
    128,                        // 最大字节数，0=不限制
    on_submit,                  // 回车回调，可为 NULL
    NULL
);
```

主循环里把事件交给统一处理函数：

```c
while(SDL_PollEvent(&ev)){
    if(!sdlgui_handle_event(&ev)){
        break;                  // QUIT / 无输入焦点时的 Esc
    }
}
```

`sdlgui_handle_event()` 会优先把文本和编辑键交给当前焦点输入框，然后处理
窗口、主题、鼠标等系统事件。`SDL_PollEvent` 保留在调用方主循环中。

支持的编辑操作：

- 普通文字输入（有选区时替换选区）
- `Backspace` / `Delete`（有选区时删除选区）
- `Left` / `Right` / `Home` / `End`
- `Ctrl+Left` / `Ctrl+Right`：按词移动；`Ctrl+Backspace`：删前一个词
- `Shift+方向` / `Shift+Home` / `Shift+End`：扩展或收缩选区
- `Ctrl/Cmd+A` 全选，`C` 复制，`X` 剪切，`V` 粘贴
- `Enter` 调用回调
- `Esc`：有选区时先取消选区，再按一次失焦

选区 API（`layout_input_t`）：

```c
size_t start, end;
if(layout_input_selection_range(input, &start, &end)){
    // start/end 是 UTF-8 字节下标，start < end
}
layout_input_select_all(input);            // 全选
layout_input_set_selection(input, a, b);   // 指定固定端/活动端
layout_input_clear_selection(input);
layout_input_copy_selection(input);        // 写入系统剪贴板
layout_input_cut_selection(input);         // 复制后删除
layout_input_delete_selection(input);      // 只删除
float x = layout_input_offset_x(input, start);  // 画选区用的窗口横坐标
```

鼠标选区由控件层处理：按下时把 `anchor` 固定在点击位置，拖拽时移动活动端；
双击选中单词（`layout_input_select_word_at()`），Shift+点击从原选区扩展。

滚动：

- 鼠标在输入框内、且文字宽度超过输入框宽度时，消费滚轮的左右横移
- 横移会调整 `input->text_scroll`，文字渲染起点随之左右滑动
- 文字较短时不消费横向滚轮
- 文字变短或输入框变宽后，偏移会自动夹回有效范围

调用方读取状态绘制背景/光标：

```c
const char *text = layout_input_text(input);
size_t cursor = layout_input_cursor(input);
int focused = layout_input_is_focused(input);

// 文字 draft 的横向起点已经按 text_scroll 调整
float scroll = input->text_scroll;
float text_width = input->text_width;
```

`cursor` 是 UTF-8 字节下标，并且始终落在字符边界上。`max_bytes` 限制的是
文本字节数（不含结尾 `\0`），截断时不会留下半个 UTF-8 字符。
背景、光标和光标闪烁由外部根据这些状态绘制；需要现成的外观和鼠标交互时
用下面的 `widget_input_create()`。

`layout_input` 也提供程序化编辑接口，供控件层组合使用：
`layout_input_set_text()`、`layout_input_set_cursor()`、
`layout_input_set_cursor_at()`、`layout_input_set_max_bytes()` 和
`layout_input_scroll_into_view()`。

> CDS/input 的光标移动用 `mbtowc`/`wcwidth`，依赖多字节 locale。
> `sdlgui_init()` 会先按环境 locale 初始化，环境是 `C`/POSIX 时回退到
> `C.UTF-8`、`en_US.UTF-8` 等常见 UTF-8 locale，避免方向键按字节移动。

输入框使用的字体必须包含要显示的文字字形。需要中文时可传入
`PingFang SC` 等包含 CJK 字形的字体。

## 输入框控件

`widget_input_create()` 在 `layout_input_t` 之上补全外观和鼠标交互，
开箱即用；`widget_search_input_create()` 是搜索框版本，额外带放大镜图标和
清除按钮。

```c
static void on_search_change(const char *text, void *data){
    // 每次内容变化后调用：键盘、粘贴、清除按钮、set_text 都会触发
}

widget_input_t *search = widget_search_input_create(
    panel,
    0.0f,                       // 宽度，<=0 时取父布局宽度
    ALIGN_POS_CENTER_X,ALIGN_SIZE(ALIGN_OFFSET,ALIGN_FIXED,-32.0f,0),
    "搜索已安装的软件包",
    on_search_change, NULL,     // 内容变化回调
    NULL, NULL                  // 回车提交回调
);
```

外观：

- 圆角取 `button.rrect`，普通边框取 `button.border`，焦点边框取 `input.focus_border`
- 悬停、聚焦时背景色和边框色平滑渐变到对应颜色，时长取
  `button.animation_time`
- 没有内容时显示占位文字；占位文字有自己的子布局，裁剪范围等于文字区
- 聚焦后显示文字光标，编辑后先常亮一个周期再按半周期闪烁
- 左侧图标和右侧清除按钮可选；图标与 × 都在创建时按物理像素程序化生成，
  不依赖字体字形或主题图片资源，绘制时按 `icon_color` 染色

交互：

- 点击文字区后聚焦，并把光标放到离鼠标最近的字符边界；按住拖动扩展选区
- 双击选中光标下的单词，Shift+点击从当前选区扩展
- 选区高亮画在背景之上、文字之下，颜色取 `selection_color`（默认由焦点
  边框色加 55 alpha），可用 `widget_input_set_selection_color()` 覆盖
- 点击清除按钮清空内容并保持焦点
- 内容为空时不显示清除按钮；`controllable=0` 时忽略鼠标但键盘仍可用
- 回车调用 `submit_callback`；`Esc` 先取消选区，再按一次失焦
- 文字溢出时自动滚动，让光标保持可见；横向滚轮仍可手动滚动

```c
widget_input_set_text(search, "font");        // 改写内容，光标移到末尾
widget_input_set_placeholder(search, "搜索");  // 替换占位文字
widget_input_set_icon(search, theme_obtain_icon("warning", 18.0f)); // 借用的纹理，控件不释放
widget_input_set_clear(search, 1);            // 启用清除按钮
widget_input_set_max_bytes(search, 96);       // 0 表示不限制
widget_input_focus(search);                   // 直接聚焦
```

`change_callback` 在控件自己的 update 里检测文本变化后调用，所以
`sdlgui_handle_event()` 处理完键盘事件后，下一帧就能收到回调；
`widget_input_set_text()` 同样通过这个路径通知调用方。

输入框控件不读取主题时用 `widget_input_create_raw()`：尺寸、圆角、字体、
背景/悬停/聚焦色、边框色、文字/占位/光标/清除按钮颜色和动画时长全部由
调用方传入，适合嵌到自定义配色的面板里。

## 输入框测试程序

仓库里有一个可交互的输入框测试程序：

- 源文件：`tests/input_test.c`
- 构建并运行：`make test-input`
- 测试布局只绘制文字，背景、边框和文字光标由测试程序绘制
- 初始文本包含中文，用于验证中文渲染
- 自动优先使用 `PingFang SC` 等 CJK 字体，找不到时回退主题字体
- 初始文本较长，用于验证横向滚轮滑动
- 最大字节数为 96

运行后可以：

- 点击输入框聚焦并输入，可使用系统输入法
- 输入法候选窗会锚定在文字光标附近
- 文字溢出时用横向滚轮滑动
- `Enter` 在日志中打印提交内容
- `Esc` 先失焦，再按一次退出

## 主题与资源搜索路径

`sdlgui_init(..., theme_name)` 先读取主题搜索路径中的 `theme.toml`：

- `theme_name` 非空时，用 `theme_name` 查同名键；
- `theme_name` 为 `NULL` 或空串时，查询 `default`；
- 命中时，用键对应的值作为实际主题名；
- 没有 `theme.toml`、没有对应键或值无效时，直接使用指定的名字，省略名字时用 `default`。

之后按实际主题名查找 `<主题名>/config.toml`；找不到时再查
`default/config.toml`，仍找不到则使用内置主题。主题加载逻辑独立在
`sdlgui_theme_init()` 中，由 `sdlgui_init()` 调用。

例如仓库里的 `assets/theme.toml`：

```toml
default = "default"
# slice = "dark"
system_cover = false
```

省略 `slice` 时跟随系统亮暗。指定切片名后固定使用该切片，名称不存在、为空或类型错误时
使用主题 `config.toml` 的 `default`，系统亮暗变化不会改变该选择。

`system_cover` 默认关闭。开启后，所有切片在读取 `color[0..3]` 时优先使用系统的窗口背景、
视图背景、强调色和链接色，未取得的颜色保留原值。`text` 和控件专用颜色仍由切片定义。
Windows 使用系统颜色和 DWM 强调色，深色模式下保留切片背景（高对比度模式除外）。
Linux 读取 KDE 的 `kdeglobals`，其他平台保留切片颜色。Windows 标题栏和边框跟随最终的
`color[0]`，忽略透明度。

也可以添加别名，例如 `Foo = "default"`。

未设置 `SDLGUI_THEME_PATH` 时，搜索路径依次是：

- 可执行文件/应用包所在目录下的 `assets`、`../assets`（开发时的仓库根）、`themes`
- macOS：`~/Library/Application Support/sdlgui`、`/Library/Application Support/sdlgui`、
  `/opt/homebrew/share/sdlgui`、`/usr/local/share/sdlgui`
- Linux：`/usr/share/sdlgui`、`~/.local/share/sdlgui`、`~/.config/sdlgui`

`SDLGUI_THEME_PATH` 环境变量会完全覆盖这份列表。例如在仓库根目录测试示例主题：

```bash
SDLGUI_THEME_PATH=assets ./build/pacman-gui
```

应用图标同理：`sdlgui_init()` 先按当前目录/绝对路径找，再找
`<可执行文件目录>/assets` 和 `<可执行文件目录>/../assets`。
macOS 的窗口图标 API 本身不生效，图标由应用包里的 `.icns` 提供。

### 主题配置格式 0.0.2

默认主题和内置回退采用 Breeze 风格。主背景、视图、按钮底色和强调色取自 KDE。
按钮、输入框和选择器使用 5 px 圆角，滚动滑块宽 8 px、最短 20 px。
[Breeze Light](https://github.com/KDE/breeze/blob/master/colors/BreezeLight.colors)、
[Breeze Dark](https://github.com/KDE/breeze/blob/master/colors/BreezeDark.colors)、
[Breeze 控件度量](https://github.com/KDE/breeze/blob/master/kstyle/breezemetrics.h)。

主题目录里的 `config.toml` 保存共享设置。`version = "0.0.2"` 和 `name` 必填。
`description` 可写主题说明。`[slices]` 至少列出一个切片，键是名称，值是切片文件路径。
主题映射、主配置和切片均通过 `confc_load` 读取，切片也可以采用 JSON 或 YAML。
切片和图标的相对路径以 `config.toml` 所在目录为基准。`icon_path` 缺省为 `icon`。

`default` 指定初始切片，省略时取按名称排序的第一个切片。未指定 `slice` 且系统能报告浅色或深色配色时，
SDLGUI 会尝试选择 `light` 或 `dark`。对应切片存在时，系统配色变化也会切换当前切片。
程序可通过 `theme_select_slice("dark")` 主动切换。

| 主配置键 | 用途 |
| --- | --- |
| `fonts`、`text_size` | 按标题、副标题、正文排列的字体族和字号。字号单位为 pt。缺少某一级时沿用最后一项。省略字体族时沿用当前设置，省略字号时用 18、14、13 pt。 |
| `item_height`、`button.height` | 列表项和按钮高度，单位为 px。按钮高度上限为列表项高度。 |
| `switch.width`、`switch.icon_height` | 轨道宽度和旋钮图标尺寸，单位为 px。图标尺寸为 0 时跟随轨道高度。 |
| `checkbox.size`、`checkbox.rrect`、`checkbox.animation_time` | 方框边长、圆角半径和开关动画时长，默认 16 px、4 px 和 180 ms。时长为 0 时立即切换。 |
| `selector.item_width` | 设置行选择器的每项宽度，单位为 px。 |
| `sidebar.width`、`sidebar.animation_time` | 主窗口侧栏首次展开的宽度和展开/紧凑切换时长，宽度单位为 px、时长单位为 ms。宽度默认 192 px，可拖动调整；默认主题时长 500 ms，未配置时回退 180 ms，0 表示立即切换。 |
| `slider.width`、`slider.least_height` | 滑块厚度和最小长度，单位为 px。 |
| `message.max_width_offset` | 消息最大宽度占窗口宽度的比例，默认 0.9。 |
| `message.animation_time`、`message.last_time` | 消息淡入和淡出各用 100 ms，中间停留 1000 ms。两项均可设为 0。 |
| `slider.vertical.animation_time` | 竖向选择器切换时滑块移动的时长，单位为 ms，默认 0。 |
| `button.animation_time`、`switch.animation_time`、`sidebar.animation_time`、`slider.animation_time` | 按钮渐变、开关与选择器滑动、侧栏展开/紧凑、滑块淡出的时长，单位为 ms。 |
| `button.rrect`、`switch.rrect`、`selector.rrect`、`slider.rrect`、`message.rrect` | 控件圆角半径，单位为 px。0 为直角，负值取短边的一半。输入框沿用按钮圆角。 |

每个切片文件都需要 `color` 和 `text` 两个非空数组，颜色写成 `0xRRGGBBAA` 整数。
`color` 依次保存主背景、次要背景、强调色、次强调色，分别用 `color.0` 至 `color.3` 读取。
分割线使用切片顶层的 `divider`，省略时沿用次要背景色。
迁移旧切片时，把原来第四项的分割线颜色移到 `divider`，并为第四项指定次强调色。
以下是浅色切片的示例，顶层键应写在 `[button]` 等表之前。

```toml
color = [0xEFF0F1FF, 0xFFFFFFFF, 0x3DAEE9FF, 0x2980B9FF]
divider = 0xD5D8DCFF
text = [0x232629FF, 0x4E5964FF, 0x232629FF]
```

通过 `theme_get_color("divider")` 读取侧栏、页面标题区和软件包卡片的分割线颜色。

`text` 依次保存标题、副标题、正文的颜色，缺少某一级时沿用最后一项。
切片可按下表设置控件颜色。

| 切片键 | 用途与缺省行为 |
| --- | --- |
| `message.background`、`message.text` | 消息背景和文字颜色。默认背景约 92% 不透明，淡入淡出时按比例调整透明度。 |
| `button.normal`、`button.highlight`、`button.confirm` | 按钮常态、悬停和触发时的底色。 |
| `button.border` | 按钮和输入框的常态边框。省略时按钮使用纯色填充，输入框用分割线颜色。 |
| `input.focus_border` | 输入框焦点边框。省略时沿用按钮悬停色。 |
| `checkbox.off`、`checkbox.on`、`checkbox.check` | 未选中时的空心描边、选中后的填充色和勾号颜色。 |
| `switch.off`、`switch.on` | 开关的关闭和打开轨道色。 |
| `selector.track`、`selector.selected` | 选择器的轨道和选中滑块颜色。省略时沿用对应的开关颜色。 |
| `sidebar.hover`、`sidebar.selected`、`sidebar.selected_text` | 主侧栏导航的悬停/选中背景和选中项文字颜色。省略时沿用按钮悬停色、选择器选中配色和白字。 |
| `sidebar.grip` | 分隔线的拖动把手颜色。省略时沿用副标题颜色。 |
| `slider.normal`、`slider.highlight` | 滚动滑块的常态和拖动颜色。 |

按钮底色、开关颜色和滚动滑块颜色省略时使用对应的内置配色。

调用方使用 `theme_get_color("button.normal")` 读取当前切片，使用
`theme_get_size("slider.width")` 和 `theme_get_time("slider.animation_time")` 读取共享设置。
文字仍通过 `theme_get_font()`、`theme_get_text_size()` 和 `theme_get_text_color()` 按级别读取。
主配置与各切片分别持有 confc 配置树和查找缓存。切换切片会使用目标切片的缓存，
加载失败时保留当前主题，成功重载时清理旧缓存和配置树。
旧版 `0.0.1` 主题仍可加载，沿用内联切片和原有的 `Bright`、`Dark` 系统配色名称。

### 临时消息

在 UI 线程调用 `sdlgui_message(text)` 或 `sdlgui_message_fmt(format,...)`。
后者使用 printf 格式。两者都向 stdout 输出消息，并将消息控件挂到根布局。
多条消息从窗口底部向上排列，显示期结束后自动释放。
运行 `make test-message` 可离屏验证消息绘制和模拟安装结果。

## 本地化

界面文字和日志的 msgid 统一使用英语，textdomain 为 `pacman-gui`。
`po/*.po` 由 `msgfmt` 编译到 `build/locale/<lang>/LC_MESSAGES/pacman-gui.mo`，
`make` 和 `make locale` 都会生成；没有安装 `msgfmt` 时跳过，界面回退英文。
仓库里的 `po/zh_CN.po` 只翻译界面文字，日志保持英文 msgid，方便对照源码排查。

运行时依次查找：

1. `<可执行文件目录>/locale`
2. `<可执行文件目录>/../locale`（开发时从 `build/` 回到仓库根）
3. `<可执行文件目录>/../Resources/locale`（macOS 应用包）
4. 编译时的 `SDLGUI_LOCALEDIR`（默认当前目录的 `locale`）

也可以用 `-DSDLGUI_LOCALEDIR=\"...\"` 指定其他目录。

`sdlgui_init()` 先把 locale 固定为 C，再加载主题：

- 内置主题（没有加载到 `config.toml`）保持英文；为了 UTF-8 输入光标，
  只在 `LC_CTYPE` 上回退到可用的 UTF-8 locale，`LC_MESSAGES` 仍是 C。
- 非内置主题：`theme_set()` 成功加载配置后才按环境 locale 启用完整的
  gettext，界面跟随系统语言。仓库自带 `po/zh_CN.po`，`LANG=zh_CN.UTF-8`
  时显示简体中文；其他语言可以按同样方式添加 `po/<lang>.po`。

macOS 默认没有 `libintl`。`src/sdlgui/src/sdlgui/sdlgui_i18n.h` 检测不到 `<libintl.h>` 时会把
`gettext` / `bindtextdomain` 换成空操作，界面回退英文；装了 Homebrew gettext 后
Makefile 会自动加 `-lintl` 和对应头文件路径。

## 加依赖：只需改 Makefile 一行

Linux（pkg-config 模块名）：

```make
PKGS := sdl3 sdl3-ttf sdl3-image fontconfig
```

macOS 不链 fontconfig，SDL3/SDL3_ttf/SDL3_image 从 Homebrew 前缀取；没有
pkg-config 时 Makefile 会直接链接 `-lSDL3 -lSDL3_ttf -lSDL3_image`。

GUI 里必然要显示文字，用 SDL3_ttf 渲染分数/包名列表的最小例子：

```c
#include <SDL3_ttf/SDL_ttf.h>

TTF_Init();
TTF_Font *font = TTF_OpenFont("/System/Library/Fonts/Menlo.ttc", 20);
SDL_Surface *surf = TTF_RenderText_Blended(font, "packages", 0, (SDL_Color){ 255, 255, 255, 255 });
SDL_Texture *tex  = SDL_CreateTextureFromSurface(renderer, surf);
SDL_FRect dst = { 20, 20, (float)surf->w, (float)surf->h };
SDL_RenderTexture(renderer, tex, NULL, &dst);
```

中文需要加载含中文字形的字体。macOS 可用
`/System/Library/Fonts/PingFang.ttc`，Linux 可用
`/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc`。

## Android

Android 目标的编译入口是 `make android`（`tools/build_android.sh`），源文件与桌面相同，
额外做四件事：

- **按 dp 布局**：SDLGUI 在 Android 上把窗口像素尺寸除以屏幕密度作为逻辑尺寸，
  字体按密度栅格化，所以 `assets/default/config.toml` 里的 pt/px 数值在手机和桌面上
  观感一致；窗口最小尺寸由系统管理，`sdlgui_set_min_window_size()` 在 Android 上不生效。
- **事件坐标**：触摸/鼠标事件在入队前换算成逻辑坐标；单指上下拖动由 SDLGUI 滚动
  手指下的列表或整页，点击仍走合成的鼠标事件。输入框获得焦点时调用 SDL_StartTextInput
  弹出软键盘。
- **系统字体**：Android 没有 fontconfig，SDLGUI 的 Android 字体后端从 `/system/fonts`
  选字体；主题里的 `sans-serif` 会解析到 Noto Sans CJK 的简体中文 face。
- **assets 解压**：APK 里的 assets 只能通过 SDL_IOFromFile 读取，而 CDS 的 `confc_load`
  用 fopen。构建时 `tools/gen_android_assets.py` 把 `assets/` 的文件清单生成
  `build/android/pacman_assets.c`，`src/main.c` 启动时调用
  `sdlgui_prepare_assets("assets", pacman_android_assets)` 解压到应用内部存储，
  再把 `SDLGUI_THEME_PATH` 和窗口图标指向解压后的绝对路径。

Android 上没有任何包管理器后端，`pacman_init_all()` 返回 0，界面只用于验证布局/主题/输入。
APK 默认使用 x86_64（模拟器），真机用 `make android ABI=arm64-v8a`；签名使用
`build/android-deps/debug.keystore` 里的调试密钥，仅用于开发。

## 后端扩展

平台/包管理器差异都收在独立后端模块里，布局和绘制层不直接引用 `alpm_*` 或
`brew` 命令：

- `src/pacman_alpm.c`：Linux 用 libalpm 读取本地数据库；
- `src/pacman_homebrew.c`：调用 `brew` 命令行读取 formula/cask。

后续接入安装、删除、更新或后台事务时，建议放到独立线程，通过队列或
`SDL_Event` 回传给主循环，避免阻塞渲染。
