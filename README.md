# pacman-gui

pacman-gui 是用 C99 和 SDL3 编写的图形化软件包管理器。它以 Arch Linux 的 pacman 和 AUR 为主，也能在同一个窗口里查看和管理其他来源的软件包。

当前版本 **v0.0.5**。

## 功能

1. **探索**　输入关键词搜索软件包。不同来源的结果分批显示，点击支持详情的卡片可以查看版本、许可证、依赖和上游链接。
2. **已安装**　按名称搜索，用侧栏同时筛选软件来源和安装原因。显式安装的包和依赖包都可以查看。卡片只显示当前后端提供的操作。
3. **软件包**　按包管理器显示“更新源”和“更新所有软件包”。操作在后台执行，结束后自动刷新列表。AUR 单独提供批量更新。
   点击 pacman 卡片左侧进入设置，默认打开“镜像源”。每个仓库引用的文件各有一张表，多个仓库共用的文件只显示一次。在“仓库”页填写绝对路径可添加文件引用，填写网址可直接指定服务器。切回“镜像源”就能编辑新引用的文件。添加镜像行时，配置项留空会自动使用 `Server`。
   点击“保存”只写入当前页的修改。新文件要在已有目录中添加内容并保存后才会创建。已有文件写入前会备份到 `~/.config/pacman-gui/backup/pacman/`。重写 `/etc/pacman.conf` 时不会保留注释。保存需要 Python 3，写入系统目录时通过 pkexec 请求授权。
4. **信息**　查看应用版本、许可证、作者和项目地址。
5. **界面**　支持简体中文翻译、系统亮暗配色和可收起的侧栏。窗口从宽屏切换到窄屏时自动收起一次，之后仍可手动展开。Android 上由 SDLGUI 处理点按、滚动和文本输入。

安装、更新和重新安装中的包会临时固定在“已安装”页的搜索框下方。删除操作在原卡片显示进度，更新软件源和批量升级在对应管理器卡片显示进度。百分比表示后端当前阶段的进度。没有百分比或达到 100% 后仍在处理时，进度条显示滚动条纹。

## 安装及使用

在 [Releases](https://github.com/lupupulu/pacman-gui/releases/latest) 下载对应安装包。Windows x64 运行 MSI 后从开始菜单启动。Android arm64-v8a 从 v0.0.4 升级时需先卸载旧版，卸载会清除应用数据。

### Arch Linux 软件包

已有本地软件包时，在文件所在目录安装。安装后从应用菜单打开 **pacman-gui**，或在终端运行 `pacman-gui`。请用普通用户启动程序。

```sh
sudo pacman -U ./pacman-gui-0.0.5-1-x86_64.pkg.tar.zst
```

也可以用仓库中的 [PKGBUILD](packaging/arch/PKGBUILD) 构建。它从 Git 获取当前发行标签及固定版本的依赖，运行测试并打包。用普通用户执行下列命令。

```sh
sudo pacman -S --needed base-devel git
git clone https://github.com/lupupulu/pacman-gui.git
cd pacman-gui/packaging/arch
makepkg -si
```

通过 pacman 安装的版本使用 `sudo pacman -R pacman-gui` 卸载。

### 编译

在 Arch Linux 上准备依赖，然后在项目根目录执行：

```sh
sudo pacman -S --needed base-devel git curl json-c python gettext sdl3 sdl3_ttf sdl3_image fontconfig
make
./build/pacman-gui
```

构建使用 [CDS v0.5.1](https://github.com/lupupulu/CDS/tree/v0.5.1) 和 [SDLGUI v0.0.4](https://github.com/lupupulu/sdlgui/tree/v0.0.4)。首次构建优先在同级的 `../CDS` 和 `../sdlgui` 查找指定版本，找不到仓库时从 GitHub 克隆。也可以通过 `CDS_REPO` 和 `SDLGUI_REPO` 指定来源。依赖副本放在 `src/CDS/` 和 `src/sdlgui/`，指定版本已缓存时可离线构建。

| 命令 | 用途 |
| --- | --- |
| `make` 或 `make BUILD=RELEASE` | 默认发布构建，使用 `-s -O2 -flto` |
| `make BUILD=DEBUG` | 使用 `-g`，优先读取开发目录中的主题 |
| `make run` | 编译并运行 |
| `make LTO=0` | 关闭链接时优化 |
| `make debug` | 启用 ASan 和 UBSan |
| `make test` | 在 Linux 上用模拟命令测试后端和 AUR 助手 |
| `make compdb` | 生成 `compile_commands.json` |
| `make clean` | 清理构建产物 |

### 从源码安装

Linux 下 `make install` 默认安装到 `/usr/local`，包含程序、桌面入口、图标、主题和翻译。翻译由 gettext 的 `msgfmt` 生成，缺少工具且没有已编译翻译时，安装会在写入文件前停止。安装和卸载使用同一个 `PREFIX`。例如安装到当前用户的目录：

```sh
make PREFIX="$HOME/.local" install
```

请确保 `$HOME/.local/bin` 位于桌面会话的 `PATH` 中。卸载时执行 `make PREFIX="$HOME/.local" uninstall`。打包时可用 `make PREFIX=/usr DESTDIR="$PWD/build/stage" install` 将文件写入暂存目录。

## 软件来源

| 来源 | 支持的操作 |
| --- | --- |
| pacman | 查看、搜索、安装、重装、更新和删除。更新源执行 `pacman -Sy`，完整升级执行 `pacman -Syu` |
| AUR | 搜索、查看构建信息、安装、更新和删除。批量更新时按 PackageBase 合并分包 |
| Flatpak | 区分用户与系统范围、仓库、架构和分支，支持安装、更新、卸载及刷新 AppStream |
| Homebrew | 搜索和管理 formula、cask，支持 `brew update` 和 `brew upgrade` |
| Wine、Waydroid | 在 Linux 上只读查看应用，Wine 使用 `WINEPREFIX` 或 `~/.wine` |
| WinGet、MSYS2、Windows 注册表 | 分别列出应用或软件包，WinGet 支持单包管理，WinGet 和 MSYS2 支持更新源和批量升级 |
| Android | 查看有启动入口的应用，将搜索和更新交给应用商店，卸载交给系统确认 |

**Arch Linux 用户请注意**，单独同步数据库后，请先完整升级系统再安装其他软件包。pacman 的完整升级不包含 AUR。包操作需要授权时会调用系统认证代理。

### 后端设置

进入“软件包”，点击对应管理器卡片的左侧。保存后，下一次操作会读取 `~/.config/pacman-gui/` 下的配置。

| 文件 | 设置 |
| --- | --- |
| `aur.ini` | 查询和 PKGBUILD 的 HTTPS 基础地址、Git 克隆基础地址、查询超时秒数 |
| `flatpak.ini` | 首次添加 Flathub 时使用的仓库配置地址、搜索范围、批量更新范围。已有仓库的地址保持原样 |
| `homebrew.ini` | 传给 brew 的环境变量。可在表格中添加行，清空值或删除行可取消覆盖 |

Homebrew 配置示例，文件权限为 `0600`。变量只对本应用启动的 brew 子进程生效，值按字面传入，不展开 shell 表达式。

```ini
[environment]
HOMEBREW_NO_AUTO_UPDATE=1
HOMEBREW_NO_ANALYTICS=1
```

### AUR 助手

AUR 后端使用 C99 和 json-c，安装和更新需要 curl、Git、base-devel、Polkit 和桌面认证代理。助手读取 `pacman -Qm`，跳过 AUR 未收录或没有新版的外部包。每个包基只审核和构建一次，仅安装符合更新条件的分包。取消或失败会停止队列，已完成的安装会保留。

每次安装都重新下载源文件。构建目录为 `~/.cache/pacman-gui/包名/`，批量更新同一包基的分包时使用首个目标的目录。重新安装时，只有提交、脚本、`.SRCINFO` 和产物校验都匹配才复用缓存。请勿在构建目录中存放个人文件，重新构建时会替换整个目录。

点击取消、按 Esc 或关闭窗口都会终止本次安装。审核窗口支持滚动、选择和复制。请在审核窗口检查 `PKGBUILD` 和 `.SRCINFO`。依赖齐全时只在安装成品时请求授权。缺少官方依赖时，还需先授权安装依赖。构建脚本使用当前账户执行，安装钩子可能以 root 身份运行。只确认可信来源。缺少的纯 AUR 依赖需要先单独审核并安装。

## 兼容性

- **Linux**　主要开发环境为 Arch Linux。运行时检测可用的后端。启用 Homebrew 的构建会检查 `HOMEBREW_PREFIX`、常见安装目录和 `PATH`，包括 `/home/linuxbrew/.linuxbrew`。
- **macOS**　运行 `brew install git sdl3 sdl3_ttf sdl3_image pkgconf python gettext librsvg` 后执行 `make app`，生成 `build/pacman-gui.app`。
- **Windows x64**　在 Linux 上使用 MinGW-w64 执行 `bash tools/build-windows.sh`，安装 msitools 后可用 `make msi` 生成 MSI 安装包。直接运行时保留整个 `windows/app/` 目录。WinGet 需要启用应用执行别名。MSYS2 默认检测 `C:\msys64`，自定义安装位置可设置 `MSYS2_ROOT`。本机构建见 [Windows 构建说明](tools/win32/README.md)。
- **Android（实验性）**　安装 JDK、Android SDK、NDK、`rsvg-convert`（librsvg）和 `msgfmt`（gettext）后，执行 `make android` 生成 x86_64 模拟器版本，或执行 `make android ABI=arm64-v8a` 生成 ARM64 版本。APK 位于 `build/android/`。详见[打包工具说明](tools/README.md)。

## 主题与翻译

默认主题来自 SDLGUI 依赖的 [assets/default](https://github.com/lupupulu/sdlgui/tree/v0.0.4/assets/default)，由同目录的 [theme.toml](https://github.com/lupupulu/sdlgui/tree/v0.0.4/assets/theme.toml) 选择。Linux 下主题安装到 `PREFIX/share/sdlgui`；仅 DEBUG 优先查找可执行文件相对的 `assets`、`../assets` 和 `themes`。RELEASE 先查用户目录（`~/.local/share/sdlgui`、`~/.config/sdlgui`），再查系统目录（`/etc/sdlgui`、`PREFIX/share/sdlgui`、`/usr/share/sdlgui`）。设置 `SDLGUI_THEME_PATH` 可覆盖搜索路径。Linux 和 macOS 使用冒号分隔路径，Windows 使用分号。安装 gettext 后执行 `make locale` 可重新生成简体中文翻译。Linux 下 DEBUG 优先查找相对可执行文件的 `locale`、`../locale` 和 `../Resources/locale`，再查用户和系统翻译目录。RELEASE 只查用户和系统翻译目录。

## 许可证

本项目和 SDLGUI 使用 [LGPL-3.0-or-later](LICENSE)，CDS 使用 MIT 许可证。

## 反馈与贡献

请通过 [GitHub Issues](https://github.com/lupupulu/pacman-gui/issues) 提交问题，附上系统、软件来源、程序版本和复现步骤。涉及界面时请注明窗口大小或设备型号。

开发前请阅读 [开发说明](DEVELOPMENT.md) 和 [项目约定](AGENTS.md)。提交前请验证默认构建、运行相关测试及 `git diff --check`。修改后端时请说明影响的包管理器和已验证的操作。
