# Windows 本机构建

在 Windows 上直接用 **MinGW-w64** 或 **MSVC** 编译 pacman-gui 的脚本和兼容层。
交叉编译（在 Linux 上产出 Windows 版）仍然用 `tools/build-windows.sh`。

## 目录

| 路径 | 说明 |
| --- | --- |
| `build-mingw.bat` | 用 MSYS2 mingw64 的 gcc 编译，输出 `windows/app/pacman-gui-mingw.exe` |
| `build-msvc.bat` | 用 Visual Studio Build Tools 的 cl 编译，输出 `windows/app-msvc/pacman-gui-msvc.exe` |
| `extract-sdl.bat` | 下载 SDL3 / SDL3_image / SDL3_ttf 的 VC 开发包到 `windows/sdl3vc` |
| `compat/` | MSVC 专用垫片：pthread、unistd、`__attribute__`/`__SIZE_TYPE__` 屏蔽 |
| `compat-shared/` | 两个工具链共用：pwd、termios、poll、mode_t、wcwidth |

## 依赖

- 安装 Git for Windows。两个构建脚本都会先同步 SDLGUI 的 `v0.0.4` 标签到 `src/sdlgui/`，可通过环境变量 `SDLGUI_REPO` 指定 Git 来源。
- 先在项目根目录用 Git Bash 执行 `sh tools/prepare_cds.sh src/CDS https://github.com/lupupulu/CDS.git v0.5.1`，也可用本地 CDS 仓库路径替换 URL。

- **MinGW**：MSYS2，安装 `mingw-w64-x86_64-gcc`，把 `C:\msys64\mingw64\bin` 加进 PATH；
  SDL3 的 MinGW 开发包按 `tools/build-windows.sh` 的方式解压到 `windows/x86_64-w64-mingw32`
- **MSVC**：Visual Studio Build Tools（C++ 工作负载），先运行 `extract-sdl.bat` 准备 VC 开发包
- 生成 `build/pacman_pixel_font.c`、`build/lost_icon.c` 需要 Python；脚本在文件缺失时会自动调用

## 用法

```bat
REM MinGW
tools\win32\build-mingw.bat

REM MSVC
tools\win32\extract-sdl.bat
tools\win32\build-msvc.bat
```

产物目录里已经带好 DLL 和合并后的 `assets/`（应用图标及 SDLGUI 默认主题/字体），可以直接双击运行，也可以从 cmd 启动。

## 说明

- 项目源码默认面向 POSIX。`compat/` 与 `compat-shared/` 提供 Windows 缺失的
  `pthread`、`pwd`、`termios`、`poll`、`mode_t`、`wcwidth` 等；`build-*.bat`
  通过 `-I`/`/I` 与强制包含把它们加进来，源码本身不需要平台条件编译。
- MinGW 下会定义 `SDLGUI_NO_GETTEXT`：头文件里的 `libintl.h` 会被找到，但没有链接
  gettext 运行库，界面按英文 msgid 显示。
- 主题/图标从可执行文件旁边的 `assets/` 加载；SDLGUI 的主题搜索路径在 Windows 上用
  `;` 分隔，`confc_find_path()` 会正确处理盘符里的冒号。

## 在 Linux 上构建 x64 MSI

安装 MinGW-w64、Python 3、msitools（提供 wixl）、Noto 字体以及项目的构建依赖，执行
`make BUILD=RELEASE msi`。脚本在独立的临时目录交叉编译并打包程序、DLL、字体、主题和许可证，
输出 `windows/pacman-gui-<版本>-x64.msi`，版本取自根目录的 `VERSION`。
安装需要管理员权限，默认安装到 64 位 Program Files 下，并创建开始菜单快捷方式。
后续升级应保留 `build_msi.py` 中的 UpgradeCode。生成的 MSI 未做 Authenticode 签名。
