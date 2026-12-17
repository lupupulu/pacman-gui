# pacman-gui

pacman-gui 是一个使用 C99 和 SDL3 编写的 Arch Linux 包管理器图形界面，当前版本 **v0.0.2**。

## 功能

- **包管理**
  - 通过 libalpm 读取本地已安装包，已安装页可按包名搜索显式安装和作为依赖安装的包。
  - 通过 `pacman -Ss` 搜索官方同步仓库；Homebrew 环境下也会搜索 formula/cask。
  - Linux 上检测到 `flatpak` 时，可搜索、安装、更新和卸载应用。卡片标明用户级或系统级范围、仓库、架构和分支。搜索优先使用本地仓库缓存。
  - 在“已安装”页按来源选择 `wine` 或 `waydroid`，可只读查看 Wine 卸载注册表中的程序和 Waydroid 包名。Wine 使用 `WINEPREFIX`，默认读取 `~/.wine`。Waydroid 包含 Android 系统组件，无法读取包清单时仅展示导出的桌面入口。
  - 点击 Flathub 卡片查看开发者、许可、说明、版本和体积。`Install` 安装到系统，`Install for 用户名` 仅安装到当前账户。若目标范围缺少 Flathub，会先询问是否添加。
  - 通过 AUR RPC 搜索和批量检查更新，点击卡片可以查看维护者、投票、依赖和上游地址。每次安装、重装或更新前，审核窗口都会显示完整 PKGBUILD 和 .SRCINFO。只有勾选信任并确认后才会开始构建。
  - 官方包由 `pacman -Qu` 检查更新，AUR 版本使用 libalpm 比较。
  - 包卡片显示来源包管理器：alpm 的官方包显示 `pacman`，AUR/`pacman -Qm`
    标记的外部包显示 `aur`；Homebrew 等后端显示自己的名字。
  - 对官方/非 AUR 包提供安装、更新、重装和删除；AUR 助手只构建能从 AUR 查到的包。
  - 内核、显卡/图形驱动、glibc/systemd 等关键包在安装、重装、更新或删除前
    需要二次确认：按钮先变成 `警告 + 原操作`，再点一次才会执行。
  - 包操作在后台线程执行，完成后重新枚举注册表并刷新 packages/installed 卡片。
  - 搜索、已安装列表和包操作的线程/注册表生命周期已做隔离。
- **界面**
  - SDL3 + SDL3_ttf + SDL3_image，支持 Linux、macOS 与 Android，图标直接加载 SVG。
  - 左侧导航即时切换探索、已安装和设置页。点击侧栏顶部按钮可收起或展开；窗口较窄时展开的侧栏会占满页面，收起后恢复内容。
  - 探索与已安装页共用侧栏的来源和安装原因复选框。同组可多选，两组条件同时生效，也可叠加搜索词。勾选“全部”会选中本组所有项，取消则清空本组。逐项勾选也会同步更新全选状态。
  - packages 和 installed 页各有防抖搜索框；搜索结果按相关性排序，
    每个后端/子批次完成就先显示，不必等所有管理器结束；探索页显示符合筛选条件、
    相关性最高的 300 条，避免一次创建上千张卡片造成输入卡顿。
  - 已安装列表同样按后端分批加载，先完成的包管理器先出卡片；列表分帧创建卡片，
    避免一次性卡住 UI。
  - 自带 Breeze 风格的 `default` 主题，支持跟随系统切换浅色和深色配色。可通过 TOML 配置字体、图标、控件尺寸和动画。
  - 非内置主题下界面跟随系统语言；仓库自带简体中文翻译（需要 gettext）。
  - macOS 可打包成 `.app`。
  - Android 上按 dp 布局，单指拖动滚动列表，输入框自动弹出软键盘；横竖屏会自动重排（竖屏收起侧栏为图标栏）。

详细实现说明见 [DEVELOPMENT.md](DEVELOPMENT.md)。

## 安装

### 依赖

首次构建优先从同级 `../sdlgui` 的 `v0.0.3` 标签同步到 `src/sdlgui/`，
没有同级仓库时从 [SDLGUI](https://github.com/lupupulu/sdlgui) 克隆该标签；
拉取失败时停止构建。也可用 `SDLGUI_REPO` 指定其他 Git 地址或本地路径。

Arch Linux：

```sh
sudo pacman -S --needed base-devel git sdl3 sdl3_ttf sdl3_image fontconfig pacman pkgconf python
```

可选依赖包括本地化工具 `gettext` 和图形确认窗口 `zenity`。AUR 安装需要 Python 3、Git、base-devel、zenity、polkit 及桌面认证代理。构建使用当前账户执行第三方代码，安装包的钩子可能以 root 运行。请检查脚本和来源，只确认信任的包。缺少的官方依赖由 makepkg 处理，纯 AUR 依赖需要先分别审核和安装。

macOS：

```sh
brew install git sdl3 sdl3_ttf sdl3_image pkgconf python gettext librsvg
```

macOS 不需要 fontconfig；没有 `pkgconf` 时 Makefile 会回退到 Homebrew 前缀下的 include/lib。libalpm 后端只在能读取 `/var/lib/pacman/local` 时启用，Homebrew 后端只在找到 `brew` 时启用。

### Windows x64

在 Arch Linux 上使用 MinGW-w64 交叉编译，准备好项目的资源生成工具，以及
`mingw-w64-gcc`、`mingw-w64-winpthreads`、`noto-fonts`、`curl` 和 `wine`。

```sh
./tools/build-windows.sh
wine windows/app/pacman-gui.exe
```

脚本下载并校验 SDL3、SDL3_image 和 SDL3_ttf 的 MinGW 开发包，解压到
`windows/x86_64-w64-mingw32/`。运行时请保留整个 `windows/app/` 目录，
其中包含 DLL、主题、图标和备用字体。Windows 的 `SDLGUI_THEME_PATH` 使用分号分隔路径。
Windows 的“已安装”页面可按来源分别查看 Windows 注册表卸载项、WinGet 和 MSYS2，同一应用可能出现在多个来源。WinGet 需要启用应用执行别名，截断的 ID 会跳过。没有 WinGet 时仍可通过 Microsoft Store 搜索应用，并从系统设置卸载。MSYS2 默认检测 `C:\msys64`，其他位置请将 `MSYS2_ROOT` 设为包含 `usr\bin\pacman.exe` 的安装根目录。

### 软件包维护

“软件包”页面仅显示可用的更新操作。pacman 和 MSYS2 分别执行 `-Sy`、`-Syu`，不包含 AUR。单独同步后请先完整升级再安装软件包。AUR 卡片单独提供“更新所有软件包”，按 `pacman -Qm` 和 AUR RPC 版本筛选，跳过未收录或没有新版的外部包。每个包基（PackageBase）只审核、构建一次，取消或失败会停止后续更新，已完成的安装会保留。Homebrew 执行 `brew update` 或先同步再执行 `brew upgrade`。Flatpak 可刷新 AppStream 数据或更新应用及运行时。WinGet 可刷新源或先刷新再执行 `winget upgrade --all`。操作结束后自动重新读取已安装列表。

需要在 Windows 本机用 MinGW-w64 或 MSVC 构建时，见
[tools/win32/README.md](tools/win32/README.md)：脚本会从可执行文件旁边的
`assets/` 加载主题和图标，`windows/app/` 与 `windows/app-msvc/` 都是自包含的运行目录。

### Android（实验性）

在 Arch Linux 上用 Android SDK 构建 APK，不需要 Gradle 工程：

```sh
make android                 # build/android/pacman-gui-x86_64.apk（模拟器）
make android ABI=arm64-v8a   # 真机
adb install -r build/android/pacman-gui-x86_64.apk
```

需要 `ANDROID_SDK_ROOT`（内含 ndk、build-tools、platforms）和网络：首次构建下载
SDL3/SDL3_ttf/SDL3_image 的 Android 预编译包到 `build/android-deps/`，之后可离线。
详细说明见 [tools/README.md](tools/README.md) 的 `build_android.sh` 一节。

Android 通过 PackageManager 枚举有启动入口的应用。搜索后点击安装会将关键字交给应用商店，更新打开对应商品页，删除交给系统确认。返回应用时会刷新列表。没有商店时会尝试打开 Google Play 网页。

### 构建与运行

```sh
git clone https://github.com/lupupulu/pacman-gui.git
cd pacman-gui
make
./build/pacman-gui
```

首次 `make` 优先从同级的 `../CDS` 克隆 CDS `v0.4.1` 到 `src/CDS/`，本地没有仓库时
使用 <https://github.com/lupupulu/CDS.git>。可用 `CDS_REPO` 指定来源。已获取标签后支持离线构建。

常用命令：

```sh
make run                 # 编译并运行
make debug               # ASan/UBSan 调试版本
make                     # 默认使用 -O2 和 LTO
make LTO=0               # 关闭链接时优化
make OPT=-O3             # 使用 -O3 和 LTO
make test                # 包管理器后端测试
make locale              # 只编译 po/*.po 翻译
make app                 # macOS 应用包
make clean
```

安装/更新/删除官方包需要 root 权限；应用优先通过 `pkexec` 调用 polkit，没有 pkexec 时回退到 `sudo -n`。

更完整的编译选项、VS Code/clangd 配置和主题说明见 [DEVELOPMENT.md](DEVELOPMENT.md)。

## 许可

pacman-gui 使用 **GNU Lesser General Public License, version 3 or later**（`LGPL-3.0-or-later`）。

- 完整许可证文本：[LICENSE](LICENSE)
- `src/` 下原创源文件带有 `SPDX-License-Identifier: LGPL-3.0-or-later` 声明。
- `src/CDS/` 是构建时从上游克隆的第三方组件，按其自带的 [LICENSE](src/CDS/LICENSE) 授权，不适用本项目的 LGPL 声明。
- 除非另有说明，提交到本项目的贡献默认按 `LGPL-3.0-or-later` 授权。

## 贡献

1. Fork 本项目，从 `dev` 创建分支。
2. 遵循 [AGENTS.md](AGENTS.md) 中的 C 代码风格和布局/所有权约定。
3. 至少验证：

   ```sh
   make
   make test
   make debug          # 涉及内存/生命周期时
   git diff --check
   ```

4. 提交前说明改动目的、影响范围和验证方式，然后发起 Pull Request。

详细架构、控件 API、主题和后端扩展方式见 [DEVELOPMENT.md](DEVELOPMENT.md)。
