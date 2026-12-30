# ============================================================
#  pacman-gui Makefile
#    make        默认 RELEASE，使用 -s -O2 -flto
#    make BUILD=DEBUG  使用 -g 和开发资源路径
#    make run    编译并运行
#    make debug  带 ASan/UBSan 与调试信息编译
#    make app    （macOS）生成 build/pacman-gui.app
#    make compdb 生成 compile_commands.json（VS Code / clangd 用）
#    make test  运行包管理器后端测试
#    make LTO=0  关闭链接时优化
#    make clean  清理构建产物
#    make font   重新生成 build/pacman_pixel_font.c
# ============================================================

PREFIX ?= /usr/local
TARGET  := build/pacman-gui
SRCDIR  := src
CDS_DIR := $(SRCDIR)/CDS
CDS_REPO ?= $(if $(wildcard ../CDS/.git),$(abspath ../CDS),https://github.com/lupupulu/CDS.git)
CDS_TAG := v0.5.1
CDS_SRC := $(CDS_DIR)/cds.c
SDLGUI_DEP_DIR := $(SRCDIR)/sdlgui
export SDLGUI_REPO ?= $(if $(wildcard ../sdlgui/.git),$(abspath ../sdlgui),https://github.com/lupupulu/sdlgui.git)
SDLGUI_REF := 4da33ad1328085a0a6854b5e4d21332cbaa3fd27
SDLGUI_SRC := $(SDLGUI_DEP_DIR)/src
SDLGUI_ASSETS := $(SDLGUI_DEP_DIR)/assets
APP_ASSETS_DIR := build/assets
APP_ASSETS_STAMP := $(APP_ASSETS_DIR)/.stamp
APP_ASSETS := assets/icon.svg
# 在展开源码列表前同步依赖。提交变化时让 make 重读规则，首次克隆及
# 增删源文件都能在同一次并行构建中生效。清理、翻译和 lost 图标生成不需要联网。
.DEFAULT_GOAL := all
.PHONY: prepare-sdlgui
prepare-sdlgui:
	@sh tools/prepare_sdlgui.sh "$(SDLGUI_DEP_DIR)" "$(SDLGUI_REF)"

SDLGUI_REV_FILE := build/sdlgui.mk
ifeq ($(MAKE_RESTARTS),)
SDLGUI_SKIP := uninstall clean debug compdb locale prepare-cds prepare-sdlgui msi android apk \
               build/lost_icon.c
ifneq ($(filter-out $(SDLGUI_SKIP),$(or $(MAKECMDGOALS),all)),)
$(SDLGUI_REV_FILE): prepare-sdlgui
	@mkdir -p $(@D)
	@rev=$$(git -C "$(SDLGUI_DEP_DIR)" rev-parse HEAD) && \
	printf 'SDLGUI_REV := %s\n' "$$rev" > $@.tmp && \
	if [ -n "$(SDLGUI_OBJS)" ] && cmp -s $@.tmp $@; then \
		rm -f $@.tmp; \
	else \
		mv $@.tmp $@; \
	fi
include $(SDLGUI_REV_FILE)
endif
endif

SDLGUI_OBJS := $(patsubst $(SDLGUI_SRC)/%.c,build/obj/sdlgui/%.o,$(wildcard $(SDLGUI_SRC)/*.c))
SRCS := $(wildcard $(SRCDIR)/*.c) $(CDS_SRC)

# 嵌入字体：构建时把 SDLGUI 的 TTF 转成 build/pacman_pixel_font.c，
# 再和 src/*.c 一起编译链接。生成物全部留在 build/ 下，make clean 会清掉。
FONT_TTF := $(SDLGUI_ASSETS)/PacmanPixel-ASCII.ttf
FONT_C   := build/pacman_pixel_font.c
FONT_SYM := pacman_pixel_ttf
FONT_OBJ := build/obj/pacman_pixel_font.o

# 内置图标：只把 lost 图标嵌入可执行文件；主题图标由 SDL3_image 直接加载 SVG。
LOST_ICON_GENERATOR := tools/gen_lost_icon.py
LOST_ICON_C         := build/lost_icon.c
LOST_ICON_OBJ       := build/obj/lost_icon.o
LOST_ICON_STAMP     := build/.lost-icon-checked

CC       ?= cc
PKGCONF  ?= pkg-config
PYTHON   ?= python3
MSGFMT   ?= msgfmt

# 翻译目录：po/*.po 编译成 build/locale/<lang>/LC_MESSAGES/pacman-gui.mo。
# 普通开发构建允许缺少 gettext；安装时必须提供全部翻译，避免静默漏装。
PO_FILES := $(wildcard po/*.po)
INSTALL_MOS := $(patsubst po/%.po,build/locale/%/LC_MESSAGES/pacman-gui.mo,$(PO_FILES))
HAVE_MSGFMT := $(shell command -v $(MSGFMT) >/dev/null 2>&1 && echo 1)
ifeq ($(HAVE_MSGFMT),1)
LOCALE_MOS := $(INSTALL_MOS)
else
LOCALE_MOS :=
endif

UNAME_S := $(shell uname -s)
HAVE_PKGCONFIG := $(shell command -v $(PKGCONF) >/dev/null 2>&1 && echo 1)
HAVE_LIBALPM := 0
ifeq ($(HAVE_PKGCONFIG),1)
  ifeq ($(shell $(PKGCONF) --exists libalpm && echo 1),1)
    HAVE_LIBALPM := 1
  endif
endif

# Homebrew 后端：构建时看 PATH 和常见安装前缀里有没有 brew。
# 打包/交叉编译时可以用 make HAVE_HOMEBREW=0 或 1 覆盖这个判断。
HOMEBREW_BIN := $(shell command -v brew 2>/dev/null)
ifeq ($(HOMEBREW_BIN),)
  HOMEBREW_PREFIX_BIN := $(if $(HOMEBREW_PREFIX),$(HOMEBREW_PREFIX)/bin/brew)
  HOMEBREW_BIN := $(firstword $(wildcard $(HOMEBREW_PREFIX_BIN) \
      /opt/homebrew/bin/brew /usr/local/bin/brew \
      /home/linuxbrew/.linuxbrew/bin/brew))
endif
HAVE_HOMEBREW := $(if $(HOMEBREW_BIN),1,0)

# 平台后端的编译期选择：
# - 检测到依赖/命令时在 CFLAGS 里定义 HAVE_* 宏，pacman.c 用 #ifdef 注册；
# - 未启用的后端实现源文件不参与编译。
SRCS := $(filter-out $(SRCDIR)/pacman_alpm.c $(SRCDIR)/pacman_aur.c $(SRCDIR)/pacman_homebrew.c,$(SRCS))
ifeq ($(HAVE_LIBALPM),1)
  SRCS += $(SRCDIR)/pacman_alpm.c $(SRCDIR)/pacman_aur.c
endif
ifeq ($(HAVE_HOMEBREW),1)
  SRCS += $(SRCDIR)/pacman_homebrew.c
endif

OBJS    := $(patsubst $(SRCDIR)/%.c,build/obj/%.o,$(SRCS)) $(SDLGUI_OBJS) $(FONT_OBJ) $(LOST_ICON_OBJ)
DEPS    := $(OBJS:.o=.d)

# Homebrew 前缀：PATH 里没有 brew 时退回常见安装位置
BREW_PREFIX ?= $(shell brew --prefix 2>/dev/null || (test -d /opt/homebrew && echo /opt/homebrew || echo /usr/local))

BUILD ?= RELEASE
SANITIZE ?= 0
ifneq ($(filter DEBUG debug,$(BUILD)),)
MODE := DEBUG
OPT ?=
LTO ?= 0
CFLAGS += -g
$(TARGET): $(APP_ASSETS_STAMP)
else ifneq ($(filter RELEASE release,$(BUILD)),)
MODE := RELEASE
OPT ?= -O2
LTO ?= 1
LDFLAGS += -s
else
$(error BUILD must be DEBUG or RELEASE)
endif

CFLAGS += -std=c99 -Wall -Wextra -Wshadow -D$(MODE) $(OPT) -MMD -MP -I$(SRCDIR) -I$(SDLGUI_SRC)
ifeq ($(UNAME_S),Linux)
  CFLAGS += -DPACMAN_GUI_ICON='"$(PREFIX)/share/icons/hicolor/scalable/apps/pacman-gui.svg"'
  # 常规安装使用 SDLGUI 自带的搜索路径。自定义前缀额外加入应用和公共资源目录。
  APP_DIR := $${SDLGUI_APP_NAME}
  ifneq ($(PREFIX),/usr)
    THEME_PATH := ~/.local/share/sdlgui:~/.config/sdlgui:~/.config/$(APP_DIR)/theme:~/.local/share/$(APP_DIR)/theme:/etc/sdlgui:$(PREFIX)/share/sdlgui:/usr/share/sdlgui:/etc/$(APP_DIR)/theme:$(PREFIX)/share/$(APP_DIR)/theme:/usr/share/$(APP_DIR)/theme
    CFLAGS += -DSDLGUI_THEME_PATH='"$(THEME_PATH)"'
  endif
  ifeq ($(filter /usr /usr/local,$(PREFIX)),)
    LOCALE_PATH := ~/.local/share/$(APP_DIR)/locale:~/.local/share/locale:$(PREFIX)/share/$(APP_DIR)/locale:$(PREFIX)/share/locale:/usr/local/share/$(APP_DIR)/locale:/usr/local/share/locale:/usr/share/$(APP_DIR)/locale:/usr/share/locale
    ifeq ($(MODE),DEBUG)
      LOCALE_PATH := locale:../locale:../Resources/locale:$(LOCALE_PATH)
    endif
    CFLAGS += -DSDLGUI_GETTEXT_PATH='"$(LOCALE_PATH)"'
  endif
endif
ifeq ($(LTO),1)
  CFLAGS += -flto
  LDFLAGS += $(OPT) -flto
endif

# 切换选项后重编译对象，不在解析 Makefile 时删除构建目录。
BUILD_FLAGS := $(SDLGUI_SRC)|$(CDS_TAG)|$(CC)|$(OPT)|$(LTO)|$(MODE)|$(SANITIZE)|$(HAVE_LIBALPM)|$(HAVE_HOMEBREW)|$(PREFIX)
BUILD_FLAGS_FILE := build/.build-flags
.PHONY: FORCE
$(BUILD_FLAGS_FILE): FORCE
	@mkdir -p $(@D)
	@printf '%s\n' '$(BUILD_FLAGS)' > $@.tmp
	@if cmp -s $@.tmp $@; then $(RM) $@.tmp; else mv $@.tmp $@; fi

$(OBJS): $(BUILD_FLAGS_FILE)

ifeq ($(UNAME_S),Darwin)
  # macOS 用系统 CoreText 解析字体，不依赖 fontconfig
  CFLAGS += -DSDLGUI_USE_CORETEXT=1
  # src/CDS 里的单头文件库为跨编译器重复 typedef 了 size_t（C11 才正式允许）
  CFLAGS += -Wno-typedef-redefinition
  LDLIBS += -framework CoreFoundation -framework CoreText

  ifneq ($(HAVE_PKGCONFIG),)
    TTF_PKG := $(shell $(PKGCONF) --exists sdl3-ttf && echo sdl3-ttf || echo SDL3_ttf)
    IMAGE_PKG := $(shell $(PKGCONF) --exists sdl3-image && echo sdl3-image || echo SDL3_image)
    PKGS    := sdl3 $(TTF_PKG) $(IMAGE_PKG)
    CFLAGS  += $(shell $(PKGCONF) --cflags $(PKGS))
    LDLIBS  += $(shell $(PKGCONF) --libs $(PKGS))
  else
    # 没装 pkg-config 时直接使用 Homebrew 前缀
    CFLAGS += -I$(BREW_PREFIX)/include
    LDLIBS += -L$(BREW_PREFIX)/lib -Wl,-rpath,$(BREW_PREFIX)/lib -lSDL3 -lSDL3_ttf -lSDL3_image
  endif

  # gettext 可选：装了就有真正的本地化，没装则界面回退英文
  ifneq ($(wildcard $(BREW_PREFIX)/include/libintl.h),)
    CFLAGS += -I$(BREW_PREFIX)/include -DSDLGUI_HAVE_GETTEXT=1
    LDLIBS += -L$(BREW_PREFIX)/lib -lintl
  endif
else
  TTF_PKG := $(shell $(PKGCONF) --exists sdl3-ttf && echo sdl3-ttf || echo SDL3_ttf)
  IMAGE_PKG := $(shell $(PKGCONF) --exists sdl3-image && echo sdl3-image || echo SDL3_image)
  PKGS    := sdl3 $(TTF_PKG) $(IMAGE_PKG) fontconfig
  CFLAGS  += $(shell $(PKGCONF) --cflags $(PKGS))
  LDLIBS  += $(shell $(PKGCONF) --libs $(PKGS))
  # 背景加载线程需要 pthread；macOS 的 pthread 在 libSystem 里，不需要这个标志
  CFLAGS  += -pthread
  LDLIBS  += -pthread
endif

ifeq ($(HAVE_LIBALPM),1)
  CFLAGS += -DHAVE_LIBALPM=1 $(shell $(PKGCONF) --cflags libalpm json-c)
  LDLIBS += $(shell $(PKGCONF) --libs libalpm json-c)
endif
ifeq ($(HAVE_HOMEBREW),1)
  CFLAGS += -DHAVE_HOMEBREW=1
endif

# compile_commands.json 片段：clang -MJ 每次编译写一条，最后合并
COMPDB_DIR := build/compdb
ifeq ($(COMPDB),1)
COMPDB_FLAG      = -MJ $(COMPDB_DIR)/$(subst /,_,$*).json
COMPDB_FONT_FLAG = -MJ $(COMPDB_DIR)/pacman_pixel_font.json
COMPDB_ICON_FLAG = -MJ $(COMPDB_DIR)/lost_icon.json
else
COMPDB_FLAG      =
COMPDB_FONT_FLAG =
COMPDB_ICON_FLAG =
endif

# 内存/未定义行为检查版本（注意会明显变慢）
ifeq ($(SANITIZE),1)
CFLAGS  += -O0 -g3 -fsanitize=address,undefined
LDFLAGS += -fsanitize=address,undefined
endif

.PHONY: all run debug clean font locale app run-app compdb prepare-cds android

all: prepare-cds $(TARGET) $(LOCALE_MOS)

# 所有对象都等待 CDS 准备完成，避免并行构建时头文件尚未克隆。
$(OBJS): | prepare-cds
$(SDLGUI_OBJS): $(SDLGUI_REV_FILE)

# 目录缺失时，让 make 先准备 CDS，再解析源文件和旧依赖文件中的头文件。
$(CDS_SRC): | prepare-cds
$(CDS_DIR)/%.h: | prepare-cds

prepare-cds:
	@sh tools/prepare_cds.sh "$(CDS_DIR)" "$(CDS_REPO)" "$(CDS_TAG)"

$(TARGET): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(OBJS) -o $@ $(LDFLAGS) $(LDLIBS)

# DESTDIR 仅用于打包，运行时路径由 PREFIX 决定。主题文件来自 SDLGUI 依赖。
THEME_FILES := $(SDLGUI_ASSETS)/theme.toml \
	$(wildcard $(SDLGUI_ASSETS)/default/*.toml $(SDLGUI_ASSETS)/default/icon/*.svg)
DATA_ROOT := $(DESTDIR)$(PREFIX)/share
.PHONY: install uninstall

$(APP_ASSETS_STAMP): $(APP_ASSETS) $(SDLGUI_REV_FILE)
	@rm -rf $(APP_ASSETS_DIR)
	@mkdir -p $(APP_ASSETS_DIR)
	cp $(APP_ASSETS) $(APP_ASSETS_DIR)/
	cp -R $(SDLGUI_ASSETS)/default $(APP_ASSETS_DIR)/
	cp $(SDLGUI_ASSETS)/theme.toml $(FONT_TTF) $(APP_ASSETS_DIR)/
	@touch $@

install: all $(INSTALL_MOS) packaging/pacman-gui.desktop assets/icon.svg
	install -Dm755 $(TARGET) "$(DESTDIR)$(PREFIX)/bin/pacman-gui"
	install -Dm644 packaging/pacman-gui.desktop "$(DATA_ROOT)/applications/pacman-gui.desktop"
	install -Dm644 assets/icon.svg "$(DATA_ROOT)/icons/hicolor/scalable/apps/pacman-gui.svg"
	install -Dm644 LICENSE "$(DATA_ROOT)/licenses/pacman-gui/LICENSE"
	install -Dm644 $(CDS_DIR)/LICENSE "$(DATA_ROOT)/licenses/pacman-gui/CDS-LICENSE"
	@set -e; for file in $(THEME_FILES); do \
		install -Dm644 "$$file" "$(DATA_ROOT)/sdlgui/$${file#$(SDLGUI_ASSETS)/}"; \
	done
	@set -e; for file in $(INSTALL_MOS); do \
		install -Dm644 "$$file" "$(DATA_ROOT)/$${file#build/}"; \
	done

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/pacman-gui" "$(DATA_ROOT)/applications/pacman-gui.desktop" \
		"$(DATA_ROOT)/icons/hicolor/scalable/apps/pacman-gui.svg" "$(DATA_ROOT)/licenses/pacman-gui/LICENSE" \
		"$(DATA_ROOT)/licenses/pacman-gui/CDS-LICENSE"
	# 清理旧版本安装到 share/pacman-gui 的主题。
	@set -e; for file in $(THEME_FILES); do \
		rm -f "$(DATA_ROOT)/pacman-gui/$${file#$(SDLGUI_ASSETS)/}"; \
	done
	@set -e; for file in $(THEME_FILES); do \
		rm -f "$(DATA_ROOT)/sdlgui/$${file#$(SDLGUI_ASSETS)/}"; \
	done
	@set -e; for file in $(INSTALL_MOS); do \
		rm -f "$(DATA_ROOT)/$${file#build/}"; \
	done
	@rmdir "$(DATA_ROOT)/pacman-gui/default/icon" "$(DATA_ROOT)/pacman-gui/default" \
		"$(DATA_ROOT)/pacman-gui" "$(DATA_ROOT)/sdlgui/default/icon" \
		"$(DATA_ROOT)/sdlgui/default" "$(DATA_ROOT)/sdlgui" \
		"$(DATA_ROOT)/licenses/pacman-gui" 2>/dev/null || :

locale: $(INSTALL_MOS)

build/locale/%/LC_MESSAGES/pacman-gui.mo: po/%.po
ifeq ($(HAVE_MSGFMT),)
	$(error 缺少 $(MSGFMT)，请安装 gettext 后重新生成翻译)
endif
	@mkdir -p $(dir $@)
	$(MSGFMT) --check --check-format -o $@ $<

build/obj/sdlgui/sdlgui_app.o: Makefile

build/obj/sdlgui/%.o: $(SDLGUI_SRC)/%.c
	@mkdir -p $(dir $@) $(COMPDB_DIR)
	$(CC) $(CFLAGS) $(COMPDB_FLAG) -c $< -o $@

# 内嵌助手，运行时不从工作目录查找可执行脚本。
build/obj/pacman_flatpak.o: build/package_helper.h
build/package_helper.h: tools/package_helper.py
	@mkdir -p build
	$(PYTHON) -c 'import json,sys; print("static char package_helper[]="+json.dumps(sys.stdin.read(),ensure_ascii=False)+";")' < $< > $@

build/obj/%.o: $(SRCDIR)/%.c
	@mkdir -p $(dir $@) $(COMPDB_DIR)
	$(CC) $(CFLAGS) $(COMPDB_FLAG) -c $< -o $@


$(FONT_C): $(FONT_TTF) tools/ttf_to_c.py
	@mkdir -p $(dir $(FONT_C))
	$(PYTHON) tools/ttf_to_c.py $(FONT_TTF) -o $(FONT_C) --symbol $(FONT_SYM)

$(FONT_OBJ): $(FONT_C)
	@mkdir -p $(dir $@) $(COMPDB_DIR)
	$(CC) $(CFLAGS) $(COMPDB_FONT_FLAG) -c $(FONT_C) -o $@

# 脚本在内容相同时保留 C 文件的时间戳。用独立文件记录最近一次成功检查，
# 并在需要检查时由 C 文件自己的规则生成，保证内容有变化时本次构建就会重编。
ifeq ($(shell test -f $(LOST_ICON_STAMP) && test ! $(LOST_ICON_GENERATOR) -nt $(LOST_ICON_STAMP) && echo 1),)
.PHONY: force-lost-icon-check
$(LOST_ICON_C): force-lost-icon-check
endif

$(LOST_ICON_C): | $(LOST_ICON_GENERATOR)
	@mkdir -p $(dir $(LOST_ICON_C))
	$(PYTHON) $(LOST_ICON_GENERATOR) -o $@
	@touch $(LOST_ICON_STAMP)

$(LOST_ICON_OBJ): $(LOST_ICON_C)
	@mkdir -p $(dir $@) $(COMPDB_DIR)
	$(CC) $(CFLAGS) $(COMPDB_ICON_FLAG) -c $(LOST_ICON_C) -o $@

.PHONY: msi
msi:
	@bash tools/build-windows.sh --msi

# Android APK：交叉编译 src/sdlgui 依赖副本 + 本项目源码，再用 aapt2/d8/apksigner 打包
android:
	@sh tools/build_android.sh $(if $(ABI),$(ABI),x86_64)

run: $(TARGET) $(LOCALE_MOS)
	./$(TARGET)

debug:
	$(MAKE) BUILD=DEBUG SANITIZE=1 all

# 用 clang -MJ 生成编译数据库；VS Code 的 C/C++ 扩展和 clangd 都会读取
compdb:
	@if ! $(CC) --version 2>/dev/null | grep -qi clang; then \
		echo "make compdb: 需要 clang（Linux 可改用 bear -- make）" >&2; \
		exit 1; \
	fi
	$(MAKE) clean
	@mkdir -p $(COMPDB_DIR)
	$(MAKE) COMPDB=1 all
	$(PYTHON) tools/merge_compdb.py $(COMPDB_DIR) compile_commands.json

# 显式生成嵌入源；普通 make 在 TTF 变化时也会自动重新生成。
font: $(FONT_C)

clean:
	rm -rf build
	rm -f compile_commands.json

ifeq ($(UNAME_S),Darwin)
APP       := build/pacman-gui.app
APP_BIN   := $(APP)/Contents/MacOS/pacman-gui
ICONSET   := build/pacman-gui.iconset
ICNS      := $(APP)/Contents/Resources/pacman-gui.icns
PLIST_SRC := packaging/macos/Info.plist
PLIST_ZH  := packaging/macos/zh_CN.lproj/InfoPlist.strings

app: $(APP_BIN) $(APP_ASSETS_STAMP) $(ICNS) $(PLIST_SRC) $(PLIST_ZH) $(LOCALE_MOS)
	@mkdir -p $(APP)/Contents/Resources
	cp $(PLIST_SRC) $(APP)/Contents/Info.plist
	@mkdir -p $(APP)/Contents/Resources/zh_CN.lproj
	cp $(PLIST_ZH) $(APP)/Contents/Resources/zh_CN.lproj/InfoPlist.strings
	@rm -rf $(APP)/Contents/Resources/assets
	cp -R $(APP_ASSETS_DIR) $(APP)/Contents/Resources/assets
	@if [ -d build/locale ]; then rm -rf $(APP)/Contents/Resources/locale; cp -R build/locale $(APP)/Contents/Resources/locale; fi
	@echo "已生成 $(APP)"

$(APP_BIN): $(TARGET)
	@mkdir -p $(dir $@)
	cp $< $@

ICON_SOURCE := build/icon-1024.png

$(ICON_SOURCE): assets/icon.svg
	@mkdir -p $(dir $@)
	rsvg-convert -w 1024 -h 1024 -o $@ $<

$(ICNS): $(ICON_SOURCE) tools/make_icns.sh
	@mkdir -p $(dir $@)
	sh tools/make_icns.sh $< $(ICONSET) $@

run-app: app
	open $(APP)
else
app run-app:
	@echo "make $@: 该目标只在 macOS 上可用" >&2
	@false
endif

PACMAN_TEST_RULES := 1
include tests/Makefile

-include $(DEPS)
