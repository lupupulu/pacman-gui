# AGENTS.md

本文件根据 `src/` 下现有代码总结项目约定，供后续修改和新增文件使用。
优先保持周边代码风格；不要为了格式化而改动无关代码。

## C 代码风格

- 使用 C99，4 个空格缩进，不使用 Tab。
- 函数、`if`、`for`、`while`、`switch` 的左花括号放在同一行：

  ```c
  static void package_filter_changed(int on,void *data){
      if(data==NULL){
          return;
      }else{
          ...
      }
  }
  ```

- `else` 紧跟在右花括号后：`}else{`、`}else if(...){`。
- 控制关键字和括号之间不加空格：`if(...)`、`for(...)`、`while(...)`、`switch(...)`。
- 函数调用、参数列表、数组下标中逗号后不加空格：`pacman_action_start(pkg,PACMAN_ACTION_UPDATE)`。
- 二元运算符、赋值、比较、三元运算符两侧不加空格：

  ```c
  package_t *pkg=pacman_package_at(index);
  if(pkg==NULL||pkg->name==NULL){
      return NULL;
  }
  ```

- 指针星号靠近类型：`package_t *pkg`、`char *name`、`const char *text`。
- 强制类型转换写成 `(package_t *)data`。
- 结构体初始化使用指定初始化器，`=` 两侧不留空格：

  ```c
  static package_t packages[]={
      {
          .name="pacman",
          .version="6.1.0",
          .stat=PKG_STAT_INSTALLED
      }
  };
  ```

- 多行函数调用保持 4 空格续行，末尾 `);` 单独一行：

  ```c
  package_t *pkg=pacman_installed_find_variant(
      backend,
      name,
      meta,
      variant
  );
  ```

- 长条件可以在 `||` / `&&` 后换行，续行统一缩进 4 个空格。
- 空行用于分隔逻辑段落；同一函数内不要把每个语句都用空行隔开。

## pacman-gui 命名与接口

- 类型名使用小写下划线和 `_t` 后缀，例如 `package_t`、`pacman_t`、`installed_page_t`。
- `src/pacman.c` 中的公共接口用 `pacman_` 前缀，按用途分为 `pacman_search_*`、
  `pacman_action_*` 和 `pacman_installed_*` 等。注册表写入沿用 `pkg_add`、`pkg_available_add`、`pkg_del`。
- 后端放在 `src/pacman_<后端或平台>.c`。公开入口沿用 `pacman_alpm()`、
  `pacman_homebrew()` 等形式。文件内函数用后端名开头，例如 `flatpak_list`、`winget_query`。
- 页面入口使用 `init_ui_*`，页面内部函数使用 `packages_page_*`、`installed_page_*`、
  `maintenance_*` 等前缀。包卡片和管理器卡片分别由 `layout_package_create` 和
  `layout_manager_create` 创建。
- 枚举常量沿用 `PKG_STAT_*`、`PKG_REASON_*`、`PACMAN_ACTION_*`。内部辅助函数与状态使用
  `static`，已有公开 API 不随意改名。

## 注释与日志

- 注释使用中文，复杂逻辑用 `/* ... */` 说明原因，而不是复述代码。
- 新增代码优先使用块注释；已有 `//` 注释不强行改写。
- 用户可见字符串通过 `_()` 包裹，例如：

  ```c
  SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,_("Failed to create tabs"));
  ```

- 创建失败时返回 `NULL`/`0`，必要时清理已经创建的对象并记录日志。

## 布局与内存约定

- 布局结构体的第一个成员是 `layout_t`（或包含 `layout_t` 的结构），以便统一挂接。
- `layout_attach()` 后布局由父布局管理；删除父布局会递归删除子布局。
- 明确区分“借用”和“拥有”的字符串/纹理：
  - 构造时接管所有权的字段在 `clear` 中释放。
  - 借用字符串用 `const char *` 或注释说明。
- 不要覆盖外部传入控件的 callback；需要接管时先保存再转发。

## 构建与测试

常用命令：

```sh
make
make app
make compdb
make test
make install DESTDIR="$PWD/build/stage" PREFIX=/usr
make uninstall DESTDIR="$PWD/build/stage" PREFIX=/usr
make OPT=-O2 LTO=1
make OPT=-Os LTO=1
make OPT=-O3 LTO=1
```

- 测试时，所有编译采用 BUILD=DEBUG ，只有在发布时才切换 RELEASE 测试验证。
- 每次make，确保没有警告和报错。
- 主程序入口和事件循环在 `src/main.c`；界面创建在 `src/init.c`。
- 包管理器后端测试在 `tests/backends_test.c`、`tests/backends_test.py` 和
  `tests/package_helper_test.py`，用 `make test` 运行。
- 修改后至少验证默认构建，涉及构建选项时再验证 LTO 组合。
- 提交前运行 `git diff --check`。
