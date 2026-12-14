ifndef PACMAN_TEST_RULES
# 从 tests/ 或使用 -f 调用时，交给项目入口统一配置 SDLGUI 的构建。
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
.DEFAULT_GOAL := test

.PHONY: test test-input test-message test-checkbox test-tab test-backends benchmark benchmark-build
test test-input test-message test-checkbox test-tab test-backends benchmark benchmark-build:
	$(MAKE) -C "$(PROJECT_ROOT)" $@
else

.PHONY: test test-input test-message test-checkbox test-tab test-backends benchmark benchmark-build

# 测试复用应用使用的 SDLGUI 对象、编译参数和嵌入资源。
TEST_SDLGUI_OBJS := $(filter build/obj/sdlgui/% build/obj/CDS/%,$(OBJS)) $(FONT_OBJ) $(LOST_ICON_OBJ)
TEST_INPUT      := build/input-test
TEST_INPUT_SRC  := tests/input_test.c
TEST_INPUT_OBJ  := build/obj/input_test.o

$(TEST_INPUT_OBJ): $(TEST_INPUT_SRC)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(TEST_INPUT): $(TEST_INPUT_OBJ) $(TEST_SDLGUI_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(TEST_INPUT_OBJ) $(TEST_SDLGUI_OBJS) -o $@ $(LDFLAGS) $(LDLIBS)

test-input: $(TEST_INPUT)
	./$(TEST_INPUT)

build/obj/checkbox_test.o: tests/checkbox_test.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/checkbox-test: build/obj/checkbox_test.o build/obj/init.o build/obj/message_pacman.o $(TEST_SDLGUI_OBJS)
	$(CC) $^ -o $@ $(LDFLAGS) $(LDLIBS)

test-checkbox: build/checkbox-test
	./$<

-include build/obj/checkbox_test.d

# 详情页测试只注册模拟的页面创建回调。
build/obj/tab_test.o: tests/tab_test.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/tab-test: build/obj/tab_test.o build/obj/message_pacman.o $(TEST_SDLGUI_OBJS)
	$(CC) $^ -o $@ $(LDFLAGS) $(LDLIBS)

test-tab: build/tab-test
	./$<

-include build/obj/tab_test.d

# 消息测试使用模拟安装回调，禁用真实后端的自动注册。
build/obj/message_test.o: tests/message_test.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/obj/message_pacman.o: src/pacman.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -UHAVE_LIBALPM -UHAVE_HOMEBREW -DPACMAN_NO_LINUX_BACKENDS -c $< -o $@

build/message-test: build/obj/message_test.o build/obj/message_pacman.o $(TEST_SDLGUI_OBJS)
	$(CC) $^ -o $@ $(LDFLAGS) $(LDLIBS)

test-message: build/message-test
	./$<

-include build/obj/message_test.d build/obj/message_pacman.d

ifeq ($(shell uname -s),Linux)
build/obj/backend_pacman.o: src/pacman.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -UHAVE_LIBALPM -UHAVE_HOMEBREW -c $< -o $@

build/obj/backends_test.o: tests/backends_test.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/obj/test_winget.o: src/pacman_windows.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DTEST_WINGET -D_POSIX_C_SOURCE=200809L -c $< -o $@

build/backends-test: build/obj/backends_test.o build/obj/test_winget.o build/obj/backend_pacman.o build/obj/pacman_linux.o build/obj/pacman_flatpak.o $(TEST_SDLGUI_OBJS)
	$(CC) $^ -o $@ $(LDFLAGS) $(LDLIBS)

test-backends: build/backends-test
	$(PYTHON) tests/backends_test.py
	$(PYTHON) tests/package_helper_test.py

test: test-backends
-include build/obj/backend_pacman.d build/obj/backends_test.d build/obj/test_winget.d
endif

# 性能基准的 GTK/Qt 依赖仅在显式构建相应程序时检查。
BENCH_DIR := tests/benchmark
BENCH_COMMON := $(BENCH_DIR)/common.h
BENCHMARKS := build/bench-sdlgui build/bench-gtk4 build/bench-qt6
BENCH_DEPS := $(BENCHMARKS:build/%=build/obj/%.d)

build/obj/bench-sdlgui.o: $(BENCH_DIR)/sdlgui.c $(BENCH_COMMON)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/bench-sdlgui: build/obj/bench-sdlgui.o $(TEST_SDLGUI_OBJS)
	$(CC) $^ -o $@ $(LDFLAGS) $(LDLIBS)

build/obj/bench-gtk4.o: $(BENCH_DIR)/gtk4.c $(BENCH_COMMON)
	@$(PKGCONF) --exists gtk4 || { echo "benchmark requires gtk4 development files"; exit 1; }
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $$($(PKGCONF) --cflags gtk4) -c $< -o $@

build/bench-gtk4: build/obj/bench-gtk4.o
	$(CC) $^ -o $@ $(LDFLAGS) $$($(PKGCONF) --libs gtk4)

build/obj/bench-qt6.o: $(BENCH_DIR)/qt6.cpp $(BENCH_COMMON)
	@$(PKGCONF) --exists Qt6Widgets || { echo "benchmark requires Qt6Widgets development files"; exit 1; }
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -std=c++17 -Wall -Wextra -fPIC -g -MMD -MP \
		$(filter -O% -flto -fsanitize=%,$(CFLAGS)) $$($(PKGCONF) --cflags Qt6Widgets) -c $< -o $@

build/bench-qt6: build/obj/bench-qt6.o
	$(CXX) $^ -o $@ $(LDFLAGS) $$($(PKGCONF) --libs Qt6Widgets)

benchmark-build: $(BENCHMARKS)

BENCH_ARGS ?=

benchmark: benchmark-build
	$(PYTHON) $(BENCH_DIR)/run.py $(BENCH_ARGS)

# 输入框程序是交互测试，只构建。离屏基准可以自动运行到结束。
test: $(TEST_INPUT) test-message test-checkbox test-tab benchmark-build
	$(PYTHON) $(BENCH_DIR)/run.py --memory $(BENCH_ARGS)

-include $(TEST_INPUT_OBJ:.o=.d) $(BENCH_DEPS)

endif
