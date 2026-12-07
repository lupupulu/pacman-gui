# CDS 构建
#
#   make            编译 libcds.a 和 libcds.so
#   make libs       同上
#   make static     只编译 libcds.a
#   make shared     只编译 libcds.so
#   make docs       生成 HTML 和 CHM 工程文件
#   make chm        生成 HTML 后编译 docs/CDS.chm
#   make clean      删除库文件、docs/ 和 build/
#
# 库只需要 C99 编译器；文档还需要 python3、doxygen，编译 CHM 还需要
# chmcmd（Free Pascal 提供，Debian/Ubuntu 包里叫 fp-utils-3.2.2）。
# 没有装时可以用 CHMCMD=/path/to/chmcmd 指定；项目临时目录里已有的
# chmcmd 也会自动使用。

CC       ?= cc
AR       ?= ar
CFLAGS   ?= -O2 -Wall -Wextra
CPPFLAGS ?=
LDFLAGS  ?=
LDLIBS   ?=
ARFLAGS  := rcs

# -fPIC 让同一份目标文件既能进静态库也能进共享库。
LIB_CFLAGS := -std=c99 -fPIC -I. $(CFLAGS)

LIB_A   := libcds.a
LIB_SO  := libcds.so
LIB_OBJ := build/obj/cds.o

PYTHON  ?= python3
DOXYGEN ?= doxygen
# 优先 PATH，其次项目内的临时工具目录（.t 已在 .gitignore 里）。
CHMCMD  ?= $(shell command -v chmcmd 2>/dev/null || \
	{ test -x .t/chmtool/usr/bin/chmcmd && echo .t/chmtool/usr/bin/chmcmd; } || \
	echo chmcmd)

# chmcmd 要在 docs/ 里运行（hhp 里的路径是相对工程文件的），所以先把
# 可执行文件解析成绝对路径，避免 `cd docs` 之后相对路径失效。
CHMCMD_PATH := $(shell command -v $(CHMCMD) 2>/dev/null)
ifeq ($(strip $(CHMCMD_PATH)),)
CHMCMD_PATH := $(CHMCMD)
endif
CHMCMD_PATH := $(abspath $(CHMCMD_PATH))

HEADERS  := confc.h darray.h input.h rbtree.h markuplang.h
DOC_DIR  := docs
HTML_DIR := $(DOC_DIR)/html
XML_DIR  := build/docgen/xml
STAMP    := $(DOC_DIR)/.docs.stamp
CHM      := $(DOC_DIR)/CDS.chm

HTML_PAGES := $(HTML_DIR)/index.html $(HTML_DIR)/style.css \
	$(addprefix $(HTML_DIR)/,confc.html darray.html input.html rbtree.html markuplang.html)

DOXYFILE := tools/docgen/Doxyfile
DOCGEN   := tools/docgen/gen_docs.py
NOTES    := tools/docgen/notes.toml

.PHONY: all libs static shared docs chm clean help

all: libs

libs: $(LIB_A) $(LIB_SO)

static: $(LIB_A)

shared: $(LIB_SO)

$(LIB_OBJ): cds.c $(HEADERS) | build/obj
	$(CC) $(CPPFLAGS) $(LIB_CFLAGS) -c $< -o $@

build/obj:
	@mkdir -p $@

$(LIB_A): $(LIB_OBJ)
	$(AR) $(ARFLAGS) $@ $^

$(LIB_SO): $(LIB_OBJ)
	$(CC) $(LDFLAGS) -shared -o $@ $^ $(LDLIBS)

help:
	@echo "make        编译 libcds.a 和 libcds.so"
	@echo "make libs   同上"
	@echo "make static 只编译 libcds.a"
	@echo "make shared 只编译 libcds.so"
	@echo "make docs   生成 HTML 和 CHM 工程文件"
	@echo "make chm    生成 HTML 后编译 docs/CDS.chm"
	@echo "make clean  删除库文件、docs/ 和 build/"
	@echo "CHMCMD=/path/to/chmcmd 可指定 CHM 编译器"

docs: $(STAMP)

# 一次生成全部 HTML、toc.hhc、cds.hhk、cds.hhp。
$(STAMP): $(HEADERS) $(DOCGEN) $(NOTES) $(DOXYFILE)
	@command -v $(DOXYGEN) >/dev/null 2>&1 || { \
		echo "错误：未找到 doxygen，请先安装或设置 DOXYGEN=/path/to/doxygen"; \
		exit 1; \
	}
	@mkdir -p build
	$(DOXYGEN) $(DOXYFILE)
	$(PYTHON) $(DOCGEN) --xml $(XML_DIR) --out $(DOC_DIR) --notes $(NOTES) $(HEADERS)
	@touch $@

$(HTML_PAGES): | $(STAMP)
	@test -f $@ || { echo "错误：$@ 不存在，请先运行 make docs"; exit 1; }

chm: $(CHM)

$(CHM): $(STAMP) $(HTML_PAGES)
	@command -v $(CHMCMD) >/dev/null 2>&1 || { \
		echo "错误：未找到 chmcmd（Free Pascal 的 CHM 编译器）"; \
		echo "      安装 fp-utils 后重试，或用 CHMCMD=/path/to/chmcmd make 指定路径"; \
		exit 1; \
	}
	cd $(DOC_DIR) && $(CHMCMD_PATH) --no-html-scan cds.hhp
	@test -f $(CHM) || { echo "错误：chmcmd 没有生成 $(CHM)"; exit 1; }

clean:
	rm -f $(LIB_A) $(LIB_SO)
	rm -rf $(DOC_DIR) build
