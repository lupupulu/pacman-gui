# 项目

CDS 是一组**单头文件**形式的 C99 工具库，共五个部分：

| 文件 | 内容 | 前缀 |
|---|---|---|
| `confc.h` | INI / TOML / YAML / JSON 配置的解析、查找与写出；路径查找、转义、字符串转换 | `confc_` `ini_` `toml_` `yaml_` `json_` |
| `darray.h` | 动态数组 | `da_` |
| `input.h` | 终端行输入 / 按键处理 | `input_` |
| `rbtree.h` | 红黑树（按键排序的键值对容器） | `rbtree_` |
| `markuplang.h` | HTML 文档和片段解析 | `html_` |

- `rbtree.h` 独立；`confc.h`、`input.h` 在未包含 `darray.h` 时各自内嵌一份最小实现。
- 与 `darray.h` 同用时，仍要在同一个 `.c` 里定义 `DARRAY_IMPLEMENTATION`，否则 `da_*` 没有实现（链接错误）。
- 任务只提到某一部分时，不要修改其他部分，也不要顺手重构、改格式或改无关注释。跨文件改动（如调整 `da_*` 的语义、返回码、日志格式）必须同步 `confc.h`、`input.h` 里的内嵌副本。
- `README.md` 面向使用者：公开 API、行为、已知限制变化时同步更新 README 和头文件里的注释。

# 单头文件约定

- 结构：`#ifndef FOO_H` / `#define FOO_H` → 公开声明 → `#ifdef FOO_IMPLEMENTATION` → 实现 → `#endif`。一个程序只在一个 `.c` 文件里定义实现宏。
- 公开声明只依赖标准头（`<stdio.h>`、`<stddef.h>` 等）；POSIX 头（`<unistd.h>`、`<fcntl.h>`、`<pwd.h>`、`<termios.h>` 等）只能放在实现段。公开部分不要新增编译器内建宏。
- 注释跟随所在文件和相邻代码：已有 Doxygen 的公开函数，改动时同步注释；没有 Doxygen 的声明不要主动铺开，整体 API 说明放 README。`static` 内部函数不写 Doxygen，普通 `/* */` 注释即可。
- 内部宏（日志宏、临时辅助宏）在实现段末尾 `#undef`；公开宏（如 `IN_NO_ECHO`）不要 `#undef`。
- 调试日志用 `XXX_DEBUG_OUTPUT` 开关 + `XXX_log_err(...)`，默认展开为空。错误路径先打日志（带函数名），再返回失败。
- 失败约定：返回指针的 API 用 `NULL`；返回 `int` 的沿用所在模块的既有约定（如 `da_*` 分配失败返回 `127`），不要自创错误码；`void` API 至少打一条日志。不要静默吞掉分配失败。
- `da_*` 的数组头读写用 `memcpy`（见 `darray.h`、`confc.h`），避免 `-O2/-O3` 下的严格别名问题；不要改回按元素类型直接访问。
- 不引入新的外部依赖，不做 C++ 适配。

# 代码格式化

## 缩进

统一 4 个空格，不用 Tab。函数体内最多再嵌套 3 层（函数体语句在 4 空格处，最深 16 空格）；超过时抽 `static` helper，不要靠压缩缩进绕过。

## 注释

注释统一用 `/* */`，不用 `//`；以中文为主，解释“为什么”而不是复述代码。

## 类型

### struct/enum/union

一般来说，不要使用 union。

非自引用类型：

```c
typedef struct { /* 或 enum 或 union */
    ...
}xxx_t;
```

需要引用自身时：

```c
typedef struct xxx_t {
    struct xxx_t *son;
    ...
}xxx_t;
```

新类型的命名保留 `_t` 后缀。

### 指针

指针后跟具体变量名或函数名时，`*` 贴近变量名：

```c
int *p;
char *confc_find_path(const char *path,const char *target);
```

没有具体变量名时，`*` 贴近类型：

```c
typedef int* intp_t;
```

强制转换同样让 `*` 贴近类型：`(char *)p`、`(const char *)s`、`(mode_t)type`。

## 命名

函数和变量用小写字母 + 下划线，并带模块前缀：

```c
char *confc_find_path(const char *path,const char *target);
size_t section_size;
```

- 公开接口用模块前缀（`confc_` / `ini_` / `toml_` / `da_` / `input_`）。
- `_ex` 后缀表示扩展版本（多报告消费字符数、错误码或额外筛选），基础版本转调它。
- `fake_` 标记表示轻量版本：`da_fake_clear` 只把 size 置 0、保留底层内存；`da_fake_pop` 只做容量收缩，不减少元素数。
- 宏全大写（类型宏如 `darray_t` 例外）：`NOT_LESS_THAN`、`IN_NO_ECHO`、头文件守卫 `CONFC_H`。
- 无参函数写 `void f(void)`，不要写 `void f()`（C99 里后者表示参数未指定）。

## 关键词括号和缩进

左括号跟在关键字所在行后，右括号单独一行；即使只有一条语句也保留大括号：

```c
if(1){
    ...
}

for(;;){
    ...
}

while(1){
    ...
}
```

### while/else

`while`、`else` 这类关键词跟在右括号后面：

```c
if(0){
    ...
}else if(0){
    ...
}else{
    ...
}

do{
    ...
}while(0);
```

### switch

`case`、`default` 应和 `switch` 具有同样长度的缩进：

```c
switch(a){
case 0:
    break;
case 1:
    break;
default:
    break;
}
```

## 运算

运算符与变量、函数之间一般不加空格；逗号后也不加空格：

```c
int a=b+c+f(x,y);
for(int i=0;i<n;i++){
    ...
}
```

下标、成员访问、一元运算、三目同样不加空格：`a[i]`、`a->b`、`*p`、`&x`、`!ok`、`c?x:y`。

三层及以上用于计算的小括号，在每层括号左右加上空格：

```c
int a=( ( (b+c) + (d+e) ) + ( (10-2) / 3 ) ) * 4;
```

多行函数调用保持 4 空格续行，末尾 `);` 单独一行：

```c
layout_list_t *list=create_layout_list(
    parent,
    0.0f,
    0.0f,
    make_align(0,0,1,1,0.0f,0.0f,1.0f,1.0f),
    0,
    (layout_t *)cards[0],
    NULL
);
```

长条件在 `||` / `&&` 后换行，续行统一缩进 4 个空格：

```c
if(strcmp(up,"U")==0||strcmp(up,"L")==0||
    strcmp(up,"LL")==0){
    ...
}
```

空行只用于分隔逻辑段落，不要把同一函数里的每条语句都用空行隔开。

## 函数

- 内部函数用 `static` 修饰；短小且频繁调用的可以写 `static inline`。
- 单头文件里尽量少加内部函数；但缩进超过限制时，优先抽 `static` helper，而不是硬压嵌套。
- 实现段需要前向引用时，把 `static` 原型集中放在实现段开头。
- 新增公开函数要检查是否需要同步 `README.md`；改签名或语义必须同步。

# 编译与自检

- 语言标准：**C99**。不用 GNU 扩展和 C11/C23 特性（`0b` 字面量、`={}` 空初始化等）。
- 目标：改动的头文件在 `-std=c99 -pedantic-errors -Wall -Wextra` 下没有新增诊断；现有历史警告不要借机大改无关代码。
- 同一份用例在 `-O0`、`-O2 -flto`、`-O3 -flto` 下结果必须一致。不要依赖未定义行为（越界、未初始化、有符号溢出、严格别名）。
- 建议再用 `-fsanitize=address,undefined` 跑一遍。

```sh
# 单头文件编译检查（.t/ 已在 .gitignore 中，可放临时测试）
mkdir -p .t
printf '#define CONFC_IMPLEMENTATION\n#include "confc.h"\nint main(void){return 0;}\n' > .t/confc.c
cc -std=c99 -pedantic-errors -Wall -Wextra -I. .t/confc.c -o .t/confc
cc -std=c99 -O2 -flto -Wall -Wextra -I. .t/confc.c -o .t/confc-o2
cc -std=c99 -O3 -flto -Wall -Wextra -I. .t/confc.c -o .t/confc-o3
cc -std=c99 -fsanitize=address,undefined -g -I. .t/confc.c -o .t/confc-asan
```

其余三个头文件把宏和文件名换成 `DARRAY_`、`INPUT_`、`RBTREE_` 即可。编译时加 `-DCONFC_DEBUG_OUTPUT`（或对应的 `DARRAY_` / `INPUT_` / `RBTREE_`）可以打开日志。测试文件放 `.t/`，不要提交生成的二进制。

注意：`input.h` 现有若干 `void f()` 形式的无原型声明和未使用参数，clang 的 `-pedantic-errors` 会直接报错；这是历史遗留，不是新改动引入的，新代码写 `void f(void)` 即可，不要顺手重写无关函数。

# 提交

需要提交时，沿用近期提交信息的风格：`功能添加：`、`问题修复：`、`文档：` 前缀，多件事用 `; ` 分隔，例如：

```
功能添加：confc_find/ini_find 完整键名查找; toml 改为嵌套表; 文档：README 同步
问题修复：da_add 与分配失败路径
```

一条提交尽量只做一类事，不要混入无关的格式化改动。
