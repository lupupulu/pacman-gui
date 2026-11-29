# CDS

一组**单头文件**形式的 C 工具库。每个头文件都可以直接拷进项目里用：包含它，并在**一个** `.c` 文件里定义对应的 `*_IMPLEMENTATION` 宏即可，不需要编译/链接额外的目标文件。

| 头文件 | 内容 |
|---|---|
| `confc.h` | INI / TOML 配置的解析、查找与写出；路径查找、转义解析、字符串→数字/日期转换 |
| `darray.h` | 动态数组（`da_*`），`confc.h` 会优先使用它 |
| `input.h` | 终端行输入 / 按键处理 |
| `bitmap.h` | 位图 |

单头文件的写法参考 [stb](https://github.com/nothings/stb)：`#ifndef XXX_H` 守卫 + `#ifdef XXX_IMPLEMENTATION` 包住实现，因此同一个头文件被多个源文件包含也不会重复定义。

## 快速开始

```c
/* 一个（而且只应该是一个）.c 文件里 */
#define DARRAY_IMPLEMENTATION
#include "darray.h"

#define CONFC_IMPLEMENTATION
#include "confc.h"

/* 其它文件里只要 */
#include "confc.h"
```

没有 `darray.h` 也能用：`confc.h` 自带一份最小的动态数组实现，直接 `#define CONFC_IMPLEMENTATION` 即可。

## confc.h

### 特性

- **C99**：`gcc -std=c99 -pedantic-errors -Wall -Wextra` 零错误；不依赖 GNU 扩展。
- **无外部依赖**：只用标准库和少量 POSIX 接口（见"兼容性"）。
- **INI**：读文件 / 从内存解析 / 写出（`FILE*`、`fd`、内存三选一）/ 增删改查；section 与 pair 都保持**有序**，查找走二分；`ini_find` 支持完整键名（`"a.b"`、`"a.b.c"`）。
- **TOML**：嵌套表、数组表（`[[x]]`）、内联表（`{ key = value }`）、数组（可嵌套）、基本/字面量/多行字符串、整数、浮点、布尔、日期时间；`toml_find` 按完整键名（`"a.b.c"`）逐级查找，走二分。
- **工具**：`confc_find_path`（支持 `~`、`~user`、`$VAR`、`${VAR}`）、转义解析（含 `\uXXXX` / `\UXXXXXXXX`）、字符串→整数/浮点/日期（宽松 / 严格两种模式）。

### INI

```c
ini_t ini=ini_load("config.ini");
const char *host=ini_lookup(&ini,"server","host");
printf("host = %s\n",host?host:"(未设置)");

/* 或者用完整键名：section + 键，如 "server.host"、"a.b.c"（[a.b] 里的 c） */
host=ini_find(&ini,"server.host");

/* 改一个键（key/value 会被拷贝） */
ini_pair_t pair={.key="port",.value="9090"};
ini_add_pair(ini_lookup_section(&ini,"server"),&pair);

/* 写回：FILE* / fd / 内存 */
ini_write(stdout,&ini);
ini_unload(&ini);
```

结构：

```c
typedef struct { char *name; size_t pair_size; ini_pair_t *pairs; } ini_section_t;
typedef struct { size_t section_size; ini_section_t *sections; } ini_t;
```

| 函数 | 说明 |
|---|---|
| `ini_load` / `ini_load_from_memory` | 读文件 / 从内存解析 |
| `ini_unload` | 释放整棵树 |
| `ini_write` / `ini_write_fd` / `ini_write_to_memory` | 写到 `FILE*` / `fd` / 新分配的内存（调用者 `free`） |
| `ini_add_section` / `ini_add_pair` | 加 section / 键值（名字与值都会被拷贝） |
| `ini_del_section` / `ini_del_pair` / `ini_del_pair_from_section` | 删除 |
| `ini_find` | 按完整键名查找：`"section.key"`，从最后一个 `.` 向前试拆（section 名可带 `.`），都不命中再回退根层按整个 key 找 |
| `ini_lookup` / `ini_lookup_section` / `ini_lookup_from_section` | 查找 |

> 注意：`ini_add_section` 返回的是 `file->sections` 里的指针，之后再添加 section 可能因为 `realloc` 失效，请重新查找。

### TOML

```c
toml_t f=toml_load("config.toml");

/* 根本身就是一张表，顶层的键直接在 f.pairs 里。
   find 的 key 是完整键名，'.' 分隔，逐级深入嵌套的表 */
toml_type_t *v=toml_find(&f,"title");
if(v!=NULL&&*v==TOML_STRING){
    printf("title = %s\n",toml_take_string(v));
}

/* [server] 里的 port */
v=toml_find(&f,"server.port");
if(v!=NULL&&*v==TOML_INTEGER){
    printf("port = %ld\n",toml_take_integer(v));
}

/* 数组：这一级用十进制下标 */
v=toml_find(&f,"server.tags.0");

/* 数组表：[[jobs]] 的第 0 个元素里的 cmd */
v=toml_find(&f,"jobs.0.cmd");

/* 也可以先取子表，再在子表上 find（toml_t 就是 toml_table_t） */
toml_table_t *server=(toml_table_t *)toml_lookup_table(&f,"server");
long port=toml_take_integer(toml_find(server,"port"));

toml_unload(&f);
```

数据都是普通结构体，第一个字段永远是 `toml_type_t tp`：

```c
typedef enum {
    TOML_STRING, TOML_INTEGER, TOML_FLOAT, TOML_BOOLEAN,
    TOML_DATETIME, TOML_ARRAY, TOML_TABLE, TOML_ARRAY_OF_TABLES
} toml_type_t;

typedef struct { toml_type_t tp; char *str; } toml_string_t;
typedef struct { toml_type_t tp; long v; } toml_integer_t;
typedef struct { toml_type_t tp; double v; } toml_float_t;
typedef struct { toml_type_t tp; int v; } toml_boolean_t;
typedef struct { toml_type_t tp; unsigned long time; long offset; } toml_datetime_t;
typedef struct { toml_type_t tp; toml_type_t **items; size_t size; } toml_array_t;
typedef struct { toml_type_t tp; toml_pair_t *pairs; size_t size; } toml_table_t;
typedef toml_table_t toml_t;   /* 根就是一张表 */
```

`toml_datetime_t.time` 是 Unix 时间戳（秒），`offset` 是相对 UTC 的偏移（秒，东为正）。

表没有名字字段：子表由父表 pair 的键标识，`[a.b]` 建成根 → `a` → `b` 的嵌套表。数组表（`[[x]]`）也是 `toml_array_t`，只是 `tp=TOML_ARRAY_OF_TABLES`，`items` 里每个元素都是 `TOML_TABLE`。内联表同样解析成 `TOML_TABLE`；内联表数组是 `TOML_ARRAY`，数组元素为 `TOML_TABLE`。

| 函数 | 说明 |
|---|---|
| `toml_load` / `toml_load_from_memory` | 读文件 / 从内存解析 |
| `toml_unload` | 递归释放 |
| `toml_add_pair` | 往表里加键值（key 会被拷贝，value 的所有权交给表；value 可以是子表/数组，手动建树只用它） |
| `toml_find` | 按完整键名查找（`"a.b.c"`）；当前节点是数组/数组表时这一级用十进制下标（`"jobs.0.cmd"`）；路径终点是表时返回表本身；任何子表都可以当根用 |
| `toml_lookup_table` | 取表下名字为 name 的子表（`TOML_TABLE` 或 `TOML_ARRAY_OF_TABLES`），不是表返回 `NULL` |
| `toml_take_string` / `toml_take_integer` / `toml_take_float` / `toml_take_boolean` | 类型匹配时取出对应的值，不匹配（或传 `NULL`）返回 `NULL` / `0` / `0.0` / `-1`；字符串仍归树所有，不要 `free` |

#### 支持范围

- 表头 `[a]`、`[[a]]`、带引号的表名 `["a b"]`、点号表头 `[a.b]`（按段建成**真正的嵌套表**）；`[a.b]` 跟在 `[[a]]` 后面会嵌进最后一个元素；
- 键：裸键、带引号的键、dotted key（`a.b = 1` 在**当前表**里逐层建子表；引号段里的 `.` 属于段本身，如 `"a.b" = 1` 是一个带点的键）；
- 值：字符串（`"..."`、`'...'`、`"""..."""`、`'''...'''`，含行尾反斜杠续行）、整数（含 `0x`/`0o`/`0b`、`_` 分隔）、浮点（含 `inf`/`nan`）、布尔、日期时间（`1979-05-27`、`1979-05-27T07:32:00Z`、带 `±HH:MM`、可带小数秒）、数组（元素可以是任意类型，可嵌套，元素间可以有注释）；
- 内联表 `{ key = value }`：键支持裸键、带引号的键和 dotted key，值支持任意 TOML 值，可嵌套内联表或数组；内联表数组（如 `[{name = "a"}, {name = "b"}]`）也可解析。

#### 已知限制

- 本地时间 `07:32:00` 不支持。
- 键名本身带 `.`（引号键/引号表名，如 `["a.b"]`）时，`toml_find` 的点号路径会把它拆开而无法定位，需要用 `toml_lookup_table` 或手动遍历 `pairs`。
- 同名表/键重复出现时比标准宽松：重复表头**合并**进已有表，重复键按"后写覆盖"处理，会打一条 `confc_log_err`。
- 内联表解析也比 TOML 1.0 宽松：允许键值之间换行和尾逗号。

### 工具函数

```c
char *ls=confc_find_path(getenv("PATH"),"ls");   /* 只要求可读；支持 ~ ~user $VAR ${VAR} */
printf("%s\n",ls);
free(ls);

/* 要按类型/权限筛选时用 ex 版本：S_IFREG 只要普通文件，0 表示不检查 */
char *start=NULL;
char *run=confc_ex_find_path(getenv("PATH"),"ls",&start,S_IFREG);
free(run);

long v=confc_str_to_int("0x1f");                 /* 宽松模式，C 规则 */
long t=confc_ex_str_to_int("1_000",&n,&err,1);   /* 严格模式，TOML 规则 */

char *s=confc_parse_esc_unicode("u4e2d");        /* -> "中"，调用者 free（参数从反斜杠后面开始） */
```

`*_ex` 系列统一用 `size_t *n` 报告"用掉了多少字符"、`int *error` 报告状态：

- `0`：顺利；
- `1`：解析成功，但后面还有多余字符；
- `2`：没解析出东西（不完整 / 非法）。

## input.h

终端行输入 / 按键处理。所有状态都装在一个 `input_buffer_t` 里，编辑函数（含插入）统一作用于它，可以在自定义按键回调里直接调用；不再依赖全局状态。

```c
#define INPUT_IMPLEMENTATION
#include "input.h"

input_buffer_t b;
input_init(&b);          /* stdin/stdout、回显开、自动切换终端、内置按键表 */
b.prompt="> ";
if(input(&b)==0&&b.done){
    printf("读到：%s\n",b.data.arr);
}
input_clear(&b);         /* 释放 data/history/echobuf 并恢复默认值 */
```

`input` 的返回值：`0` 成功（再看 `b.done` 判断是否读完整行）、`1` EOF（Ctrl-D 或读到文件尾）、`-1` 读错误。非 tty 时自动转调 `input_basic` 按行直读，不做编辑。行内容在 `b.data.arr`（`b.data.size` 不含结尾 `'\0'`）。

### 缓冲区与按键

`input_buffer_t` 主要字段：

| 字段 | 含义 |
|---|---|
| `data` / `history` | 当前行 / 历史条目（动态数组头，`arr`/`size`/`real`） |
| `in` / `out` | 输入 / 回显 fd，默认 `0` / `1` |
| `pos` | 光标字节偏移 |
| `prompt` | 提示串，`input` 开始时回显，可为 `NULL` |
| `config` / `config_size` | 按键表，`NULL` 表示用内置默认表 |
| `limit` / `limit_count` | 长度上限（`0` 不限）；`limit_count` 置位时按字符数而非字节数计 |
| `echo` | 是否回显 |
| `stream` | 处理完当前可读输入就返回（`done=0`），不阻塞等新字节 |
| `auto_terminal` | `input` 前后自动切换终端 raw / 正常模式 |
| `no_handle_char` | 不做按键分发，读到的字节原样插入 |
| `done` | 本次 `input` 是否读完整行 |

按键回调签名是 `void func(input_buffer_t *buffer)`，按键表元素为 `{const char *key; input_key_func func;}`。内置默认表沿用原有 emacs 风格绑定（Ctrl-A 行首、Ctrl-K 删到行尾、Ctrl-W 删前一词、方向键、Ctrl-左右跳词、上下键翻历史等）。

可复用的编辑函数（都带 `input_` 前缀、第一个参数是 `input_buffer_t *`）：

| 函数 | 说明 |
|---|---|
| `input_init` / `input_clear` | 默认初始化 / 释放并恢复默认 |
| `input_set_mode` | 按 `IN_NO_ECHO` / `IN_NO_HANDLE_CHAR` 掩码设置 `echo` / `no_handle_char` |
| `input_insert` | 在光标处插入 `len` 字节（受 `limit` 约束） |
| `input_backspace` / `input_delete` | 删光标前 / 后一个字符 |
| `input_left` / `input_right` | 光标左 / 右移一个字符 |
| `input_to_start` / `input_to_end` | 跳到行首 / 行尾 |
| `input_last_word` / `input_next_word` | 光标跳到上 / 下一个词 |
| `input_clear_left` / `input_clear_right` | 删到行首 / 行尾 |
| `input_clear_last_word` | 删前一个词 |
| `input_last_history` / `input_next_history` | 翻上 / 下一条历史 |
| `input_add_history` | 追加一条历史（字符串会被拷贝） |

### readline 兼容

定义 `INPUT_READLINE_COMPAT` 后启用，调用形式与 GNU readline 一致，并共用一个默认缓冲区 `input_readline_buffer` 缓存历史：

```c
#define INPUT_IMPLEMENTATION
#define INPUT_READLINE_COMPAT
#include "input.h"

char *line=readline("> ");   /* malloc 出来的行，调用者 free；EOF 返回 NULL */
if(line){
    add_history(line);
    free(line);
}
```

`readline` / `add_history` 会占用这两个名字，不要和真正的 libreadline 同时链接。`input_readline_buffer` 是公开的 `extern`，可在首次调用后调整它的 `echo`、`limit`、`in`/`out` 等字段。

### 已知限制

- 多字节 / 宽字符编辑依赖 UTF-8 locale：程序需先 `setlocale(LC_ALL,"")`（内部用 `mbtowc`/`wcwidth`），否则按字节处理。
- `stream` 模式只在取新字节前检查可读性；一个字符或按键序列读到一半时仍会阻塞等待后续字节。
- 终端原始设置用单槽保存，切换 `in` fd 时重新读取；多个不同 fd 的缓冲区交替使用时不保证各自独立恢复。
- 回显暂存缓冲 `echobuf` 由 `input` 按需分配、`input_clear` 释放；分配失败时退化为直接写出。

## 兼容性

- 语言：**C99**（`gcc -std=c99 -pedantic-errors -Wall -Wextra` 通过）。没有用 GNU/C23 扩展（`0b...` 二进制字面量、`={}` 空初始化等都已避免）。
- 平台：POSIX。`confc.h` 实现里用到 `<unistd.h>`、`<fcntl.h>`、`<pwd.h>`（文件访问、`~user` 展开）；`input.h` 用到 `<unistd.h>`、`<termios.h>`、`<poll.h>`、`<wchar.h>`（终端模式、可读性检测、宽字符宽度）。
- 不做 C++ 适配：C++ 里直接包含会因为 `malloc` 返回值需要转换而报错，如果要在 C++ 里用请自己包一层。
- 可选依赖：`darray.h`（没有就用 `confc.h` / `input.h` 各自内置的最小实现）。

## 构建与测试

库本身没有构建步骤，把需要的头文件拷进项目即可。编译检查：

```sh
# 只检查这一个头文件
printf '#define CONFC_IMPLEMENTATION\n#include "confc.h"\nint main(void){return 0;}\n' > t.c
gcc -std=c99 -pedantic-errors -Wall -Wextra -I. -o t t.c

# 可选：用 ASan/UBSan 跑一下自己的用例
gcc -std=c99 -fsanitize=address,undefined -g -I. -o t t.c && ./t
```

开发时用 Python 的 `tomllib` 做过对照：把解析结果拍平成 `路径<TAB>类型<TAB>值` 和 `tomllib` 逐节点 diff。语料包括 `Cargo.toml`、`Cargo.lock`、多个 `pyproject.toml`、`languages.toml` 等真实配置文件，以及官方 `inline-table` 有效用例；除上面列出的"本地时间""带点键查找"两类外都能对上。

## 许可

MIT，见 [LICENSE](LICENSE)。
