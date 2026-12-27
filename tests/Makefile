ifndef PACMAN_TEST_RULES
# 从 tests/ 或使用 -f 调用时，交给项目入口统一配置构建。
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
.DEFAULT_GOAL := test
.PHONY: test test-backends
test test-backends:
	$(MAKE) -C "$(PROJECT_ROOT)" $@
else

.PHONY: test test-backends

# 测试复用应用使用的 SDLGUI 对象、编译参数和嵌入资源。
TEST_SDLGUI_OBJS := $(filter build/obj/sdlgui/% build/obj/CDS/%,$(OBJS)) $(FONT_OBJ) $(LOST_ICON_OBJ)

ifeq ($(shell uname -s),Linux)
build/obj/backend_pacman.o: src/pacman.c | prepare-cds
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -UHAVE_LIBALPM -UHAVE_HOMEBREW -c $< -o $@

build/obj/backends_test.o: tests/backends_test.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/obj/test_winget.o: src/pacman_windows.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DTEST_WINGET -D_POSIX_C_SOURCE=200809L -c $< -o $@

build/backends-test: build/obj/backends_test.o build/obj/init.o build/obj/pacman_sources.o build/obj/pacman_config.o build/obj/pacman_homebrew.o build/obj/test_winget.o build/obj/backend_pacman.o build/obj/pacman_linux.o build/obj/pacman_flatpak.o $(TEST_SDLGUI_OBJS)
	$(CC) $^ -o $@ $(LDFLAGS) $(LDLIBS)

ifeq ($(HAVE_LIBALPM),1)
build/backends-test: build/obj/pacman_alpm.o build/obj/pacman_aur.o
build/aur-test: tests/aur_test.c build/obj/pacman_aur.o build/obj/pacman_config.o $(TEST_SDLGUI_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) -Wl,--wrap=SDL_CreateProcess,--wrap=SDL_RenderPresent,--wrap=geteuid $(LDLIBS)

build/sources-test: tests/sources_test.c src/pacman_sources.c src/pacman_sources.h $(TEST_SDLGUI_OBJS)
	$(CC) $(CFLAGS) $< $(TEST_SDLGUI_OBJS) -o $@ $(LDFLAGS) $(LDLIBS)

test-backends: build/aur-test build/sources-test
endif

test-backends: export SDLGUI_THEME_PATH := $(abspath $(SDLGUI_ASSETS))
test-backends: build/backends-test
	$(PYTHON) tests/backends_test.py
ifeq ($(HAVE_LIBALPM),1)
	$(PYTHON) -c 'import subprocess,tempfile,os; d=tempfile.TemporaryDirectory(); subprocess.run(["build/sources-test",d.name],env=dict(os.environ,SDL_VIDEO_DRIVER="offscreen",SDL_RENDER_DRIVER="software"),check=True)'
	$(PYTHON) tests/package_helper_test.py
endif

build/obj/backend_pacman.o build/obj/backends_test.o build/obj/test_winget.o: $(BUILD_FLAGS_FILE)

test: test-backends
else
test test-backends:
	@echo "make $@: 该目标只在 Linux 上可用" >&2
	@false
endif

-include build/obj/backend_pacman.d build/obj/backends_test.d build/obj/test_winget.d
endif
