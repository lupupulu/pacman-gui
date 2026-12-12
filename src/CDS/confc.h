#ifndef CONFC_H
#define CONFC_H

#if !(defined (__GNUG__)&&defined(size_t))
typedef __SIZE_TYPE__ size_t;
#ifdef __BEOS__
typedef long ssize_t;
#endif
#endif

#include <stdio.h>
#include <stdint.h>

/* write() / ssize_t 这套 POSIX 接口在 Windows、BeOS 上没有，用到它的 ini_write_fd
   在这些平台不参与编译。公开段不能含 POSIX 头，所以只能按平台宏判断；
   平台判断不准时可以自己先定义 CONFC_POSIX_IO 覆盖 */
#ifndef CONFC_POSIX_IO
#if defined(_WIN32)||defined(__WIN32__)||defined(WIN32)||defined(__BEOS__)
#define CONFC_POSIX_IO 0
#else
#define CONFC_POSIX_IO 1
#endif
#endif

/**
 * @brief 在以 ':'（Windows 为 ';'）分隔的 path 中查找可读的 target。
 *
 * 每个路径项支持 ~、~用户名、$VAR_NAME 和 ${VAR} 展开；命中条件只是对当前
 * 用户可读（access(...,R_OK)），不判断文件类型；要按类型/权限筛选请用
 * confc_ex_find_path。
 *
 * @param[in] path   ':' 分隔的目录列表（Windows 用 ';'）
 * @param[in] target 要查找的文件名；含 '/' 时按路径本身判断，不搜索 path
 * @return malloc 出来的完整路径，由调用者 free；找不到返回 NULL
 */
char *confc_find_path(const char *path,const char *target);

/**
 * @brief 同 confc_find_path，另外可以按文件类型筛选，并报告命中的是 path 里的哪一项。
 *
 * @param[in]  path   ':' 分隔的目录列表（Windows 用 ';'）
 * @param[in]  target 要查找的文件名
 * @param[out] start  命中时指向 path 中那个路径项的起点；未命中、target 本身
 *                    是绝对路径时为 NULL；可以传 NULL
 * @param[in]  type   类型/权限位掩码：要求 (st_mode & type) == type，0 表示不检查
 *                    （只要求可读）。例如 S_IFREG 只要普通文件，
 *                    S_IFREG|S_IXUSR 要求普通文件且属主可执行；常量来自
 *                    <sys/stat.h>（glibc 下 -std=c99 可能还要 _DEFAULT_SOURCE，
 *                    也可以直接写 0100000 / 0100000|0100 这样的八进制数）
 * @return malloc 出来的完整路径，由调用者 free；找不到返回 NULL
 */
char *confc_ex_find_path(const char *path,const char *target,char **start,int type);

/**
 * @brief 解析转义序列，返回转义后的字符。
 *
 * str 指向引导反斜杠之后的文本。支持下面这些写法：
 * \\a \\b \\f \\n \\r \\t \\v \\0 \\\\ \\' \\" \\?，
 * 以及数字转义 \\xHH（1~2 位十六进制）和 \\NNN（1~3 位八进制）；
 * 未知转义原样返回该字符。
 *
 * @param[in] str 指向反斜杠之后的文本（不含那个反斜杠）
 * @return 转义后的字符；str 为 NULL 返回 0，str 为空（末尾孤立反斜杠）时
 *         返回反斜杠本身
 */
char confc_parse_esc(const char *str);

/**
 * @brief 同 confc_parse_esc，并报告消费了几个字符。
 *
 * @param[in]  str 指向反斜杠之后的文本
 * @param[out] n   从 str 消费的字符数（0~3）；可以传 NULL
 * @return 转义后的字符
 */
char confc_ex_parse_esc(const char *str,size_t *n);

/**
 * @brief 解析 \\uXXXX / \\UXXXXXXXX 形式的 Unicode 转义，输出 UTF-8。
 *
 * @param[in] str 指向反斜杠之后的文本，例如 "u4F60"
 * @return malloc 出来的 UTF-8 字符串（1~4 字节 + 结尾 0），由调用者 free；
 *         格式不对、落在代理区或超过 U+10FFFF 时返回 NULL
 */
char *confc_parse_esc_unicode(const char *str);

/**
 * @brief 同 confc_parse_esc_unicode，并报告消费了几个字符。
 *
 * @param[in]  str 指向反斜杠之后的文本
 * @param[out] n   消费的字符数（\\uXXXX 为 5，\\UXXXXXXXX 为 9），失败时为 0；
 *                 可以传 NULL
 * @return malloc 出来的 UTF-8 字符串，由调用者 free；失败返回 NULL
 */
char *confc_ex_parse_esc_unicode(const char *str,size_t *n);

/**
 * @brief 解析以反斜杠开头的完整转义，返回还原出的字符串。
 *
 * @param[in] str 指向反斜杠的文本
 * @return malloc 出来的字符串，由调用者 free；str 不以反斜杠开头或后面为空时
 *         返回 NULL
 */
char *confc_parse_esc_all(const char *str);

/**
 * @brief 同 confc_parse_esc_all，并报告消费了几个字符。
 *
 * @param[in]  str 指向反斜杠的文本
 * @param[out] n   消费的字符数（含开头那个反斜杠）；可以传 NULL
 * @return malloc 出来的字符串，由调用者 free；失败返回 NULL
 */
char *confc_ex_parse_esc_all(const char *str,size_t *n);

/**
 * @brief 把字符串转成 long，按 C 规则（strict=0）。
 *
 * @param[in] str 输入字符串
 * @return 解析出的整数；解析失败返回 0
 */
long confc_str_to_int(const char *str);

/**
 * @brief 把字符串转成 long。
 *
 * strict=0 按 C 规则：可选正负号、0x 十六进制、前导 0 八进制、十进制，末尾
 * 可以跟 u/l/ul/ull 等后缀，数字里不允许下划线。
 * strict=1 按 TOML 规则：0x/0o/0b/十进制，数字之间允许下划线，没有 C 后缀。
 *
 * @param[in]  str    输入字符串
 * @param[out] n      消费的字符数；可以传 NULL
 * @param[out] error  0 正常；1 解析完还有剩余字符；2 没能解析出完整值
 *                    （溢出、下划线位置不合法也归到这一类）；可以传 NULL
 * @param[in]  strict 非 0 表示启用 TOML 规则
 * @return 解析出的整数（error 为 2 时返回已经解析到的部分）
 */
long confc_ex_str_to_int(const char *str,size_t *n,int *error,int strict);

/**
 * @brief 把字符串转成 double，按 C 规则（strict=0）。
 *
 * @param[in] str 输入字符串
 * @return 解析出的浮点数；解析失败返回 0.0
 */
double confc_str_to_float(const char *str);

/**
 * @brief 把字符串转成 double。
 *
 * strict=0 按 C 规则：strtod 的写法（含 inf/nan、十六进制浮点），末尾可以跟
 * f/F/l/L。strict=1 按 TOML 规则：允许 inf/nan，数字之间允许下划线，没有后缀、
 * 没有十六进制浮点。
 *
 * @param[in]  str    输入字符串
 * @param[out] n      消费的字符数；可以传 NULL
 * @param[out] error  0 正常；1 解析完还有剩余字符；2 没能解析出完整值；可以传 NULL
 * @param[in]  strict 非 0 表示启用 TOML 规则
 * @return 解析出的浮点数（error 为 2 时返回已经解析到的部分）
 */
double confc_ex_str_to_float(const char *str,size_t *n,int *error,int strict);

/**
 * @brief 把字符串转成 Unix 时间戳（秒）。
 *
 * 支持 TOML 写法：YYYY-MM-DD、YYYY-MM-DD[Tt ]HH:MM:SS、可带小数秒，
 * 以及可选的 Z/z 或 ±HH:MM 时区；没有时区时按 UTC 处理。
 *
 * @param[in] str 输入字符串
 * @return Unix 时间戳（秒）；解析失败返回 0
 */
unsigned long confc_str_to_date(const char *str);

/**
 * @brief 把字符串转成时间戳，并给出相对 UTC 的偏移。
 *
 * @param[in]  str        输入字符串
 * @param[out] time_zone  时区偏移（秒，东为正），Z 或没写时区时为 0；
 *                        可以传 NULL
 * @param[out] n          消费的字符数；可以传 NULL
 * @param[out] error      0 正常；1 解析完还有剩余字符；2 没能解析出完整值
 *                        （日期越界、字段非法也归到这一类）；可以传 NULL
 * @return Unix 时间戳（秒）
 */
unsigned long confc_ex_str_to_date(const char *str,long *time_zone,size_t *n,int *error);

typedef struct {
    char *key;
    char *value;
}ini_pair_t;

typedef struct {
    char *name;
    size_t pair_size;
    ini_pair_t *pairs;
}ini_section_t;

typedef struct {
    size_t section_size;
    ini_section_t *sections;
}ini_t;

ini_t ini_load(const char *filename);
ini_t ini_load_from_memory(const char *file);
void ini_unload(ini_t *file);

void ini_write(FILE *fp,ini_t *file);
#if CONFC_POSIX_IO
void ini_write_fd(int fd,ini_t *file);
#endif
char *ini_write_to_memory(ini_t *file);

ini_section_t *ini_add_section(ini_t *file,ini_section_t *section);
void ini_add_pair(ini_section_t *section,ini_pair_t *pair);

int ini_del_section(ini_t *file,const char *section);
int ini_del_pair(ini_t *file,const char *section,const char *key);
int ini_del_pair_from_section(ini_section_t *section,const char *key);

/**
 * @brief 按完整键名查找，key 形如 "a.b"、"a.b.c"（section 名 + 键名）。
 *
 * 从最后一个 '.' 起依次向前尝试拆分（section 名本身可以带 '.'，如 [a.b]
 * 里的键 c 对应 "a.b.c"）；都不命中时再退回根层（名字为 "" 的 section）
 * 按整个 key 查找。
 *
 * @param[in] file ini 文件
 * @param[in] key  完整键名
 * @return 对应的 value；找不到返回 NULL
 */
const char *ini_find(ini_t *file,const char *key);
const char *ini_lookup(ini_t *file,const char *section,const char *key);
ini_section_t *ini_lookup_section(ini_t *file,const char *name);
const char *ini_lookup_from_section(ini_section_t *section,const char *key);

/* ---- TOML / YAML / JSON 共用的树 ---- */

/* 三种格式的节点布局本来就一样（YAML、JSON 逐字段相同，TOML 只多出日期和数组表），
   所以统一成一套类型；各自的 toml_ / yaml_ / json_ 名字保留为别名，旧代码不用改 */

typedef enum {
    CONFC_NULL,
    CONFC_STRING,
    CONFC_INTEGER,
    CONFC_FLOAT,
    CONFC_BOOLEAN,
    CONFC_DATETIME,
    CONFC_ARRAY,
    CONFC_TABLE,
    CONFC_ARRAY_OF_TABLES
}confc_type_t;

typedef struct {
    char *key;
    confc_type_t *value;
}confc_pair_t;

/* confc_take_*：类型匹配时取出对应的值，不匹配（或 tp 为 NULL）时返回
   NULL / 0 / 0.0 / -1；取出的字符串仍归树所有，不要 free */

typedef struct {
    confc_type_t tp;
    char *str;
}confc_string_t;
char *confc_take_string(confc_type_t *tp);

typedef struct {
    confc_type_t tp;
    int64_t v;
}confc_integer_t;
int64_t confc_take_integer(confc_type_t *tp);

typedef struct {
    confc_type_t tp;
    double v;
}confc_float_t;
double confc_take_float(confc_type_t *tp);

typedef struct {
    confc_type_t tp;
    int v;
}confc_boolean_t;
int confc_take_boolean(confc_type_t *tp);

typedef struct {
    confc_type_t tp;
    unsigned long time;
    long offset;
}confc_datetime_t;

typedef struct {
    confc_type_t tp;
    confc_type_t **items;
    size_t size;
}confc_array_t;

/* pairs 按 key 升序保存，查找用二分 */
typedef struct {
    confc_type_t tp;
    confc_pair_t *pairs;
    size_t size;
}confc_table_t;

/* 文档根可以是表、数组或标量，所以单独包一层；空文档 root 为 NULL。
   toml_t / yaml_t / json_t 都是它的别名，三种格式的根一律放在 root 里 */
typedef struct {
    confc_type_t *root;
}confc_t;

/* tp 为 NULL 或 CONFC_NULL 时返回 1（缺键和空值都算空） */
int confc_is_null(confc_type_t *tp);

/**
 * @brief 按完整键名查找，key 形如 "a.b"、"items.0.name"。
 *
 * 当前节点是表时按名字取键；是数组时这一级必须是十进制下标。
 * 键名本身带 '.' 时这个函数表达不了，请用 confc_lookup_table。
 *
 * @param[in] root 文档根节点，即 toml_t / yaml_t / json_t 的 root
 * @param[in] key  完整键名，'.' 分隔
 * @return 对应的值；找不到返回 NULL
 */
confc_type_t *confc_find(confc_type_t *root,const char *key);

confc_type_t *confc_lookup_table(confc_table_t *table,const char *name);
int confc_add_pair(confc_table_t *table,const char *key,confc_type_t *value);
void confc_unload(confc_t *doc);

/* 把 INI 文档转成共用的树：每个段是一个子表，根层的键直接放在根表里，值一律是字符串
   （INI 没有类型）。返回的树持有自己的拷贝，和原来的 ini_t 互不影响；
   file 为 NULL 或分配失败时 root 为 NULL */
confc_t confc_from_ini(const ini_t *file);

/* 把共用的树写成 TOML / YAML / JSON。目标格式表达不了的节点直接跳过并记一条日志：
   TOML 没有 null，YAML / JSON 没有日期时间，JSON 还写不了 inf / nan。
   TOML 的文档根必须是表，构造表头路径时分配失败会跳过该子表或数组表。
   fp / doc 为 NULL 或根为空时什么都不写 */
void confc_write_toml(FILE *fp,confc_t *doc);
void confc_write_yaml(FILE *fp,confc_t *doc);
void confc_write_json(FILE *fp,confc_t *doc);
/* 写成 malloc 出来的字符串，调用者 free；doc / root 为空、根类型写不出去或分配失败返回 NULL */
char *confc_write_json_to_memory(confc_t *doc);

/* ---- TOML ---- */

/* toml_ 只保留类型别名：类型是 typedef，标签用宏指回同一个枚举里的常量
   （不再另开一个枚举，*v==TOML_STRING 才不会触发 -Wenum-compare）。
   查找、存取、加键一律用 confc_find / confc_take_* / confc_add_pair */
typedef confc_type_t toml_type_t;
typedef confc_pair_t toml_pair_t;
typedef confc_string_t toml_string_t;
typedef confc_integer_t toml_integer_t;
typedef confc_float_t toml_float_t;
typedef confc_boolean_t toml_boolean_t;
typedef confc_datetime_t toml_datetime_t;
typedef confc_array_t toml_array_t;
typedef confc_table_t toml_table_t;
typedef confc_t toml_t;
#define TOML_STRING CONFC_STRING
#define TOML_INTEGER CONFC_INTEGER
#define TOML_FLOAT CONFC_FLOAT
#define TOML_BOOLEAN CONFC_BOOLEAN
#define TOML_DATETIME CONFC_DATETIME
#define TOML_ARRAY CONFC_ARRAY
#define TOML_TABLE CONFC_TABLE
#define TOML_ARRAY_OF_TABLES CONFC_ARRAY_OF_TABLES

/* 内联表插入键值时分配失败，整张内联表作废。 */
toml_t toml_load(const char *filename);
toml_t toml_load_from_memory(const char *file);
void toml_write(FILE *fp,confc_t *doc);

/* ---- YAML ---- */

/* yaml_ 只保留类型别名；查找、存取、加键、卸载都用 confc_* */
typedef confc_type_t yaml_type_t;
typedef confc_pair_t yaml_pair_t;
typedef confc_string_t yaml_string_t;
typedef confc_integer_t yaml_integer_t;
typedef confc_float_t yaml_float_t;
typedef confc_boolean_t yaml_boolean_t;
typedef confc_array_t yaml_sequence_t;
typedef confc_table_t yaml_mapping_t;
typedef confc_t yaml_t;
#define YAML_NULL CONFC_NULL
#define YAML_STRING CONFC_STRING
#define YAML_INTEGER CONFC_INTEGER
#define YAML_FLOAT CONFC_FLOAT
#define YAML_BOOLEAN CONFC_BOOLEAN
#define YAML_SEQUENCE CONFC_ARRAY
#define YAML_MAPPING CONFC_TABLE

yaml_t yaml_load(const char *filename);
yaml_t yaml_load_from_memory(const char *file);
void yaml_write(FILE *fp,confc_t *doc);

/* ---- JSON ---- */

/* JSON 严格按 RFC 8259 解析：注释、尾逗号、单引号、NaN/Infinity 都不认，
   字符串里的裸控制字符和非法 UTF-8 也算语法错误；嵌套最多 256 层。
   语法错误时整棵树作废，json_load* 返回 root 为 NULL 的空树 */

/* json_ 只保留类型别名；查找、存取、加键、卸载都用 confc_* */
typedef confc_type_t json_type_t;
typedef confc_pair_t json_pair_t;
typedef confc_string_t json_string_t;
typedef confc_integer_t json_integer_t;
typedef confc_float_t json_float_t;
typedef confc_boolean_t json_boolean_t;
typedef confc_array_t json_array_t;
typedef confc_table_t json_object_t;
typedef confc_t json_t;
#define JSON_NULL CONFC_NULL
#define JSON_STRING CONFC_STRING
#define JSON_INTEGER CONFC_INTEGER
#define JSON_FLOAT CONFC_FLOAT
#define JSON_BOOLEAN CONFC_BOOLEAN
#define JSON_ARRAY CONFC_ARRAY
#define JSON_OBJECT CONFC_TABLE

json_t json_load(const char *filename);
json_t json_load_from_memory(const char *file);
void json_write(FILE *fp,confc_t *doc);
char *json_write_to_memory(confc_t *doc);



#ifdef RBTREE_H

/* 四种缓存是同一个结构：红黑树 + 逻辑时钟 + 容量上限 + 淘汰期限 */
typedef struct {
    rbtree_t tree;
    size_t clock;      /* 逻辑时钟：每次查找加 1 */
    size_t capacity;   /* 条目数上限，0 表示不限制 */
    size_t max_age;    /* 多少次查找没被查过就淘汰，0 表示不按期限淘汰 */
}confc_cache_t;

typedef confc_cache_t ini_cache_t;
/* capacity：条目数上限；max_age：多少次查找没被查过就淘汰；0 表示不限制 */
void ini_init_cache(ini_cache_t *cache,size_t capacity,size_t max_age);
const char *ini_find_with_cache(ini_t *file,ini_cache_t *cache,const char *key);
void ini_free_cache(ini_cache_t *cache);
/* 删掉超过期限没被查过的条目，返回删掉的条数 */
size_t ini_cache_trim(ini_cache_t *cache);

typedef confc_cache_t toml_cache_t;
void toml_init_cache(toml_cache_t *cache,size_t capacity,size_t max_age);
toml_type_t *toml_find_with_cache(toml_t *file,toml_cache_t *cache,const char *key);
void toml_free_cache(toml_cache_t *cache);
size_t toml_cache_trim(toml_cache_t *cache);

typedef confc_cache_t yaml_cache_t;
void yaml_init_cache(yaml_cache_t *cache,size_t capacity,size_t max_age);
yaml_type_t *yaml_find_with_cache(yaml_t *file,yaml_cache_t *cache,const char *key);
void yaml_free_cache(yaml_cache_t *cache);
size_t yaml_cache_trim(yaml_cache_t *cache);

typedef confc_cache_t json_cache_t;
void json_init_cache(json_cache_t *cache,size_t capacity,size_t max_age);
json_type_t *json_find_with_cache(json_t *file,json_cache_t *cache,const char *key);
void json_free_cache(json_cache_t *cache);
size_t json_cache_trim(json_cache_t *cache);

#endif


#ifdef CONFC_IMPLEMENTATION

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#ifndef _WIN32
#include <pwd.h>
#endif
#include <limits.h>
#include <math.h>
#include <time.h>
#include <stdarg.h>
#include <sys/stat.h>

#ifdef CONFC_DEBUG_OUTPUT
#define confc_log_err(...) fprintf(stderr,__VA_ARGS__)
#else
#define confc_log_err(...) ((void)0)
#endif

/* 分配失败时按调用处的函数名记一条日志，再执行 on_fail（一般是 return NULL，也可以是先释放
   再返回，留空则只记日志；不能写 break / continue，宏自己包在 do-while 里）。
   这段样板在四种解析器里出现了四十多处，收成三个宏 */
#define CONFC_MALLOC(p,size,on_fail) do{ \
    (p)=malloc(size); \
    if((p)==NULL){ \
        confc_log_err("%s: malloc %zu bytes failed: %s\n",__func__,(size_t)(size),strerror(errno)); \
        on_fail; \
    } \
}while(0)

#define CONFC_CALLOC(p,n,size,on_fail) do{ \
    (p)=calloc((n),(size)); \
    if((p)==NULL){ \
        confc_log_err("%s: calloc %zu bytes failed: %s\n",__func__,(size_t)((n)*(size)),strerror(errno)); \
        on_fail; \
    } \
}while(0)

#define CONFC_REALLOC(p,old,size,on_fail) do{ \
    (p)=realloc((old),(size)); \
    if((p)==NULL){ \
        confc_log_err("%s: realloc %zu bytes failed: %s\n",__func__,(size_t)(size),strerror(errno)); \
        on_fail; \
    } \
}while(0)

/* 把整个文件读进一块以 '\0' 结尾的内存，失败返回 NULL；who 是调用方的函数名，
   失败原因按它记日志。四个 *_load 原本各抄了一遍这段 */
static char *confc_read_file(const char *filename,const char *who){
    (void)who;   /* 关掉调试日志时 who 没人用 */
    if(filename==NULL){
        return NULL;
    }
    int fd=open(filename,O_RDONLY);
    if(fd==-1){
        confc_log_err("%s: open %s failed: %s\n",who,filename,strerror(errno));
        return NULL;
    }

    struct stat status;
    if(fstat(fd,&status)!=0){
        confc_log_err("%s: fstat %s failed: %s\n",who,filename,strerror(errno));
        close(fd);
        return NULL;
    }
    char *mem=malloc(status.st_size+1);
    if(mem==NULL){
        confc_log_err("%s: malloc %zu bytes failed: %s\n",who,(size_t)(status.st_size+1),strerror(errno));
        close(fd);
        return NULL;
    }
    ssize_t got=0;
    while(got<(ssize_t)status.st_size){
        ssize_t n=read(fd,mem+got,status.st_size-got);
        if(n<=0){
            if(n==-1&&errno==EINTR){
                continue;
            }
            if(n==-1){
                confc_log_err("%s: read %s failed: %s\n",who,filename,strerror(errno));
            }
            break;
        }
        got+=n;
    }
    close(fd);

    mem[got]='\0';
    memset(mem+got+1,0,status.st_size-got);   /* 没读到的尾巴清零 */
    return mem;
}

/* toml / yaml / json 的数组下标查找是同一段：seg[0..len) 必须是十进制下标，
   越界或含非数字字符返回 NULL。元素用 memcpy 读，不按具体类型别名访问 */
static void *confc_index_at(void *items,size_t size,const char *seg,size_t len){
    if(items==NULL){
        return NULL;
    }
    size_t idx=0;
    for(size_t k=0;k<len;k++){
        char c=seg[k];
        if(c<'0'||c>'9'){
            return NULL;
        }
        size_t d=(size_t)(c-'0');
        if(idx>(~(size_t)0-d)/10){
            return NULL;
        }
        idx=idx*10+d;
    }
    if(idx>=size){
        return NULL;
    }
    void *item;
    memcpy(&item,(char *)items+idx*sizeof(void *),sizeof(item));
    return item;
}

/* 把码点按 UTF-8 写进 out（至少 4 字节），返回字节数（1~4） */
static size_t confc_utf8_encode(unsigned long code,char *out){
    size_t n=0;
    if(code<0x80){
        out[n++]=(char)code;
    }else if(code<0x800){
        out[n++]=(char)(0xC0|(code>>6));
        out[n++]=(char)(0x80|(code&0x3F));
    }else if(code<0x10000){
        out[n++]=(char)(0xE0|(code>>12));
        out[n++]=(char)(0x80|((code>>6)&0x3F));
        out[n++]=(char)(0x80|(code&0x3F));
    }else{
        out[n++]=(char)(0xF0|(code>>18));
        out[n++]=(char)(0x80|((code>>12)&0x3F));
        out[n++]=(char)(0x80|((code>>6)&0x3F));
        out[n++]=(char)(0x80|(code&0x3F));
    }
    return n;
}

/* ---- TOML / YAML / JSON 共用的树 ---- */

static void confc_free_value(confc_type_t *value){
    if(value==NULL){
        return;
    }

    confc_type_t tp=*value;
    if(tp==CONFC_STRING){
        free(((confc_string_t *)value)->str);
    }else if(tp==CONFC_ARRAY||tp==CONFC_ARRAY_OF_TABLES){
        /* 数组表也是 confc_array_t：items 里每个元素都是表 */
        confc_array_t *arr=(confc_array_t *)value;
        for(size_t i=0;i<arr->size;i++){
            confc_free_value(arr->items[i]);
        }
        free(arr->items);
    }else if(tp==CONFC_TABLE){
        confc_table_t *table=(confc_table_t *)value;
        for(size_t i=0;i<table->size;i++){
            free(table->pairs[i].key);
            confc_free_value(table->pairs[i].value);
        }
        free(table->pairs);
    }
    free(value);
}

/* 分配一个节点：size 是具体节点结构体的大小，tp 是类型标签，其余字段清零 */
static confc_type_t *confc_new_node(size_t size,confc_type_t tp){
    confc_type_t *value;
    CONFC_CALLOC(value,1,size,return NULL);
    *value=tp;
    return value;
}

/* value 的所有权交给 arr；成功返回 0。
   参数非法或分配失败返回 1，此时 value 仍归调用者 */
static int confc_array_append(confc_array_t *arr,confc_type_t *value){
    if(arr==NULL||value==NULL){
        return 1;
    }
    confc_type_t **items;
    CONFC_REALLOC(items,arr->items,(arr->size+1)*sizeof(confc_type_t *),return 1);
    arr->items=items;
    arr->items[arr->size++]=value;
    return 0;
}

/* 在按 key 升序的 pairs 里二分找名字等于 seg[0..len) 的值；
   pair 的键比 seg 长（seg 只是它的前缀）时算更大。找不到返回 NULL */
static confc_type_t *confc_table_get(confc_table_t *table,const char *seg,size_t len){
    if(table==NULL||table->size==0){
        return NULL;
    }
    size_t l=0;
    size_t r=table->size-1;
    while(l<=r&&r!=(size_t)-1){
        size_t mid=l+(r-l)/2;
        const char *key=table->pairs[mid].key;
        int res=strncmp(key,seg,len);
        if(res==0&&key[len]!='\0'){
            res=1;   /* pair 的键比 seg 长 */
        }
        if(res==0){
            return table->pairs[mid].value;
        }else if(res<0){
            l=mid+1;
        }else{
            r=mid-1;
        }
    }
    return NULL;
}

char *confc_take_string(confc_type_t *tp){
    if(tp==NULL||*tp!=CONFC_STRING){
        return NULL;
    }
    return ((confc_string_t *)tp)->str;
}

int64_t confc_take_integer(confc_type_t *tp){
    if(tp==NULL||*tp!=CONFC_INTEGER){
        return 0;
    }
    return ((confc_integer_t *)tp)->v;
}

double confc_take_float(confc_type_t *tp){
    if(tp==NULL||*tp!=CONFC_FLOAT){
        return 0.0;
    }
    return ((confc_float_t *)tp)->v;
}

int confc_take_boolean(confc_type_t *tp){
    if(tp==NULL||*tp!=CONFC_BOOLEAN){
        return -1;
    }
    return ((confc_boolean_t *)tp)->v;
}

int confc_is_null(confc_type_t *tp){
    return tp==NULL||*tp==CONFC_NULL;
}

confc_type_t *confc_find(confc_type_t *root,const char *key){
    if(root==NULL||key==NULL||key[0]=='\0'){
        return NULL;
    }

    confc_type_t *cur=root;
    const char *p=key;
    for(;;){
        const char *dot=strchr(p,'.');
        size_t len=dot?(size_t)(dot-p):strlen(p);
        if(len==0){
            return NULL;   /* 空段：开头/结尾/连续的 '.' */
        }

        if(*cur==CONFC_TABLE){
            cur=confc_table_get((confc_table_t *)cur,p,len);
        }else if(*cur==CONFC_ARRAY||*cur==CONFC_ARRAY_OF_TABLES){
            confc_array_t *arr=(confc_array_t *)cur;
            cur=(confc_type_t *)confc_index_at(arr->items,arr->size,p,len);
        }else{
            return NULL;   /* 标量值下面没有子键 */
        }
        if(cur==NULL){
            return NULL;
        }

        if(dot==NULL){
            return cur;
        }
        p=dot+1;
    }
}

confc_type_t *confc_lookup_table(confc_table_t *table,const char *name){
    if(table==NULL||name==NULL){
        return NULL;
    }
    confc_type_t *v=confc_table_get(table,name,strlen(name));
    if(v!=NULL&&(*v==CONFC_TABLE||*v==CONFC_ARRAY_OF_TABLES)){
        return v;
    }
    return NULL;
}

/* key 会被拷贝；value 的所有权总是交给本函数（重复键覆盖旧值，失败时也会释放）。
   value 为 NULL 时补一个 null 节点。成功返回 0；参数非法或分配失败返回 1。
   pairs 始终按 key 升序保存，查找才能二分 */
int confc_add_pair(confc_table_t *table,const char *key,confc_type_t *value){
    if(table==NULL||key==NULL){
        confc_log_err("confc_add_pair: table or key is NULL\n");
        confc_free_value(value);
        return 1;
    }
    if(value==NULL){
        value=confc_new_node(sizeof(confc_type_t),CONFC_NULL);
        if(value==NULL){
            return 1;
        }
    }

    char *copy;
    CONFC_MALLOC(copy,strlen(key)+1,confc_free_value(value); return 1);
    strcpy(copy,key);

    /* 二分找插入位置：第一个不小于 key 的下标 */
    size_t l=0;
    size_t r=table->size;
    while(l<r){
        size_t mid=l+(r-l)/2;
        if(strcmp(table->pairs[mid].key,key)<0){
            l=mid+1;
        }else{
            r=mid;
        }
    }
    if(l<table->size&&strcmp(table->pairs[l].key,key)==0){
        /* 键已存在：只换 value */
        if(table->pairs[l].value!=value){
            confc_free_value(table->pairs[l].value);
        }
        table->pairs[l].value=value;
        free(copy);
        return 0;
    }

    confc_pair_t *pairs;
    CONFC_REALLOC(pairs,table->pairs,((table->size+1)*sizeof(confc_pair_t)),free(copy); confc_free_value(value); return 1);
    memmove(&pairs[l+1],&pairs[l],(table->size-l)*sizeof(confc_pair_t));
    pairs[l].key=copy;
    pairs[l].value=value;
    table->pairs=pairs;
    table->size++;
    return 0;
}

void confc_unload(confc_t *doc){
    if(doc==NULL){
        return;
    }
    confc_free_value(doc->root);
    doc->root=NULL;
}

/* 把 INI 文档转成共用的树：每个段是一个子表，根层的键直接放在根表里，值一律是字符串
   （INI 没有类型）。返回的树持有自己的拷贝，和原来的 ini_t 互不影响；
   file 为 NULL 或分配失败时 root 为 NULL */
confc_t confc_from_ini(const ini_t *file){
    confc_t ret={NULL};
    if(file==NULL){
        return ret;
    }

    confc_type_t *root=confc_new_node(sizeof(confc_table_t),CONFC_TABLE);
    if(root==NULL){
        return ret;
    }

    for(size_t s=0;s<file->section_size;s++){
        const ini_section_t *section=&file->sections[s];
        const char *name=section->name!=NULL?section->name:"";

        confc_type_t *table=root;
        if(name[0]!='\0'){
            /* 根层（名字为空）的键直接放进根表，其它段各建一个子表 */
            table=confc_new_node(sizeof(confc_table_t),CONFC_TABLE);
            if(table==NULL||confc_add_pair((confc_table_t *)root,name,table)!=0){
                /* 失败时 table 已经由 add_pair 释放 */
                confc_free_value(root);
                return ret;
            }
        }

        for(size_t p=0;p<section->pair_size;p++){
            /* 手工搭出来的 ini_t 里键 / 值可能是 NULL，按空串处理 */
            const char *key=section->pairs[p].key!=NULL?section->pairs[p].key:"";
            const char *str=section->pairs[p].value!=NULL?section->pairs[p].value:"";

            confc_type_t *value=confc_new_node(sizeof(confc_string_t),CONFC_STRING);
            if(value==NULL){
                confc_free_value(root);
                return ret;
            }
            char *copy;
            CONFC_MALLOC(copy,strlen(str)+1,confc_free_value(value); confc_free_value(root); return ret);
            strcpy(copy,str);
            ((confc_string_t *)value)->str=copy;

            if(confc_add_pair((confc_table_t *)table,key,value)!=0){
                /* 失败时 value 已经由 add_pair 释放 */
                confc_free_value(root);
                return ret;
            }
        }
    }

    ret.root=root;
    return ret;
}

void toml_write(FILE *fp,confc_t *doc){
    confc_write_toml(fp,doc);
}

static void toml_parse_array(confc_array_t *arr,const char *file,size_t *i);
static confc_type_t *toml_parse_inline_table(const char *file,size_t *i);

static confc_type_t *yaml_parse_node(const char *file,size_t *i,int col,int parent_indent);
static confc_type_t *yaml_parse_block(const char *file,size_t *i,int indent,int parent_indent);
static confc_type_t *yaml_parse_sequence(const char *file,size_t *i,int indent);
static confc_type_t *yaml_parse_mapping(const char *file,size_t *i,int indent);
static confc_type_t *yaml_parse_flow_value(const char *file,size_t *i);
static confc_type_t *yaml_parse_flow_seq(const char *file,size_t *i);
static confc_type_t *yaml_parse_flow_map(const char *file,size_t *i);

static confc_type_t *json_parse_value(const char *file,size_t *i,int depth);
static confc_type_t *json_parse_array(const char *file,size_t *i,int depth);
static confc_type_t *json_parse_object(const char *file,size_t *i,int depth);

#ifndef DARRAY_H

#define darray_t(Tp) \
struct{\
    Tp *arr;\
    size_t size,real;\
}

static inline int da_init(void *array);
static inline int da_add(size_t tp_size,void *array,const void *buf);
static inline int da_add_range(size_t tp_size,void *array,const void *buf,size_t n);
static inline int da_clear(void *array);

#endif

#ifndef DA_STR_T
#define DA_STR_T
typedef darray_t(char) da_str;
#endif

/* 写出的目标：FILE* 或内存缓冲，二选一。三种格式共用这一层，
   "写到文件"和"写到内存"就不必各抄一份转义和格式化逻辑 */
typedef struct {
    FILE *fp;
    da_str *mem;
    int failed;
}confc_out_t;

static void confc_toml_value(confc_out_t *out,confc_type_t *v);
static void confc_toml_table(confc_out_t *out,confc_table_t *t,da_str *path);
static void confc_yaml_value(confc_out_t *out,confc_type_t *v,int indent);
static void confc_yaml_table(confc_out_t *out,confc_table_t *t,int indent);
static void confc_yaml_array(confc_out_t *out,confc_array_t *arr,int indent);
static void confc_json_value(confc_out_t *out,confc_type_t *v);

static int confc_append_range(da_str *dst,const char *begin,const char *end){
    if(end<=begin){
        return 0;
    }
    return da_add_range(sizeof(char),dst,begin,(size_t)(end-begin));
}

/* 路径变量名允许的字符；首位不能是数字，由调用处判断 */
#define IS_LEGAL(c) (\
    ((c)>='A'&&(c)<='Z')||\
    ((c)>='a'&&(c)<='z')||\
    ((c)>='0'&&(c)<='9')||\
    (c)=='_'\
)

static const char *confc_lookup_home(const char *user,const char *user_end,da_str *name,int *failed){
#ifdef _WIN32
    (void)name;
    (void)failed;
    return user_end==user?getenv("USERPROFILE"):NULL;
#else
    if(user_end==user){
        const char *home=getenv("HOME");
        if(home==NULL||home[0]=='\0'){
            struct passwd *pw=getpwuid(getuid());
            home=pw?pw->pw_dir:NULL;
        }
        return home;
    }

    name->size=0;
    *failed|=confc_append_range(name,user,user_end);
    *failed|=da_add(sizeof(char),name,"");
    if(*failed){
        return NULL;
    }
    struct passwd *pw=getpwnam(name->arr);
    return pw?pw->pw_dir:NULL;
#endif
}

static const char *confc_parse_path_variable(const char *pos,const char *end,const char **var,size_t *var_size){
    const char *next=pos;
    *var=NULL;
    *var_size=0;
    if(*pos!='$'||pos+1>=end){
        return next;
    }

    if(pos[1]=='{'){
        const char *close=pos+2;
        while(close<end&&*close!='}'){
            close++;
        }
        if(close<=pos+2||close>=end||!IS_LEGAL(pos[2])||(pos[2]>='0'&&pos[2]<='9')){
            return next;
        }
        for(const char *p=pos+3;p<close;p++){
            if(!IS_LEGAL(*p)){
                return next;
            }
        }
        *var=pos+2;
        *var_size=(size_t)(close-pos-2);
        return close+1;
    }

    if(!IS_LEGAL(pos[1])||(pos[1]>='0'&&pos[1]<='9')){
        return next;
    }
    const char *p=pos+2;
    while(p<end&&IS_LEGAL(*p)){
        p++;
    }
    *var=pos+1;
    *var_size=(size_t)(p-pos-1);
    return p;
}

static char *confc_test_candidate(const da_str *dir,const char *target,da_str *candidate,int type,int *failed){
    candidate->size=0;
    *failed|=confc_append_range(candidate,dir->arr,dir->arr+dir->size);
    if(dir->arr[dir->size-1]!='/'){
        *failed|=da_add(sizeof(char),candidate,"/");
    }
    *failed|=confc_append_range(candidate,target,target+strlen(target));
    *failed|=da_add(sizeof(char),candidate,"");
    if(*failed){
        return NULL;
    }

    int hit=(access(candidate->arr,R_OK)==0);
    if(hit&&type!=0){
        struct stat status;
        hit=(stat(candidate->arr,&status)==0&&(status.st_mode&(mode_t)type)==(mode_t)type);
    }
    if(!hit){
        return NULL;
    }

    char *ret=candidate->arr;
    candidate->arr=NULL;
    candidate->size=0;
    candidate->real=0;
    return ret;
}

char *confc_find_path(const char *path,const char *target){
    return confc_ex_find_path(path,target,NULL,0);
}
char *confc_ex_find_path(const char *path,const char *target,char **start,int type){
    if(start!=NULL){
        *start=NULL;
    }

    if(target==NULL||target[0]=='\0'){
        return NULL;
    }

    /* target 带 '/' 时本身就是一个路径，不搜索 path */
    int absolute=target[0]=='/';
#ifdef _WIN32
    absolute=absolute||target[0]=='\\'||
        (target[1]==':'&&(target[2]=='/'||target[2]=='\\'));
#endif
    if(absolute){
        if(access(target,R_OK)!=0){
            return NULL;
        }
        if(type!=0){
            struct stat status;
            if(stat(target,&status)!=0||(status.st_mode&(mode_t)type)!=(mode_t)type){
                return NULL;
            }
        }
        size_t size=strlen(target)+1;
        char *copy;
        CONFC_MALLOC(copy,size,return NULL);
        memcpy(copy,target,size);
        return copy;
    }
    if(path==NULL){
        return NULL;
    }

    da_str dir;
    da_init(&dir);
    da_str candidate;
    da_init(&candidate);
    da_str name;
    da_init(&name);

    char *ret=NULL;
    const char *entry=path;
    int failed=0;

    while(ret==NULL&&!failed){
        const char *end=entry;
#ifdef _WIN32
        const char separator=';';
#else
        const char separator=':';
#endif
        while(*end!='\0'&&*end!=separator){
            end++;
        }

        /* 把当前路径项展开到 dir */
        const char *pos=entry;
        dir.size=0;

        if(pos<end&&*pos=='~'){
            const char *user=pos+1;
            const char *user_end=user;
            while(user_end<end&&*user_end!='/'){
                user_end++;
            }

            const char *home=confc_lookup_home(user,user_end,&name,&failed);
            if(home!=NULL&&home[0]!='\0'){
                failed|=confc_append_range(&dir,home,home+strlen(home));
            }else{
                /* 取不到家目录（如用户名不存在）时原样保留 */
                failed|=da_add(sizeof(char),&dir,"~");
                failed|=confc_append_range(&dir,user,user_end);
            }
            pos=user_end;
        }

        while(pos<end){
            const char *var=NULL;
            size_t var_size=0;
            const char *next=confc_parse_path_variable(pos,end,&var,&var_size);

            if(var==NULL){
                /* 其他变量写法、单独的 '$' 一律原样保留 */
                failed|=da_add(sizeof(char),&dir,pos);
                pos++;
                continue;
            }

            name.size=0;
            failed|=confc_append_range(&name,var,var+var_size);
            failed|=da_add(sizeof(char),&name,"");
            const char *value=failed?NULL:getenv(name.arr);
            if(value!=NULL){
                failed|=confc_append_range(&dir,value,value+strlen(value));
            }
            pos=next;
        }

        if(dir.size==0&&end!=entry){
            /* 展开后为空的路径项（如引用了未定义的变量）跳过 */
            if(*end=='\0'){
                break;
            }
            entry=end+1;
            continue;
        }
        if(dir.size==0){
            /* 空路径项表示当前目录 */
            failed|=da_add(sizeof(char),&dir,".");
        }

        if(!failed){
            ret=confc_test_candidate(&dir,target,&candidate,type,&failed);
        }
        if(ret!=NULL){
            if(start!=NULL){
                /* 命中的路径项在 path 里的起点（path 是 const，这里按声明转掉 const） */
                *start=(char *)entry;
            }
            break;
        }

        if(*end=='\0'){
            break;
        }
        entry=end+1;
    }

    da_clear(&dir);
    da_clear(&candidate);
    da_clear(&name);
    return ret;
}

/* 解析 '\' 后面的转义序列
   confc_ex_parse_esc:         返回转义后的单个字符；*n 返回从 str 消费了多少字符（0~3）
   confc_parse_esc:            同 confc_ex_parse_esc，不要消费长度
   confc_ex_parse_esc_unicode: 处理 \uXXXX / \UXXXXXXXX，返回 malloc 的 UTF-8 字符串
                               （调用者 free），*n 返回消费的字符数（5 或 9）；
                               格式不对或码点非法返回 NULL
   confc_parse_esc_unicode:    同 confc_ex_parse_esc_unicode，不要消费长度 */
char confc_parse_esc(const char *str){
    return confc_ex_parse_esc(str,NULL);
}
char confc_ex_parse_esc(const char *str,size_t *n){
    if(n!=NULL){
        *n=0;
    }
    if(str==NULL){
        return '\0';
    }
    if(str[0]=='\0'){
        return '\\';
    }

    /* \xHH：'x' + 1~2 位十六进制 */
    if(str[0]=='x'){
        unsigned value=0;
        size_t count=0;
        for(size_t i=1;i<=2&&str[i]!='\0';i++){
            char c=str[i];
            unsigned d;
            if(c>='0'&&c<='9'){
                d=(unsigned)(c-'0');
            }else if(c>='a'&&c<='f'){
                d=(unsigned)(c-'a'+10);
            }else if(c>='A'&&c<='F'){
                d=(unsigned)(c-'A'+10);
            }else{
                break;
            }
            value=value*16+d;
            count++;
        }
        if(count==0){
            if(n!=NULL){
                *n=1;
            }
            return 'x';
        }
        if(n!=NULL){
            *n=1+count;
        }
        return (char)value;
    }

    /* \NNN：1~3 位八进制 */
    if(str[0]>='0'&&str[0]<='7'){
        unsigned value=0;
        size_t count=0;
        for(size_t i=0;i<3&&str[i]>='0'&&str[i]<='7';i++){
            value=value*8+(unsigned)(str[i]-'0');
            count++;
        }
        if(n!=NULL){
            *n=count;
        }
        return (char)value;
    }

    if(n!=NULL){
        *n=1;
    }
    switch(str[0]){
    case 'a':
        return '\a';
    case 'b':
        return '\b';
    case 'f':
        return '\f';
    case 'n':
        return '\n';
    case 'r':
        return '\r';
    case 't':
        return '\t';
    case 'v':
        return '\v';
    case '\\':
        return '\\';
    case '\'':
        return '\'';
    case '"':
        return '"';
    case '?':
        return '?';
    default:
        return str[0];
    }
}

char *confc_parse_esc_unicode(const char *str){
    return confc_ex_parse_esc_unicode(str,NULL);
}
char *confc_ex_parse_esc_unicode(const char *str,size_t *n){
    if(n!=NULL){
        *n=0;
    }
    if(str==NULL){
        return NULL;
    }

    size_t digits;
    if(str[0]=='u'){
        digits=4;
    }else if(str[0]=='U'){
        digits=8;
    }else{
        return NULL;
    }

    unsigned long code=0;
    for(size_t i=1;i<=digits;i++){
        char c=str[i];
        unsigned d;
        if(c>='0'&&c<='9'){
            d=(unsigned)(c-'0');
        }else if(c>='a'&&c<='f'){
            d=(unsigned)(c-'a'+10);
        }else if(c>='A'&&c<='F'){
            d=(unsigned)(c-'A'+10);
        }else{
            return NULL;
        }
        code=code*16+d;
    }

    if(code>0x10FFFF||(code>=0xD800&&code<=0xDFFF)){
        confc_log_err("confc_ex_parse_esc_unicode: invalid code point 0x%lX\n",code);
        return NULL;
    }

    char *ret;
    CONFC_MALLOC(ret,5,return NULL);
    ret[confc_utf8_encode(code,ret)]='\0';

    if(n!=NULL){
        *n=1+digits;
    }
    return ret;
}

char *confc_parse_esc_all(const char *str){
    return confc_ex_parse_esc_all(str,NULL);
}
char *confc_ex_parse_esc_all(const char *str,size_t *n){
    if(n!=NULL){
        *n=0;
    }
    if(str==NULL||str[0]!='\\'||str[1]=='\0'){
        return NULL;
    }

    if(str[1]=='u'||str[1]=='U'){
        size_t used=0;
        char *r=confc_ex_parse_esc_unicode(&str[1],&used);
        if(r!=NULL&&n!=NULL){
            *n=used+1;
        }
        return r;
    }

    char *r;
    CONFC_MALLOC(r,2,return NULL);
    size_t used=0;
    r[0]=confc_ex_parse_esc(&str[1],&used);
    r[1]='\0';
    if(n!=NULL){
        *n=used+1;
    }
    return r;
}

/* 字符串 -> 整数
   strict=0：遵守 C 规则（0x 十六进制、前导 0 八进制、十进制，末尾可跟 u/l/ul/ull 等后缀）
   strict=1：遵守 TOML 规则（0x/0o/0b/十进制，数字之间允许 '_'，没有 C 后缀）
   *n 返回消费的字符数，*error：0 正常，1 解析完还有剩余字符，2 没能解析出完整值 */
static size_t confc_int_suffix(const char *str,size_t used){
    /* 只认 u、l、ll、ul、lu、ull、llu 这些后缀（大小写均可） */
    size_t i=used;
    while(i-used<3&&(str[i]=='u'||str[i]=='U'||str[i]=='l'||str[i]=='L')){
        i++;
    }
    if(i==used){
        return used;
    }

    char up[4];
    size_t len=i-used;
    for(size_t k=0;k<len;k++){
        char c=str[used+k];
        up[k]=(char)((c>='a'&&c<='z')?(c-'a'+'A'):c);
    }
    up[len]='\0';
    if(strcmp(up,"U")==0||strcmp(up,"L")==0||strcmp(up,"LL")==0||
        strcmp(up,"UL")==0||strcmp(up,"LU")==0||
        strcmp(up,"ULL")==0||strcmp(up,"LLU")==0){
        return i;
    }
    return used;
}

static int64_t confc_parse_toml_int(const char *str,size_t *used,int *complete){
    const char *p=str;
    int neg=0;
    if(*p=='+'||*p=='-'){
        neg=(*p=='-');
        p++;
    }

    int base=10;
    if(p[0]=='0'&&(p[1]=='x'||p[1]=='X')){
        base=16;
        p+=2;
    }else if(p[0]=='0'&&(p[1]=='o'||p[1]=='O')){
        base=8;
        p+=2;
    }else if(p[0]=='0'&&(p[1]=='b'||p[1]=='B')){
        base=2;
        p+=2;
    }

    uint64_t acc=0;
    size_t digits=0;
    int overflow=0;
    int underscore=0;
    while(*p!='\0'){
        char c=*p;
        if(c=='_'){
            /* '_' 只能夹在数字之间 */
            if(digits==0||underscore){
                break;
            }
            underscore=1;
            p++;
            continue;
        }
        int d=-1;
        if(c>='0'&&c<='9'){
            d=c-'0';
        }else if(c>='a'&&c<='f'){
            d=c-'a'+10;
        }else if(c>='A'&&c<='F'){
            d=c-'A'+10;
        }
        if(d<0||d>=base){
            break;
        }
        underscore=0;
        if(acc>(UINT64_MAX-(uint64_t)d)/(uint64_t)base){
            overflow=1;
        }
        acc=acc*(uint64_t)base+(uint64_t)d;
        digits++;
        p++;
    }

    int64_t value=0;
    if(digits>0&&!underscore){
        *used=(size_t)(p-str);
        *complete=1;
        if(neg){
            if(overflow||acc>((uint64_t)INT64_MAX)+1UL){
                *complete=0;
                value=INT64_MIN;
            }else{
                value=(int64_t)(0-acc);
            }
        }else{
            if(overflow||acc>(uint64_t)INT64_MAX){
                *complete=0;
                value=INT64_MAX;
            }else{
                value=(int64_t)acc;
            }
        }
    }
    return value;
}

long confc_str_to_int(const char *str){
    return confc_ex_str_to_int(str,NULL,NULL,0);
}
long confc_ex_str_to_int(const char *str,size_t *n,int *error,int strict){
    if(n!=NULL){
        *n=0;
    }
    if(error!=NULL){
        *error=2;
    }
    if(str==NULL){
        return 0;
    }

    long value=0;
    size_t used=0;
    int complete=0;

    if(!strict){
        errno=0;
        char *end=NULL;
        value=strtol(str,&end,0);
        if(end!=str){
            used=(size_t)(end-str);
            complete=1;
            used=confc_int_suffix(str,used);
            if(errno==ERANGE){
                complete=0;
            }
        }
    }else{
        int64_t parsed=confc_parse_toml_int(str,&used,&complete);
        if(parsed>LONG_MAX||parsed<LONG_MIN){
            complete=0;
            value=parsed>0?LONG_MAX:LONG_MIN;
        }else{
            value=(long)parsed;
        }
    }

    if(n!=NULL){
        *n=used;
    }
    if(error!=NULL){
        *error=complete?((str[used]!='\0')?1:0):2;
    }
    return value;
}

/* 字符串 -> 浮点数
   strict=0：遵守 C 规则（strtod，末尾可跟 f/F/l/L）
   strict=1：遵守 TOML 规则（允许 inf/nan，数字之间允许 '_'，没有后缀、没有十六进制浮点）
   *n 返回消费的字符数，*error 同 confc_ex_str_to_int */
static const char *confc_scan_float_digits(const char *p,size_t *digits,int *has_us,int *bad){
    int underscore=0;
    while(*p!='\0'){
        char c=*p;
        if(c=='_'){
            if(*digits==0||underscore){
                *bad=1;
                break;
            }
            underscore=1;
            *has_us=1;
            p++;
            continue;
        }
        if(c>='0'&&c<='9'){
            underscore=0;
            (*digits)++;
            p++;
            continue;
        }
        break;
    }
    if(*digits==0||underscore){
        *bad=1;
    }
    return p;
}

static double confc_float_without_underscores(const char *str,size_t len,int *complete){
    char *clean=malloc(len+1);
    if(clean==NULL){
        *complete=0;
        return 0.0;
    }

    size_t k=0;
    for(size_t j=0;j<len;j++){
        if(str[j]!='_'){
            clean[k++]=str[j];
        }
    }
    clean[k]='\0';
    double value=strtod(clean,NULL);
    free(clean);
    return value;
}

static double confc_parse_toml_float(const char *str,size_t *used,int *complete){
    const char *p=str;
    int neg=0;
    int has_us=0;
    double value=0.0;
    if(*p=='+'||*p=='-'){
        neg=(*p=='-');
        p++;
    }

    if(strncmp(p,"inf",3)==0){
        value=neg?-INFINITY:INFINITY;
        p+=3;
        *complete=1;
    }else if(strncmp(p,"nan",3)==0){
        value=NAN;
        p+=3;
        *complete=1;
    }else{
        int bad=0;

        /* 整数和小数部分 */
        size_t digits=0;
        p=confc_scan_float_digits(p,&digits,&has_us,&bad);
        if(!bad&&*p=='.'){
            p++;
            size_t fdigits=0;
            p=confc_scan_float_digits(p,&fdigits,&has_us,&bad);
        }

        /* 指数部分；不完整时把 'e' 留作尾随字符 */
        if(!bad&&(*p=='e'||*p=='E')){
            const char *ep=p;
            p++;
            if(*p=='+'||*p=='-'){
                p++;
            }
            size_t edigits=0;
            int ebad=0;
            p=confc_scan_float_digits(p,&edigits,&has_us,&ebad);
            if(ebad){
                p=ep;
            }
        }

        if(!bad){
            /* 语法检查完了，数值交给 strtod，避免自己累加带来的精度偏差 */
            *complete=1;
            if(!has_us){
                value=strtod(str,NULL);
            }else{
                value=confc_float_without_underscores(str,(size_t)(p-str),complete);
            }
        }
    }

    if(*complete){
        *used=(size_t)(p-str);
    }
    return value;
}

double confc_str_to_float(const char *str){
    return confc_ex_str_to_float(str,NULL,NULL,0);
}
double confc_ex_str_to_float(const char *str,size_t *n,int *error,int strict){
    if(n!=NULL){
        *n=0;
    }
    if(error!=NULL){
        *error=2;
    }
    if(str==NULL){
        return 0.0;
    }

    double value=0.0;
    size_t used=0;
    int complete=0;

    if(!strict){
        errno=0;
        char *end=NULL;
        value=strtod(str,&end);
        if(end!=str){
            used=(size_t)(end-str);
            complete=1;
            if(str[used]=='f'||str[used]=='F'||str[used]=='l'||str[used]=='L'){
                used++;
            }
            if(errno==ERANGE){
                complete=0;
            }
        }
    }else{
        value=confc_parse_toml_float(str,&used,&complete);
    }

    if(n!=NULL){
        *n=used;
    }
    if(error!=NULL){
        *error=complete?((str[used]!='\0')?1:0):2;
    }
    return value;
}

/* 字符串 -> 时间戳（Unix 秒）
   支持 TOML 写法：YYYY-MM-DD、YYYY-MM-DD[ Tt]HH:MM:SS、可带 .小数秒，
   以及可选的 Z 或 ±HH:MM 时区；没有时区按 UTC 处理。
   *time_zone 返回相对 UTC 的偏移（秒，东为正）；*n、*error 同前 */
static const char *confc_skip_fraction(const char *p){
    if(*p!='.'){
        return p;
    }

    p++;
    const char *digits=p;
    while(*p>='0'&&*p<='9'){
        p++;
    }
    return p==digits?NULL:p;
}

static const char *confc_parse_time_zone(const char *p,long *tz){
    if(*p=='Z'||*p=='z'){
        *tz=0;
        return p+1;
    }
    if(*p!='+'&&*p!='-'){
        return p;
    }

    long sign=(*p=='-')?-1:1;
    p++;
    if(p[0]<'0'||p[0]>'9'||p[1]<'0'||p[1]>'9'){
        return NULL;
    }
    long oh=(p[0]-'0')*10+(p[1]-'0');
    if(p[2]!=':'){
        return NULL;
    }
    if(p[3]<'0'||p[3]>'9'||p[4]<'0'||p[4]>'9'){
        return NULL;
    }
    long om=(p[3]-'0')*10+(p[4]-'0');
    if(oh>23||om>59){
        return NULL;
    }
    *tz=sign*(oh*3600+om*60);
    return p+5;
}

unsigned long confc_str_to_date(const char *str){
    return confc_ex_str_to_date(str,NULL,NULL,NULL);
}
unsigned long confc_ex_str_to_date(const char *str,long *time_zone,size_t *n,int *error){
    if(n!=NULL){
        *n=0;
    }
    if(error!=NULL){
        *error=2;
    }
    if(time_zone!=NULL){
        *time_zone=0;
    }
    if(str==NULL){
        return 0;
    }

    const char *p=str;
    long year=0,month=0,day=0,hour=0,minute=0,second=0;
    long tz=0;
    size_t used=0;

    do{
        /* YYYY-MM-DD */
        if(p[0]<'0'||p[0]>'9'){
            break;
        }
        if(p[1]<'0'||p[1]>'9'){
            break;
        }
        if(p[2]<'0'||p[2]>'9'){
            break;
        }
        if(p[3]<'0'||p[3]>'9'){
            break;
        }
        year=(p[0]-'0')*1000+(p[1]-'0')*100+(p[2]-'0')*10+(p[3]-'0');
        if(p[4]!='-'){
            break;
        }
        p+=5;

        if(p[0]<'0'||p[0]>'9'||p[1]<'0'||p[1]>'9'){
            break;
        }
        month=(p[0]-'0')*10+(p[1]-'0');
        if(p[2]!='-'){
            break;
        }
        p+=3;

        if(p[0]<'0'||p[0]>'9'||p[1]<'0'||p[1]>'9'){
            break;
        }
        day=(p[0]-'0')*10+(p[1]-'0');
        p+=2;

        /* 可选的时间部分 */
        if(*p=='T'||*p=='t'||*p==' '){
            p++;

            if(p[0]<'0'||p[0]>'9'||p[1]<'0'||p[1]>'9'){
                break;
            }
            hour=(p[0]-'0')*10+(p[1]-'0');
            if(p[2]!=':'){
                break;
            }
            p+=3;

            if(p[0]<'0'||p[0]>'9'||p[1]<'0'||p[1]>'9'){
                break;
            }
            minute=(p[0]-'0')*10+(p[1]-'0');
            if(p[2]!=':'){
                break;
            }
            p+=3;

            if(p[0]<'0'||p[0]>'9'||p[1]<'0'||p[1]>'9'){
                break;
            }
            second=(p[0]-'0')*10+(p[1]-'0');
            p+=2;

            /* 小数秒只消费，不参与时间戳；时区转成相对 UTC 的秒数 */
            const char *next=confc_skip_fraction(p);
            if(next==NULL){
                break;
            }
            p=next;
            next=confc_parse_time_zone(p,&tz);
            if(next==NULL){
                break;
            }
            p=next;
        }

        /* 范围检查 */
        if(month<1||month>12){
            break;
        }
        static const int mdays[12]={31,28,31,30,31,30,31,31,30,31,30,31};
        int leap=((year%4==0&&year%100!=0)||year%400==0);
        int dim=mdays[month-1]+((month==2&&leap)?1:0);
        if(day<1||day>dim){
            break;
        }
        if(hour>23||minute>59||second>60){
            break;
        }

        /* 公历 -> 1970-01-01 起的天数 */
        long y=year-((month<=2)?1:0);
        long era=(y>=0?y:y-399)/400;
        long yoe=y-era*400;
        long doy=(153*(month+((month>2)?-3:9))+2)/5+day-1;
        long doe=yoe*365+yoe/4-yoe/100+doy;
        long days=era*146097+doe-719468;

        long long stamp=(long long)days*86400LL+hour*3600LL+minute*60LL+second-tz;

        used=(size_t)(p-str);
        (void)0;
        if(time_zone!=NULL){
            *time_zone=tz;
        }
        if(n!=NULL){
            *n=used;
        }
        if(error!=NULL){
            *error=(*p!='\0')?1:0;
        }
        return (unsigned long)stamp;
    }while(0);

    return 0;
}

ini_t ini_load(const char *filename){
    ini_t ret={0};
    char *mem=confc_read_file(filename,"ini_load");
    if(mem==NULL){
        return ret;
    }
    ret=ini_load_from_memory(mem);
    free(mem);
    return ret;
}

static void ini_parse_per_line(ini_t *ret,ini_section_t **now_section,const char *file,size_t *i){
#define i (*i)

    da_str key,value;
    da_init(&key);
    da_init(&value);

    while(file[i]==' '){
        i++;
    }
    if(file[i]=='\n'||file[i]=='\r'||file[i]=='\0'){
        return;
    }

    if(file[i]=='['){
        i++;
        while(file[i]==' '){
            i++;
        }
        const char *start=&file[i];
        while(file[i]!=']'&&file[i]!='\r'&&file[i]!='\0'){
            i++;
        }
        da_add_range(sizeof(char),&key,start,(size_t)(&file[i]-start));
        if(file[i]=='\r'||file[i]=='\0'){
            while(file[i]!='\n'&&file[i]!='\0'){
                i++;
            }
            da_clear(&key);
            return;
        }
        while(key.size&&key.arr[key.size-1]==' '){
            key.size--;
        }

        da_add(sizeof(char),&key,"");
        ini_section_t section={.name=key.arr};
        *now_section=ini_add_section(ret,&section);
        da_clear(&key);
        while(file[i]!='\n'&&file[i]!='\0'){
            i++;
        }
        return;
    }else if(file[i]=='#'){
        while(file[i]!='\n'&&file[i]!='\0'){
            i++;
        }
        return;
    }

    const char *key_start=&file[i];
    while(file[i]!='='&&file[i]!='#'&&file[i]!='\r'&&file[i]!='\n'&&file[i]!='\0'){
        i++;
    }
    da_add_range(sizeof(char),&key,key_start,(size_t)(&file[i]-key_start));
    if(key.size==0){
        /* 空键（例如 "=value"）：整行丢弃 */
        while(file[i]!='\n'&&file[i]!='\0'){
            i++;
        }
        da_clear(&key);
        return;
    }
    while(key.arr[key.size-1]==' '){
        key.size--;
    }
    da_add(sizeof(char),&key,"");

    if(file[i]!='='){
        goto L_ADD_PAIR;
    }

    i++;
    while(file[i]==' '){
        i++;
    }
    const char *value_start=&file[i];
    while(file[i]!='#'&&file[i]!='\r'&&file[i]!='\n'&&file[i]!='\0'){
        i++;
    }
    da_add_range(sizeof(char),&value,value_start,(size_t)(&file[i]-value_start));
    while(value.size&&value.arr[value.size-1]==' '){
        value.size--;
    }
    L_ADD_PAIR:
    da_add(sizeof(char),&value,"");

    ini_pair_t pair={.key=key.arr,.value=value.arr};
    if(*now_section==NULL){
        /* 根层的键放在一个名字为 "" 的 section 里；名字由 ini_add_section 复制 */
        ini_section_t section={.name=""};
        *now_section=ini_add_section(ret,&section);
    }
    ini_add_pair(*now_section,&pair);
    da_clear(&key);
    da_clear(&value);

    if(file[i]=='#'){
        while(file[i]!='\n'&&file[i]!='\0'){
            i++;
        }
    }

#undef i
}
ini_t ini_load_from_memory(const char *file){
    ini_t ret={0};
    if(file==NULL){
        return ret;
    }
    ini_section_t *now_section=NULL;

    size_t i=0;
    while(file[i]!='\0'){
        ini_parse_per_line(&ret,&now_section,file,&i);
        if(file[i]!='\0'){
            i++;
        }
    }

    return ret;
}

void ini_unload(ini_t *file){
    if(file==NULL){
        return;
    }
    for(size_t i=0;i<file->section_size;i++){
        free(file->sections[i].name);
        for(size_t j=0;j<file->sections[i].pair_size;j++){
            free(file->sections[i].pairs[j].key);
            free(file->sections[i].pairs[j].value);
        }
        free(file->sections[i].pairs);
    }
    free(file->sections);
    file->sections=NULL;
    file->section_size=0;
}

char *ini_write_to_memory(ini_t *file){
    if(file==NULL){
        confc_log_err("ini_write_to_memory: file is nullptr\n");
        return NULL;
    }

    da_str mem;
    da_init(&mem);

    int failed=0;

    for(size_t i=0;i<file->section_size;i++){
        ini_section_t *section=&file->sections[i];
        if(section->name!=NULL&&section->name[0]!='\0'){
            failed|=da_add(sizeof(char),&mem,"[");
            failed|=confc_append_range(&mem,section->name,section->name+strlen(section->name));
            failed|=da_add(sizeof(char),&mem,"]");
            failed|=da_add(sizeof(char),&mem,"\n");
        }
        for(size_t j=0;j<section->pair_size;j++){
            ini_pair_t *pair=&section->pairs[j];
            if(pair->key!=NULL){
                failed|=confc_append_range(&mem,pair->key,pair->key+strlen(pair->key));
            }
            failed|=da_add(sizeof(char),&mem,"=");
            if(pair->value!=NULL){
                failed|=confc_append_range(&mem,pair->value,pair->value+strlen(pair->value));
            }
            failed|=da_add(sizeof(char),&mem,"\n");
        }
    }

    failed|=da_add(sizeof(char),&mem,"");

    if(failed){
        confc_log_err("ini_write_to_memory: out of memory\n");
        da_clear(&mem);
        return NULL;
    }
    return mem.arr;
}

void ini_write(FILE *fp,ini_t *file){
    if(fp==NULL||file==NULL){
        confc_log_err("ini_write: nullptr argument\n");
        return;
    }

    for(size_t i=0;i<file->section_size;i++){
        ini_section_t *section=&file->sections[i];
        if(section->name!=NULL&&section->name[0]!='\0'){
            fputc('[',fp);
            fputs(section->name,fp);
            fputc(']',fp);
            fputc('\n',fp);
        }
        for(size_t j=0;j<section->pair_size;j++){
            ini_pair_t *pair=&section->pairs[j];
            if(pair->key!=NULL){
                fputs(pair->key,fp);
            }
            fputc('=',fp);
            if(pair->value!=NULL){
                fputs(pair->value,fp);
            }
            fputc('\n',fp);
        }
    }
}

#if CONFC_POSIX_IO

static int ini_write_pieces(int fd,const char **piece,const size_t *size,size_t count){
    for(size_t k=0,off=0;k<count;){
        if(off==size[k]){
            k++;
            off=0;
            continue;
        }
        ssize_t got=write(fd,piece[k]+off,size[k]-off);
        if(got<=0){
            if(got==-1&&errno==EINTR){
                continue;
            }
            return 1;
        }
        off+=(size_t)got;
    }
    return 0;
}

void ini_write_fd(int fd,ini_t *file){
    if(file==NULL){
        confc_log_err("ini_write_fd: file is nullptr\n");
        return;
    }

    for(size_t i=0;i<file->section_size;i++){
        ini_section_t *section=&file->sections[i];

        if(section->name!=NULL&&section->name[0]!='\0'){
            const char *piece[3]={"[",section->name,"]\n"};
            size_t size[3]={1,strlen(section->name),2};

            if(ini_write_pieces(fd,piece,size,3)!=0){
                return;
            }
        }

        for(size_t j=0;j<section->pair_size;j++){
            ini_pair_t *pair=&section->pairs[j];
            const char *piece[4]={pair->key?pair->key:"","=",pair->value?pair->value:"","\n"};
            size_t size[4]={strlen(piece[0]),1,strlen(piece[2]),1};

            if(ini_write_pieces(fd,piece,size,4)!=0){
                return;
            }
        }
    }
}

#endif

ini_section_t *ini_add_section(ini_t *file,ini_section_t *section){
    if(file==NULL||section==NULL){
        confc_log_err("ini_add_section: nullptr argument\n");
        return NULL;
    }

    const char *src_name=section->name?section->name:"";
    char *name;
    CONFC_MALLOC(name,(strlen(src_name)+1),return NULL);
    strcpy(name,src_name);
    ini_section_t sec=*section;
    sec.name=name;

    if(file->section_size==0){
        file->sections=malloc(sizeof(ini_section_t));
        if(!file->sections){
            confc_log_err("ini_add_section: malloc %zu bytes failed: %s\n",sizeof(ini_section_t),strerror(errno));
            free(name);
            return NULL;
        }
        memcpy(&file->sections[0],&sec,sizeof(ini_section_t));
        file->section_size++;
        return &file->sections[0];
    }

    size_t l=0,r=file->section_size-1;
    size_t mid=l+(r-l)/2;
    while(l<=r&&r!=(size_t)-1){
        mid=l+(r-l)/2;
        int res=strcmp(file->sections[mid].name,sec.name);
        if(res==0){
            for(size_t i=0;i<sec.pair_size;i++){
                ini_add_pair(&file->sections[mid],&sec.pairs[i]);
            }
            free(name);
            return &file->sections[mid];
        }else if(res<0){
            l=mid+1;
        }else{
            r=mid-1;
        }
    }
    ini_section_t *sections;
    CONFC_REALLOC(sections,file->sections,((file->section_size+1)*sizeof(ini_section_t)),free(name); return NULL);
    file->sections=sections;
    memmove(&file->sections[l+1],&file->sections[l],(file->section_size-l)*sizeof(ini_section_t));
    memcpy(&file->sections[l],&sec,sizeof(ini_section_t));
    file->section_size++;

    return &file->sections[l];
}

void ini_add_pair(ini_section_t *section,ini_pair_t *pair){
    if(section==NULL||pair==NULL){
        confc_log_err("ini_add_pair: nullptr argument\n");
        return;
    }

    const char *src_key=pair->key?pair->key:"";
    const char *src_value=pair->value?pair->value:"";
    ini_pair_t p=*pair;
    p.key=malloc(strlen(src_key)+1);
    if(!p.key){
        confc_log_err("ini_add_pair: malloc %zu bytes failed: %s\n",(size_t)(strlen(src_key)+1),strerror(errno));
        return;
    }
    strcpy(p.key,src_key);
    p.value=malloc(strlen(src_value)+1);
    if(!p.value){
        confc_log_err("ini_add_pair: malloc %zu bytes failed: %s\n",(size_t)(strlen(src_value)+1),strerror(errno));
        free(p.key);
        return;
    }
    strcpy(p.value,src_value);

    if(section->pair_size==0){
        section->pairs=malloc(sizeof(ini_pair_t));
        if(!section->pairs){
            confc_log_err("ini_add_pair: malloc %zu bytes failed: %s\n",sizeof(ini_pair_t),strerror(errno));
            free(p.key);
            free(p.value);
            return;
        }
        memcpy(&section->pairs[0],&p,sizeof(ini_pair_t));
        section->pair_size++;
        return;
    }

    size_t l=0,r=section->pair_size-1;
    size_t mid=l+(r-l)/2;
    while(l<=r&&r!=(size_t)-1){
        mid=l+(r-l)/2;
        int res=strcmp(section->pairs[mid].key,p.key);
        if(res==0){
            free(section->pairs[mid].key);
            free(section->pairs[mid].value);
            memcpy(&section->pairs[mid],&p,sizeof(ini_pair_t));
            return;
        }else if(res<0){
            l=mid+1;
        }else{
            r=mid-1;
        }
    }
    ini_pair_t *pairs;
    CONFC_REALLOC(pairs,section->pairs,((section->pair_size+1)*sizeof(ini_pair_t)),free(p.key); free(p.value); return);
    section->pairs=pairs;
    memmove(&section->pairs[l+1],&section->pairs[l],(section->pair_size-l)*sizeof(ini_pair_t));
    memcpy(&section->pairs[l],&p,sizeof(ini_pair_t));
    section->pair_size++;
}

int ini_del_section(ini_t *file,const char *section){
    if(file==NULL||section==NULL){
        return 1;
    }
    if(file->section_size==0){
        return 1;
    }

    size_t l=0,r=file->section_size-1;
    size_t mid=l+(r-l)/2;
    while(l<=r&&r!=(size_t)-1){
        mid=l+(r-l)/2;
        int res=strcmp(file->sections[mid].name,section);
        if(res==0){
            break;
        }else if(res<0){
            l=mid+1;
        }else{
            r=mid-1;
        }
    }
    if(l>r||r==(size_t)-1){
        return 1;
    }

    ini_section_t *now=&file->sections[mid];
    for(size_t i=0;i<now->pair_size;i++){
        free(now->pairs[i].key);
        free(now->pairs[i].value);
    }
    free(now->pairs);
    free(now->name);

    memmove(&file->sections[mid],&file->sections[mid+1],(file->section_size-mid-1)*sizeof(ini_section_t));
    file->section_size--;
    ini_section_t *sections=realloc(file->sections,file->section_size*sizeof(ini_section_t));
    if(!sections&&file->section_size){
        confc_log_err("ini_del_section: realloc %zu bytes failed: %s\n",(size_t)(file->section_size*sizeof(ini_section_t)),strerror(errno));
    }else{
        file->sections=sections;
    }

    return 0;
}

int ini_del_pair(ini_t *file,const char *section,const char *key){
    if(file==NULL||section==NULL||key==NULL){
        return 1;
    }
    ini_section_t *sec=ini_lookup_section(file,section);
    if(sec==NULL){
        return 1;
    }
    return ini_del_pair_from_section(sec,key);
}

int ini_del_pair_from_section(ini_section_t *section,const char *key){
    if(section==NULL||key==NULL){
        return 1;
    }
    if(section->pair_size==0){
        return 2;
    }

    size_t l=0,r=section->pair_size-1;
    size_t mid=l+(r-l)/2;
    while(l<=r&&r!=(size_t)-1){
        mid=l+(r-l)/2;
        int res=strcmp(section->pairs[mid].key,key);
        if(res==0){
            break;
        }else if(res<0){
            l=mid+1;
        }else{
            r=mid-1;
        }
    }
    if(l>r||r==(size_t)-1){
        return 2;
    }

    free(section->pairs[mid].key);
    free(section->pairs[mid].value);

    memmove(&section->pairs[mid],&section->pairs[mid+1],(section->pair_size-mid-1)*sizeof(ini_pair_t));
    section->pair_size--;
    ini_pair_t *pairs=realloc(section->pairs,section->pair_size*sizeof(ini_pair_t));
    if(!pairs&&section->pair_size){
        confc_log_err("ini_del_pair_from_section: realloc %zu bytes failed: %s\n",(size_t)(section->pair_size*sizeof(ini_pair_t)),strerror(errno));
    }else{
        section->pairs=pairs;
    }

    return 0;
}

const char *ini_find(ini_t *file,const char *key){
    if(file==NULL||key==NULL){
        return NULL;
    }

    da_str sec;
    da_init(&sec);
    const char *ret=NULL;

    /* 从最后一个 '.' 往前试：前缀当 section 名，后缀当键名。
       section 名本身可以带 '.'（如 [a.b]），所以先试最深的拆分 */
    const char *dot=key+strlen(key);
    while(dot>key){
        dot--;
        if(*dot!='.'){
            continue;
        }

        sec.size=0;
        int failed=0;
        failed|=confc_append_range(&sec,key,dot);
        failed|=da_add(sizeof(char),&sec,"");
        if(failed){
            break;
        }

        ini_section_t *s=ini_lookup_section(file,sec.arr);
        if(s!=NULL){
            ret=ini_lookup_from_section(s,dot+1);
            if(ret!=NULL){
                break;
            }
        }
    }
    da_clear(&sec);

    if(ret!=NULL){
        return ret;
    }
    /* 都不命中：整个 key 也许是根层的键（键名本身可以带 '.'） */
    return ini_lookup(file,"",key);
}

const char *ini_lookup(ini_t *file,const char *section,const char *key){
    ini_section_t *sec=ini_lookup_section(file,section);
    if(sec==NULL){
        return NULL;
    }
    return ini_lookup_from_section(sec,key);
}

ini_section_t *ini_lookup_section(ini_t *file,const char *name){
    if(file==NULL||name==NULL||file->section_size==0){
        return NULL;
    }

    size_t l=0,r=file->section_size-1;
    while(l<=r&&r!=(size_t)-1){
        size_t mid=l+(r-l)/2;
        int res=strcmp(file->sections[mid].name,name);
        if(res==0){
            return &file->sections[mid];
        }else if(res<0){
            l=mid+1;
        }else{
            r=mid-1;
        }
    }
    return NULL;
}

const char *ini_lookup_from_section(ini_section_t *section,const char *key){
    if(section==NULL||key==NULL||section->pair_size==0){
        return NULL;
    }

    size_t l=0,r=section->pair_size-1;
    size_t mid=l+(r-l)/2;
    while(l<=r&&r!=(size_t)-1){
        mid=l+(r-l)/2;
        int res=strcmp(section->pairs[mid].key,key);
        if(res==0){
            return section->pairs[mid].value;
        }else if(res<0){
            l=mid+1;
        }else{
            r=mid-1;
        }
    }
    return NULL;
}





toml_t toml_load(const char *filename){
    toml_t ret={NULL};
    char *mem=confc_read_file(filename,"toml_load");
    if(mem==NULL){
        return ret;
    }
    ret=toml_load_from_memory(mem);
    free(mem);
    return ret;
}


static int toml_skip_line_continuation(const char *file,size_t *i){
    size_t j=*i+1;
    while(file[j]==' '||file[j]=='\t'||file[j]=='\r'){
        j++;
    }
    if(file[j]!='\n'){
        return 0;
    }

    j++;
    while(file[j]==' '||file[j]=='\t'||file[j]=='\r'||file[j]=='\n'){
        j++;
    }
    *i=j;
    return 1;
}

/* 解析一个字符串字面量（基本/字面量/多行），返回 confc_string_t，失败返回 NULL */
static confc_type_t *toml_parse_string(const char *file,size_t *i){
#define i (*i)

    if(file[i]!='\"'&&file[i]!='\''){
        return NULL;
    }

    da_str value;
    da_init(&value);

    char q=file[i];
    int literal=(q=='\'');
    int multiline=0;

    if(file[i]==q&&file[i+1]==q&&file[i+2]==q&&file[i]!='\0'){
        multiline=1;
        i+=3;
        /* 开头的换行不算内容 */
        if(file[i]=='\r'){
            i++;
        }
        if(file[i]=='\n'){
            i++;
        }
    }else{
        i++;
    }

    while(file[i]!='\0'){
        if(multiline){
            if(file[i]==q&&file[i+1]==q&&file[i+2]==q){
                i+=3;
                break;
            }
        }else if(file[i]==q){
            i++;
            break;
        }

        if(!literal&&file[i]=='\\'){
            /* 多行基本字符串的行尾反斜杠：吞掉换行及其后所有空白 */
            if(multiline&&toml_skip_line_continuation(file,&i)){
                continue;
            }
            size_t n=0;
            char *r=confc_ex_parse_esc_all(&file[i],&n);
            if(r==NULL){
                i++;
                continue;
            }
            da_add_range(sizeof(char),&value,r,strlen(r));
            free(r);
            i+=n;
            continue;
        }

        /* 单行字符串里不允许裸换行 */
        if(!multiline&&(file[i]=='\n'||file[i]=='\r')){
            break;
        }

        da_add(sizeof(char),&value,&file[i]);
        i++;
    }

    da_add(sizeof(char),&value,"");
    if(value.arr==NULL){
        confc_log_err("toml_parse_string: out of memory\n");
        return NULL;
    }

    confc_string_t *str;
    CONFC_MALLOC(str,sizeof(confc_string_t),da_clear(&value); return NULL);
    str->tp=CONFC_STRING;
    str->str=value.arr;

    return (confc_type_t *)str;

#undef i
}

/* 值解析到这儿就算结束了：后面只剩空白、注释、行尾或数组/内联表的分隔符 */
#define toml_value_end(c) ((c)=='\0'||(c)=='\n'||(c)=='\r'||(c)==' '||(c)=='\t'||(c)=='#'||(c)==','||(c)==']'||(c)=='}')

/* 解析一个值：字符串、数组、内联表、布尔、日期、整数、浮点 */
static confc_type_t *toml_parse_value(const char *file,size_t *i){
#define i (*i)

    /* 字符串 */
    if(file[i]=='\"'||file[i]=='\''){
        return toml_parse_string(file,&i);
    }

    /* 内联表 */
    if(file[i]=='{'){
        return toml_parse_inline_table(file,&i);
    }

    /* 数组 */
    if(file[i]=='['){
        confc_array_t *arr;
        CONFC_MALLOC(arr,sizeof(confc_array_t),return NULL);
        arr->tp=CONFC_ARRAY;
        arr->items=NULL;
        arr->size=0;

        toml_parse_array(arr,file,&i);
        return (confc_type_t *)arr;
    }

    /* 布尔 */
    if(strncmp(&file[i],"true",4)==0&&toml_value_end(file[i+4])){
        confc_boolean_t *b;
        CONFC_MALLOC(b,sizeof(confc_boolean_t),return NULL);
        b->tp=CONFC_BOOLEAN;
        b->v=1;
        i+=4;
        return (confc_type_t *)b;
    }
    if(strncmp(&file[i],"false",5)==0&&toml_value_end(file[i+5])){
        confc_boolean_t *b;
        CONFC_MALLOC(b,sizeof(confc_boolean_t),return NULL);
        b->tp=CONFC_BOOLEAN;
        b->v=0;
        i+=5;
        return (confc_type_t *)b;
    }

    /* 日期是 YYYY-...，本地时间（07:32:00）暂时不支持；这两种都不当数字解析 */
    int date_like=0;
    if(file[i]>='0'&&file[i]<='9'&&file[i+1]>='0'&&file[i+1]<='9'&&file[i+2]>='0'&&file[i+2]<='9'&&file[i+3]>='0'&&file[i+3]<='9'&&file[i+4]=='-'){
        date_like=1;

        size_t n=0;
        int err=0;
        long tz=0;
        unsigned long stamp=confc_ex_str_to_date(&file[i],&tz,&n,&err);
        if(err!=2&&n>0&&toml_value_end(file[i+n])){
            confc_datetime_t *dt;
            CONFC_MALLOC(dt,sizeof(confc_datetime_t),return NULL);
            dt->tp=CONFC_DATETIME;
            dt->time=stamp;
            dt->offset=tz;
            i+=n;
            return (confc_type_t *)dt;
        }
    }
    if(file[i]>='0'&&file[i]<='9'&&file[i+1]>='0'&&file[i+1]<='9'&&file[i+2]==':'){
        date_like=1;
    }
    if(date_like){
        return NULL;
    }

    size_t n=0;
    int err=0;

    /* 整数 */
    /* Windows 的 long 只有 32 位，RGBA 整数也可能超过 LONG_MAX。 */
    int complete=0;
    int64_t iv=confc_parse_toml_int(&file[i],&n,&complete);
    if(complete&&n>0&&toml_value_end(file[i+n])){
        confc_integer_t *it;
        CONFC_MALLOC(it,sizeof(confc_integer_t),return NULL);
        it->tp=CONFC_INTEGER;
        it->v=iv;
        i+=n;
        return (confc_type_t *)it;
    }

    /* 浮点（含 inf / nan） */
    double fv=confc_ex_str_to_float(&file[i],&n,&err,1);
    if(err!=2&&n>0&&toml_value_end(file[i+n])){
        confc_float_t *ft;
        CONFC_MALLOC(ft,sizeof(confc_float_t),return NULL);
        ft->tp=CONFC_FLOAT;
        ft->v=fv;
        i+=n;
        return (confc_type_t *)ft;
    }

    return NULL;

#undef i
}

/* 解析一个数组，元素交给 toml_parse_value（所以数组里可以再套数组） */
static void toml_parse_array(confc_array_t *arr,const char *file,size_t *i){
#define i (*i)

    if(file[i]!='['){
        return;
    }
    i++;

    for(;;){
        /* 跳过空白、元素之间的逗号和注释 */
        while(file[i]==' '||file[i]=='\t'||file[i]=='\r'||file[i]=='\n'||file[i]==','){
            i++;
        }
        if(file[i]=='#'){
            while(file[i]!='\0'&&file[i]!='\n'){
                i++;
            }
            continue;
        }
        if(file[i]=='\0'||file[i]==']'){
            break;
        }

        confc_type_t *v=toml_parse_value(file,&i);
        if(v==NULL){
            break;
        }

        if(confc_array_append(arr,v)!=0){
            confc_free_value(v);
            break;
        }
    }

    if(file[i]==']'){
        i++;
    }

#undef i
}

static confc_table_t *toml_new_table(void){
    confc_table_t *table;
    CONFC_MALLOC(table,sizeof(confc_table_t),return NULL);
    table->tp=CONFC_TABLE;
    table->pairs=NULL;
    table->size=0;
    return table;
}

/* 二分查找键等于 seg[0..len) 的 pair（seg 不必以 '\0' 结尾） */

/* 从 table 沿 seg 往下走一层：子表不存在时新建；
   子是数组表时取最后一个元素（[a.b] 跟在 [[a]] 后面的语义）。
   走不下去（被非表值占住、OOM 等）返回 NULL */
static confc_table_t *toml_descend(confc_table_t *table,const char *seg){
    if(table==NULL){
        return NULL;
    }
    confc_type_t *v=confc_table_get(table,seg,strlen(seg));
    if(v==NULL){
        confc_table_t *sub=toml_new_table();
        if(sub==NULL){
            return NULL;
        }
        if(confc_add_pair(table,seg,(confc_type_t *)sub)!=0){
            return NULL;
        }
        return sub;
    }
    if(*v==CONFC_TABLE){
        return (confc_table_t *)v;
    }
    if(*v==CONFC_ARRAY_OF_TABLES){
        confc_array_t *arr=(confc_array_t *)v;
        if(arr->size==0||arr->items==NULL){
            return NULL;
        }
        confc_type_t *last=arr->items[arr->size-1];
        if(last==NULL||*last!=CONFC_TABLE){
            return NULL;
        }
        return (confc_table_t *)last;
    }
    return NULL;
}

/* 引号内的点属于段名；裸段可直接从输入复制。 */
static char *toml_parse_segment(const char *file,size_t *i){
    if(file[*i]=='"'||file[*i]=='\''){
        confc_string_t *s=(confc_string_t *)toml_parse_string(file,i);
        if(s==NULL){
            return NULL;
        }
        char *seg=s->str;
        free(s);
        return seg;
    }

    const char *start=file+*i;
    size_t len=strcspn(start,".]= \t\r\n#");
    *i+=len;
    if(len==0){
        return NULL;
    }
    char *seg;
    CONFC_MALLOC(seg,len+1,return NULL);
    memcpy(seg,start,len);
    seg[len]='\0';
    return seg;
}

typedef darray_t(char *) toml_segments_t;

/* 内联表允许点号两侧换行，普通键和表头只允许空格和制表符。 */
static int toml_parse_key(const char *file,size_t *i,toml_segments_t *segs,int multiline){
    const char *space=multiline?" \t\r\n":" \t";
    for(;;){
        *i+=strspn(file+*i,space);
        char *seg=toml_parse_segment(file,i);
        if(seg==NULL){
            return 1;
        }
        if(da_add(sizeof(char *),segs,&seg)!=0){
            confc_log_err("toml_parse_key: out of memory\n");
            free(seg);
            return 1;
        }
        *i+=strspn(file+*i,space);
        if(file[*i]!='.'){
            return 0;
        }
        (*i)++;
    }
}

static void toml_free_segments(toml_segments_t *segs){
    for(size_t k=0;k<segs->size;k++){
        free(segs->arr[k]);
    }
    da_clear(segs);
}

static confc_table_t *toml_key_parent(confc_table_t *table,const toml_segments_t *segs){
    for(size_t k=0;table!=NULL&&k+1<segs->size;k++){
        table=toml_descend(table,segs->arr[k]);
    }
    return table;
}

/* 值的所有权在成功和失败时都由本函数接管。 */
static int toml_set_value(confc_table_t *table,const toml_segments_t *segs,confc_type_t *value){
    table=toml_key_parent(table,segs);
    if(table==NULL){
        confc_free_value(value);
        return 1;
    }
    return confc_add_pair(table,segs->arr[segs->size-1],value);
}

/* 解析内联表 { key = value,... }；键支持 dotted key，值递归交给 toml_parse_value */
static confc_type_t *toml_parse_inline_table(const char *file,size_t *i){
#define i (*i)
    confc_table_t *table=toml_new_table();
    if(table==NULL){
        return NULL;
    }
    i++;

    for(;;){
        i+=strspn(file+i," \t\r\n");
        if(file[i]=='}'){
            i++;
            return (confc_type_t *)table;
        }

        toml_segments_t segs;
        da_init(&segs);
        int failed=toml_parse_key(file,&i,&segs,1);
        if(!failed&&file[i]=='='){
            i++;
            i+=strspn(file+i," \t\r\n");
            confc_type_t *value=toml_parse_value(file,&i);
            failed=value==NULL||toml_set_value(table,&segs,value);
        }else{
            failed=1;
        }
        toml_free_segments(&segs);
        if(failed){
            confc_free_value((confc_type_t *)table);
            return NULL;
        }

        i+=strspn(file+i," \t\r\n");
        if(file[i]==','){
            i++;
            continue;
        }
        if(file[i]=='}'){
            i++;
            return (confc_type_t *)table;
        }
        confc_free_value((confc_type_t *)table);
        return NULL;
    }

#undef i
}

static int toml_parse_header_end(const char *file,size_t *i,int aot){
    if(file[*i]!=']'){
        return 1;
    }
    (*i)++;
    if(aot){
        if(file[*i]!=']'){
            return 1;
        }
        (*i)++;
    }
    return 0;
}

static confc_table_t *toml_append_array_table(confc_table_t *cur,char *last,confc_type_t *exist){
    if(exist==NULL){
        confc_array_t *arr=malloc(sizeof(confc_array_t));
        if(arr!=NULL){
            arr->tp=CONFC_ARRAY_OF_TABLES;
            arr->items=NULL;
            arr->size=0;
            confc_add_pair(cur,last,(confc_type_t *)arr);
            exist=confc_table_get(cur,last,strlen(last));
        }
    }

    if(exist!=NULL&&*exist==CONFC_ARRAY_OF_TABLES){
        /* [[name]]：往数组表里追加一个新元素 */
        confc_array_t *arr=(confc_array_t *)exist;
        confc_table_t *elem=toml_new_table();
        if(elem!=NULL){
            confc_type_t **items=realloc(arr->items,(arr->size+1)*sizeof(confc_type_t *));
            if(items!=NULL){
                arr->items=items;
                arr->items[arr->size++]=(confc_type_t *)elem;
                return elem;
            }else{
                confc_log_err("toml_parse_per_pair: realloc %zu bytes failed: %s\n",(size_t)((arr->size+1)*sizeof(confc_type_t *)),strerror(errno));
                confc_free_value((confc_type_t *)elem);
            }
        }
    }else if(exist!=NULL){
        confc_log_err("toml_parse_per_pair: \"%s\" already exists as a non-array value\n",last);
    }
    return NULL;
}

static confc_table_t *toml_open_table(confc_table_t *cur,char *last,confc_type_t *exist){
    if(exist==NULL){
        confc_table_t *sub=toml_new_table();
        if(sub!=NULL){
            confc_add_pair(cur,last,(confc_type_t *)sub);
            exist=confc_table_get(cur,last,strlen(last));
        }
    }
    if(exist!=NULL&&*exist==CONFC_TABLE){
        /* 重复表头：合并进已有的表，键按后写覆盖 */
        return (confc_table_t *)exist;
    }
    if(exist!=NULL){
        confc_log_err("toml_parse_per_pair: \"%s\" already exists as a non-table value\n",last);
    }
    return NULL;
}

static confc_table_t *toml_header_target(confc_table_t *root,const toml_segments_t *segs,int aot){
    confc_table_t *cur=toml_key_parent(root,segs);
    if(cur==NULL){
        return NULL;
    }

    char *last=segs->arr[segs->size-1];
    confc_type_t *exist=confc_table_get(cur,last,strlen(last));
    if(aot){
        return toml_append_array_table(cur,last,exist);
    }
    return toml_open_table(cur,last,exist);
}

static void toml_parse_per_pair(confc_table_t *ret,confc_table_t **now_table,int *now_detached,const char *file,size_t *i){
    *i+=strspn(file+*i," \t\r\n");
    if(file[*i]=='#'||file[*i]=='\0'){
        *i+=strcspn(file+*i,"\n");
        return;
    }

    int header=file[*i]=='[';
    int aot=header&&file[*i+1]=='[';
    if(header){
        *i+=aot?2:1;
    }
    toml_segments_t segs;
    da_init(&segs);
    int bad=toml_parse_key(file,i,&segs,0);
    if(header){
        /* 释放上一个没接进树的临时表 */
        if(*now_detached){
            confc_free_value((confc_type_t *)*now_table);
            *now_table=NULL;
            *now_detached=0;
        }

        confc_table_t *target=NULL;
        if(!bad&&toml_parse_header_end(file,i,aot)==0){
            target=toml_header_target(ret,&segs,aot);
        }else{
            confc_log_err("toml_parse_per_pair: bad table header\n");
        }

        if(target==NULL){
            /* 接不进树：这一段里的键值先收进一个脱离的临时表，下一个表头时释放 */
            *now_table=toml_new_table();
            *now_detached=(*now_table!=NULL);
        }else{
            *now_table=target;
            *now_detached=0;
        }
    }else if(!bad&&file[*i]=='='){
        (*i)++;
        *i+=strspn(file+*i," \t");
        confc_type_t *value=toml_parse_value(file,i);
        if(value!=NULL){
            toml_set_value(*now_table,&segs,value);
        }
    }

    *i+=strcspn(file+*i,"\n");
    toml_free_segments(&segs);
}

toml_t toml_load_from_memory(const char *file){
    toml_t ret={NULL};
    if(file==NULL){
        return ret;
    }

    /* 根是一张表：表头出现之前的键值直接放进它 */
    confc_type_t *root=confc_new_node(sizeof(confc_table_t),CONFC_TABLE);
    if(root==NULL){
        return ret;
    }
    confc_table_t *now_table=(confc_table_t *)root;
    int now_detached=0;
    size_t i=0;
    while(file[i]!='\0'){
        size_t before=i;
        toml_parse_per_pair((confc_table_t *)root,&now_table,&now_detached,file,&i);
        if(i==before){
            i++;   /* 保证一定前进，避免死循环 */
        }
    }

    /* 收尾：释放最后一个脱离树的临时表（如果有） */
    if(now_detached){
        confc_free_value((confc_type_t *)now_table);
    }

    ret.root=root;
    return ret;
}



/* seg[0..len) 必须是十进制下标；越界或含非数字字符返回 NULL */



/* ---------- YAML ---------- */


/* value 的所有权交给序列；失败时释放 value */

/* key 会被拷贝；value 的所有权交给映射（重复键覆盖旧值，失败也会释放 value） */


/* seg[0..len) 必须是十进制下标；越界或含非数字字符返回 NULL */








static int yaml_is_space(char c){
    return c==' '||c=='\t';
}

/* 找下一个内容行：跳过空行和整行注释，*pos 指向第一个非空白字符 */
static int yaml_peek_line(const char *file,size_t *i,size_t *pos,int *indent){
#define i (*i)

    size_t j=i;
    for(;;){
        size_t k=j;
        int ind=0;
        while(yaml_is_space(file[k])){
            k++;
            ind++;
        }
        if(file[k]=='\r'){
            k++;
        }
        if(file[k]=='\n'){
            j=k+1;
            continue;
        }
        if(file[k]=='\0'){
            return 0;
        }
        if(file[k]=='#'){
            while(file[k]!='\0'&&file[k]!='\n'){
                k++;
            }
            if(file[k]=='\n'){
                k++;
            }
            j=k;
            continue;
        }
        *pos=k;
        *indent=ind;
        return 1;
    }

#undef i
}

static int yaml_at_eol(const char *file,size_t pos){
    char c=file[pos];
    return c=='\0'||c=='\r'||c=='\n'||c=='#';
}

/* 跳过行尾空白、注释和换行；块标量之后已经在下一行行首时不做任何事 */
static void yaml_finish_line(const char *file,size_t *i){
#define i (*i)

    if(i>0&&file[i-1]=='\n'){
        return;
    }
    while(yaml_is_space(file[i])){
        i++;
    }
    if(file[i]=='#'){
        while(file[i]!='\0'&&file[i]!='\n'){
            i++;
        }
    }
    if(file[i]=='\r'){
        i++;
    }
    if(file[i]=='\n'){
        i++;
    }

#undef i
}

static int yaml_column(const char *file,size_t pos){
    size_t k=pos;
    while(k>0&&file[k-1]!='\n'){
        k--;
    }
    return (int)(pos-k);
}

static void yaml_trim_right(da_str *text){
    while(text->size>0&&(text->arr[text->size-1]==' '||text->arr[text->size-1]=='\t')){
        text->size--;
    }
}

static int yaml_is_seq_entry(const char *file,size_t pos){
    if(file[pos]!='-'){
        return 0;
    }
    char c=file[pos+1];
    return c=='\0'||c=='\r'||c=='\n'||c==' '||c=='\t';
}

/* 这一行是不是 "key:" 形式的映射条目；只看引号/标签之外的 ':' + 空白 */
static int yaml_is_key_at(const char *file,size_t pos){
    size_t j=pos;
    if(file[j]=='['||file[j]=='{'){
        return 0;   /* 流式集合，不是键 */
    }
    if(file[j]=='\"'||file[j]=='\''){
        char q=file[j];
        j++;
        while(file[j]!='\0'&&file[j]!='\n'){
            if(file[j]==q){
                if(q=='\''&&file[j+1]=='\''){
                    j+=2;
                    continue;
                }
                j++;
                break;
            }
            if(q=='\"'&&file[j]=='\\'&&file[j+1]!='\0'&&file[j+1]!='\n'){
                j+=2;
                continue;
            }
            j++;
        }
        if(j==0||file[j-1]!=q){
            return 0;   /* 引号没闭合 */
        }
    }else{
        while(file[j]!='\0'&&file[j]!='\n'&&file[j]!='\r'){
            if(file[j]==':'&&(file[j+1]==' '||file[j+1]=='\t'||file[j+1]=='\0'||
                file[j+1]=='\n'||file[j+1]=='\r')){
                break;
            }
            if(file[j]=='#'&&(j==pos||file[j-1]==' '||file[j-1]=='\t')){
                return 0;   /* 先遇到注释 */
            }
            j++;
        }
    }
    while(file[j]==' '||file[j]=='\t'){
        j++;
    }
    return file[j]==':'&&(file[j+1]==' '||file[j+1]=='\t'||file[j+1]=='\0'||
        file[j+1]=='\n'||file[j+1]=='\r');
}

static void yaml_skip_flow_space(const char *file,size_t *i){
#define i (*i)

    for(;;){
        char c=file[i];
        if(yaml_is_space(c)||c=='\r'||c=='\n'){
            i++;
            continue;
        }
        if(c=='#'){
            while(file[i]!='\0'&&file[i]!='\n'){
                i++;
            }
            continue;
        }
        break;
    }

#undef i
}

static int yaml_text_is(const char *str,size_t len,const char *lit){
    return strlen(lit)==len&&memcmp(str,lit,len)==0;
}

static int yaml_parse_plain_int(const char *str,size_t len,long *out){
    size_t k=0;
    int neg=0;
    if(k<len&&(str[k]=='+'||str[k]=='-')){
        neg=(str[k]=='-');
        k++;
    }

    int base=10;
    if(k+1<len&&str[k]=='0'&&(str[k+1]=='x'||str[k+1]=='X')){
        base=16;
        k+=2;
    }else if(k+1<len&&str[k]=='0'&&(str[k+1]=='o'||str[k+1]=='O')){
        base=8;
        k+=2;
    }

    unsigned long acc=0;
    int overflow=0;
    size_t digits=0;
    while(k<len){
        char c=str[k];
        int d=-1;
        if(c>='0'&&c<='9'){
            d=c-'0';
        }else if(base==16&&c>='a'&&c<='f'){
            d=c-'a'+10;
        }else if(base==16&&c>='A'&&c<='F'){
            d=c-'A'+10;
        }
        if(d<0||d>=base){
            return 0;
        }
        if(acc>(~(unsigned long)0-(unsigned long)d)/(unsigned long)base){
            overflow=1;
        }
        acc=acc*(unsigned long)base+(unsigned long)d;
        digits++;
        k++;
    }

    if(digits==0||overflow){
        return 0;
    }
    if(neg){
        if(acc>(unsigned long)LONG_MAX+1UL){
            return 0;
        }
        *out=(long)(0-acc);
    }else{
        if(acc>(unsigned long)LONG_MAX){
            return 0;
        }
        *out=(long)acc;
    }
    return 1;
}

static int yaml_parse_plain_float(const char *str,size_t len,double *out){
    size_t k=0;
    int neg=0;
    if(k<len&&(str[k]=='+'||str[k]=='-')){
        neg=(str[k]=='-');
        k++;
    }

    if(len-k==4&&(yaml_text_is(str+k,4,".inf")||yaml_text_is(str+k,4,".Inf")||yaml_text_is(str+k,4,".INF"))){
        *out=neg?-INFINITY:INFINITY;
        return 1;
    }
    if(len-k==4&&(yaml_text_is(str+k,4,".nan")||yaml_text_is(str+k,4,".NaN")||yaml_text_is(str+k,4,".NAN"))){
        *out=NAN;
        return 1;
    }

    size_t digits=0;
    int dot=0;
    int exp=0;
    while(k<len&&str[k]>='0'&&str[k]<='9'){
        k++;
        digits++;
    }
    if(k<len&&str[k]=='.'){
        dot=1;
        k++;
        while(k<len&&str[k]>='0'&&str[k]<='9'){
            k++;
            digits++;
        }
    }
    if(digits==0){
        return 0;
    }
    if(k<len&&(str[k]=='e'||str[k]=='E')){
        exp=1;
        k++;
        if(k<len&&(str[k]=='+'||str[k]=='-')){
            k++;
        }
        size_t edigits=0;
        while(k<len&&str[k]>='0'&&str[k]<='9'){
            k++;
            edigits++;
        }
        if(edigits==0){
            return 0;
        }
    }
    if(k!=len||(!dot&&!exp)){
        return 0;
    }

    char *buf;
    CONFC_MALLOC(buf,len+1,return 0);
    memcpy(buf,str,len);
    buf[len]='\0';
    *out=strtod(buf,NULL);
    free(buf);
    return 1;
}

static confc_type_t *yaml_make_plain(const char *str,size_t len){
    if(len==0||yaml_text_is(str,len,"~")||yaml_text_is(str,len,"null")||
       yaml_text_is(str,len,"Null")||yaml_text_is(str,len,"NULL")){
        confc_type_t *value;
        CONFC_MALLOC(value,sizeof(confc_type_t),return NULL);
        *value=CONFC_NULL;
        return value;
    }

    int bool_value=-1;
    if(yaml_text_is(str,len,"true")||yaml_text_is(str,len,"True")||yaml_text_is(str,len,"TRUE")){
        bool_value=1;
    }else if(yaml_text_is(str,len,"false")||yaml_text_is(str,len,"False")||yaml_text_is(str,len,"FALSE")){
        bool_value=0;
    }
    if(bool_value>=0){
        confc_boolean_t *value;
        CONFC_MALLOC(value,sizeof(confc_boolean_t),return NULL);
        value->tp=CONFC_BOOLEAN;
        value->v=bool_value;
        return (confc_type_t *)value;
    }

    long iv=0;
    if(yaml_parse_plain_int(str,len,&iv)){
        confc_integer_t *value;
        CONFC_MALLOC(value,sizeof(confc_integer_t),return NULL);
        value->tp=CONFC_INTEGER;
        value->v=iv;
        return (confc_type_t *)value;
    }

    double dv=0.0;
    if(yaml_parse_plain_float(str,len,&dv)){
        confc_float_t *value;
        CONFC_MALLOC(value,sizeof(confc_float_t),return NULL);
        value->tp=CONFC_FLOAT;
        value->v=dv;
        return (confc_type_t *)value;
    }

    confc_string_t *value;
    CONFC_MALLOC(value,sizeof(confc_string_t),return NULL);
    value->tp=CONFC_STRING;
    value->str=malloc(len+1);
    if(value->str==NULL){
        confc_log_err("yaml_make_plain: malloc %zu bytes failed: %s\n",len+1,strerror(errno));
        free(value);
        return NULL;
    }
    if(len>0){
        memcpy(value->str,str,len);
    }
    value->str[len]='\0';
    return (confc_type_t *)value;
}

static int yaml_plain_stop(const char *file,size_t pos){
    char c=file[pos];
    if(c=='\0'||c=='\r'||c=='\n'){
        return 1;
    }
    if(c=='#'&&(pos==0||file[pos-1]==' '||file[pos-1]=='\t'||file[pos-1]=='\n')){
        return 1;
    }
    return 0;
}

/* 当前行之后的下一个内容行；*blanks 为中间空行数，注释行跳过。
   都没有（到文件尾）返回 0 */
static int yaml_peek_continuation(const char *file,size_t *i,size_t *pos,int *indent,size_t *blanks){
#define i (*i)

    size_t j=i;

    while(yaml_is_space(file[j])){
        j++;
    }
    if(file[j]=='#'){
        while(file[j]!='\0'&&file[j]!='\n'){
            j++;
        }
    }
    if(file[j]=='\r'){
        j++;
    }
    if(file[j]!='\n'){
        return 0;
    }
    j++;

    *blanks=0;
    for(;;){
        size_t k=j;
        int ind=0;
        while(yaml_is_space(file[k])){
            k++;
            ind++;
        }
        if(file[k]=='\r'){
            k++;
        }
        if(file[k]=='\n'){
            (*blanks)++;
            j=k+1;
            continue;
        }
        if(file[k]=='\0'){
            return 0;
        }
        if(file[k]=='#'){
            while(file[k]!='\0'&&file[k]!='\n'){
                k++;
            }
            if(file[k]=='\n'){
                k++;
            }
            j=k;
            continue;
        }
        *pos=k;
        *indent=ind;
        return 1;
    }

#undef i
}

static confc_type_t *yaml_parse_plain(const char *file,size_t *i,int parent_indent){
#define i (*i)

    da_str text;
    da_init(&text);
    int failed=0;

    for(;;){
        const char *start=&file[i];
        while(!yaml_plain_stop(file,i)){
            i++;
        }
        failed|=da_add_range(sizeof(char),&text,start,(size_t)(&file[i]-start));

        /* 续行：比父节点缩进更深，且不是新的键或序列项；空行折成换行 */
        size_t pos;
        int ind;
        size_t blanks=0;
        if(!yaml_peek_continuation(file,&i,&pos,&ind,&blanks)||ind<=parent_indent){
            break;
        }
        if(yaml_is_seq_entry(file,pos)||yaml_is_key_at(file,pos)){
            break;
        }
        yaml_trim_right(&text);
        if(blanks>0){
            for(size_t k=0;k<blanks;k++){
                failed|=da_add(sizeof(char),&text,"\n");
            }
        }else{
            failed|=da_add(sizeof(char),&text," ");
        }
        i=pos;
    }

    yaml_trim_right(&text);
    failed|=da_add(sizeof(char),&text,"");
    if(failed||text.arr==NULL){
        da_clear(&text);
        return NULL;   /* 分配失败；调用方会补一个空值节点 */
    }

    confc_type_t *value=yaml_make_plain(text.arr,text.size-1);
    da_clear(&text);
    return value;

#undef i
}

static confc_type_t *yaml_parse_quoted(const char *file,size_t *i){
#define i (*i)

    char q=file[i];
    da_str text;
    da_init(&text);
    int failed=0;

    i++;
    for(;;){
        char c=file[i];
        if(c=='\0'){
            break;
        }
        if(c==q){
            if(q=='\''&&file[i+1]=='\''){
                failed|=da_add(sizeof(char),&text,"'");
                i+=2;
                continue;
            }
            i++;
            break;
        }
        if(q=='\"'&&c=='\\'){
            char e=file[i+1];
            if(e=='\0'){
                break;
            }
            if(e=='\n'){
                i+=2;
                while(yaml_is_space(file[i])){
                    i++;
                }
                continue;
            }
            if(e=='\r'&&file[i+2]=='\n'){
                i+=3;
                while(yaml_is_space(file[i])){
                    i++;
                }
                continue;
            }
            if(e=='e'){
                failed|=da_add(sizeof(char),&text,"\x1b");
                i+=2;
                continue;
            }
            if(e=='N'){
                failed|=da_add(sizeof(char),&text,"\xc2\x85");
                i+=2;
                continue;
            }
            if(e=='_'){
                failed|=da_add(sizeof(char),&text,"\xc2\xa0");
                i+=2;
                continue;
            }
            if(e=='L'){
                failed|=da_add(sizeof(char),&text,"\xe2\x80\xa8");
                i+=2;
                continue;
            }
            if(e=='P'){
                failed|=da_add(sizeof(char),&text,"\xe2\x80\xa9");
                i+=2;
                continue;
            }
            if(e=='u'||e=='U'){
                size_t n=0;
                char *utf8=confc_ex_parse_esc_unicode(&file[i+1],&n);
                if(utf8==NULL){
                    failed|=da_add(sizeof(char),&text,&e);
                    i+=2;
                    continue;
                }
                failed|=confc_append_range(&text,utf8,utf8+strlen(utf8));
                free(utf8);
                i+=1+n;
                continue;
            }

            size_t n=0;
            char ch=confc_ex_parse_esc(&file[i+1],&n);
            if(ch!='\0'){
                failed|=da_add(sizeof(char),&text,&ch);
            }
            i+=1+n;
            continue;
        }
        if(c=='\n'||c=='\r'){
            /* 折行：去掉行尾空白和下一行缩进，空行折成换行 */
            yaml_trim_right(&text);
            if(c=='\r'&&file[i+1]=='\n'){
                i++;
            }
            i++;
            while(yaml_is_space(file[i])){
                i++;
            }
            size_t blanks=0;
            while(file[i]=='\r'||file[i]=='\n'){
                if(file[i]=='\r'){
                    i++;
                    continue;
                }
                i++;
                blanks++;
                while(yaml_is_space(file[i])){
                    i++;
                }
            }
            if(blanks>0){
                for(size_t k=0;k<blanks;k++){
                    failed|=da_add(sizeof(char),&text,"\n");
                }
            }else{
                failed|=da_add(sizeof(char),&text," ");
            }
            continue;
        }
        failed|=da_add(sizeof(char),&text,&c);
        i++;
    }

    failed|=da_add(sizeof(char),&text,"");
    if(failed||text.arr==NULL){
        da_clear(&text);
        return NULL;
    }

    confc_string_t *value;
    CONFC_MALLOC(value,sizeof(confc_string_t),da_clear(&text); return NULL);
    value->tp=CONFC_STRING;
    value->str=text.arr;
    text.arr=NULL;   /* 缓冲区直接交给节点，不用再拷一份 */
    da_clear(&text);
    return (confc_type_t *)value;

#undef i
}

static int yaml_flow_plain_end(const char *file,size_t pos,int key_mode){
    char c=file[pos];
    if(c=='\0'||c=='\r'||c=='\n'||c==','||c==']'||c=='}'){
        return 1;
    }
    if(c=='#'&&(pos==0||file[pos-1]==' '||file[pos-1]=='\t'||file[pos-1]=='\n')){
        return 1;
    }
    if(c==':'&&(key_mode||file[pos+1]==' '||file[pos+1]=='\t'||file[pos+1]=='\0'||
        file[pos+1]==','||file[pos+1]==']'||file[pos+1]=='}')){
        return 1;
    }
    return 0;
}

static char *yaml_parse_flow_plain_text(const char *file,size_t *i,int key_mode){
#define i (*i)

    da_str text;
    da_init(&text);
    int failed=0;
    const char *start=&file[i];
    while(!yaml_flow_plain_end(file,i,key_mode)){
        i++;
    }
    failed|=da_add_range(sizeof(char),&text,start,(size_t)(&file[i]-start));
    yaml_trim_right(&text);
    failed|=da_add(sizeof(char),&text,"");
    if(failed||text.arr==NULL){
        da_clear(&text);
        return NULL;
    }
    return text.arr;

#undef i
}

static confc_type_t *yaml_parse_flow_value(const char *file,size_t *i){
#define i (*i)

    yaml_skip_flow_space(file,&i);
    char c=file[i];
    if(c=='['){
        return yaml_parse_flow_seq(file,&i);
    }
    if(c=='{'){
        return yaml_parse_flow_map(file,&i);
    }
    if(c=='\''||c=='\"'){
        return yaml_parse_quoted(file,&i);
    }

    char *text=yaml_parse_flow_plain_text(file,&i,0);
    if(text==NULL){
        return NULL;
    }
    confc_type_t *value=yaml_make_plain(text,strlen(text));
    free(text);
    return value;

#undef i
}

static confc_type_t *yaml_parse_flow_seq(const char *file,size_t *i){
#define i (*i)

    confc_array_t *seq;
    CONFC_MALLOC(seq,sizeof(confc_array_t),return NULL);
    seq->tp=CONFC_ARRAY;
    seq->items=NULL;
    seq->size=0;

    i++;   /* '[' */
    for(;;){
        yaml_skip_flow_space(file,&i);
        char c=file[i];
        if(c==']'){
            i++;
            break;
        }
        if(c=='\0'){
            break;
        }
        if(c==','){
            i++;
            continue;
        }

        confc_type_t *item=yaml_parse_flow_value(file,&i);
        if(confc_array_append(seq,item)!=0){
            confc_free_value(item);
        }

        yaml_skip_flow_space(file,&i);
        c=file[i];
        if(c==','){
            i++;
            continue;
        }
        if(c==']'){
            i++;
            break;
        }
        if(c=='\0'){
            break;
        }
        i++;   /* 宽松：跳过认不出的字符，保证前进 */
    }
    return (confc_type_t *)seq;

#undef i
}

static confc_type_t *yaml_parse_flow_map(const char *file,size_t *i){
#define i (*i)

    confc_table_t *mapping;
    CONFC_MALLOC(mapping,sizeof(confc_table_t),return NULL);
    mapping->tp=CONFC_TABLE;
    mapping->pairs=NULL;
    mapping->size=0;

    i++;   /* '{' */
    for(;;){
        yaml_skip_flow_space(file,&i);
        char c=file[i];
        if(c=='}'){
            i++;
            break;
        }
        if(c=='\0'){
            break;
        }
        if(c==','){
            i++;
            continue;
        }

        char *key=NULL;
        if(c=='\"'||c=='\''){
            confc_type_t *k=yaml_parse_quoted(file,&i);
            if(k!=NULL){
                key=((confc_string_t *)k)->str;
                ((confc_string_t *)k)->str=NULL;
                confc_free_value(k);
            }
        }else{
            key=yaml_parse_flow_plain_text(file,&i,1);
        }
        if(key==NULL){
            key=malloc(1);
            if(key!=NULL){
                key[0]='\0';
            }
        }

        yaml_skip_flow_space(file,&i);
        confc_type_t *item=NULL;
        if(file[i]==':'){
            i++;
            yaml_skip_flow_space(file,&i);
            char c2=file[i];
            if(c2!=','&&c2!='}'&&c2!='\0'){
                item=yaml_parse_flow_value(file,&i);
            }
        }
        /* {a} / {a: }：没有值，item 保持 NULL，add_pair 会补一个空值节点 */
        confc_add_pair(mapping,key,item);
        free(key);

        yaml_skip_flow_space(file,&i);
        c=file[i];
        if(c==','){
            i++;
            continue;
        }
        if(c=='}'){
            i++;
            break;
        }
        if(c=='\0'){
            break;
        }
        i++;
    }
    return (confc_type_t *)mapping;

#undef i
}

static char *yaml_parse_key(const char *file,size_t *i){
#define i (*i)

    char *key=NULL;

    if(file[i]=='\"'||file[i]=='\''){
        confc_type_t *value=yaml_parse_quoted(file,&i);
        if(value==NULL){
            return NULL;
        }
        key=((confc_string_t *)value)->str;
        ((confc_string_t *)value)->str=NULL;
        confc_free_value(value);
    }else{
        da_str text;
        da_init(&text);
        int failed=0;
        const char *start=&file[i];
        while(file[i]!='\0'&&file[i]!='\n'&&file[i]!='\r'){
            if(file[i]==':'&&(file[i+1]==' '||file[i+1]=='\t'||file[i+1]=='\0'||
                file[i+1]=='\n'||file[i+1]=='\r')){
                break;
            }
            i++;
        }
        failed|=da_add_range(sizeof(char),&text,start,(size_t)(&file[i]-start));
        yaml_trim_right(&text);
        if(text.size==0||failed){
            da_clear(&text);
            return NULL;
        }
        failed|=da_add(sizeof(char),&text,"");
        if(failed){
            da_clear(&text);
            return NULL;
        }
        key=text.arr;
    }

    while(file[i]==' '||file[i]=='\t'){
        i++;
    }
    if(file[i]!=':'){
        free(key);
        return NULL;
    }
    i++;
    while(file[i]==' '||file[i]=='\t'){
        i++;
    }
    return key;

#undef i
}

static confc_type_t *yaml_parse_value_block(const char *file,size_t *i,int parent_indent,int allow_same_indent_seq){
#define i (*i)

    size_t pos;
    int ind;
    if(!yaml_peek_line(file,&i,&pos,&ind)){
        return NULL;
    }
    if(ind>parent_indent){
        i=pos;
        return yaml_parse_block(file,&i,ind,parent_indent);
    }
    /* 映射的值可以写成和键同缩进的序列（key:\n- a），序列项不行 */
    if(allow_same_indent_seq&&ind==parent_indent&&yaml_is_seq_entry(file,pos)){
        i=pos;
        return yaml_parse_sequence(file,&i,ind);
    }
    return NULL;

#undef i
}

static confc_type_t *yaml_parse_mapping(const char *file,size_t *i,int indent){
#define i (*i)

    confc_table_t *mapping;
    CONFC_MALLOC(mapping,sizeof(confc_table_t),return NULL);
    mapping->tp=CONFC_TABLE;
    mapping->pairs=NULL;
    mapping->size=0;

    for(;;){
        char *key=yaml_parse_key(file,&i);
        if(key==NULL){
            break;
        }

        confc_type_t *child=NULL;
        if(yaml_at_eol(file,i)){
            yaml_finish_line(file,&i);
            child=yaml_parse_value_block(file,&i,indent,1);
        }else{
            child=yaml_parse_node(file,&i,yaml_column(file,i),indent);
            yaml_finish_line(file,&i);
        }
        confc_add_pair(mapping,key,child);
        free(key);

        size_t pos;
        int ind;
        if(!yaml_peek_line(file,&i,&pos,&ind)||ind!=indent){
            break;
        }
        if(yaml_is_seq_entry(file,pos)||!yaml_is_key_at(file,pos)){
            break;
        }
        i=pos;
    }
    return (confc_type_t *)mapping;

#undef i
}

static confc_type_t *yaml_parse_sequence(const char *file,size_t *i,int indent){
#define i (*i)

    confc_array_t *seq;
    CONFC_MALLOC(seq,sizeof(confc_array_t),return NULL);
    seq->tp=CONFC_ARRAY;
    seq->items=NULL;
    seq->size=0;

    for(;;){
        i++;   /* '-' */
        while(yaml_is_space(file[i])){
            i++;
        }

        confc_type_t *child=NULL;
        if(yaml_at_eol(file,i)){
            yaml_finish_line(file,&i);
            child=yaml_parse_value_block(file,&i,indent,0);
        }else{
            child=yaml_parse_node(file,&i,yaml_column(file,i),indent);
            yaml_finish_line(file,&i);
        }
        if(confc_array_append(seq,child)!=0){
            confc_free_value(child);
        }

        size_t pos;
        int ind;
        if(!yaml_peek_line(file,&i,&pos,&ind)||ind!=indent||!yaml_is_seq_entry(file,pos)){
            break;
        }
        i=pos;
    }
    return (confc_type_t *)seq;

#undef i
}

/* 块标量 | 与 >：缩进指示符、chomping（- 去掉尾部换行，+ 保留） */
static confc_type_t *yaml_parse_block_scalar(const char *file,size_t *i,int parent_indent){
#define i (*i)

    char style=file[i];
    int chomp=0;
    int explicit_indent=0;

    i++;
    while(file[i]!='\0'&&file[i]!='\n'&&file[i]!='\r'){
        char c=file[i];
        if(c=='-'&&chomp==0){
            chomp=1;
            i++;
        }else if(c=='+'&&chomp==0){
            chomp=2;
            i++;
        }else if(c>='1'&&c<='9'&&explicit_indent==0){
            explicit_indent=c-'0';
            i++;
        }else if(c=='#'){
            while(file[i]!='\0'&&file[i]!='\n'){
                i++;
            }
            break;
        }else{
            i++;
        }
    }
    yaml_finish_line(file,&i);

    size_t content_indent=0;
    if(explicit_indent>0){
        content_indent=(size_t)parent_indent+(size_t)explicit_indent;
    }else{
        /* 第一行非空白内容决定缩进；整块只有空白行时用第一个空白行的缩进 */
        size_t j=i;
        int found=0;
        int any_blank=0;
        size_t blank_indent=0;
        while(file[j]!='\0'){
            size_t k=j;
            int ind=0;
            while(yaml_is_space(file[k])){
                k++;
                ind++;
            }
            size_t line_end=k;
            while(file[line_end]!='\0'&&file[line_end]!='\n'&&file[line_end]!='\r'){
                line_end++;
            }
            if(line_end==k){
                if(!any_blank){
                    blank_indent=(size_t)ind;
                    any_blank=1;
                }
            }else{
                content_indent=(size_t)ind;
                found=1;
                break;
            }
            j=line_end;
            if(file[j]=='\r'){
                j++;
            }
            if(file[j]=='\n'){
                j++;
            }
        }
        if(!found){
            content_indent=any_blank?blank_indent:(size_t)parent_indent+1;
        }
    }

    da_str text;
    da_init(&text);
    int failed=0;
    int started=0;
    int prev_more=0;
    size_t blanks=0;

    for(;;){
        if(file[i]=='\0'){
            break;
        }

        size_t k=i;
        int ind=0;
        while(yaml_is_space(file[k])){
            k++;
            ind++;
        }
        size_t end=k;
        while(file[end]!='\0'&&file[end]!='\n'&&file[end]!='\r'){
            end++;
        }
        int blank=(end==k);
        /* 缩进超过内容缩进的空白行：多出的空格算内容（和 PyYAML 一致） */
        if(blank&&(size_t)ind>content_indent){
            blank=0;
        }
        if(!blank&&(size_t)ind<content_indent){
            break;   /* 缩进不够，块标量结束 */
        }

        if(blank){
            blanks++;
        }else{
            int more=((size_t)ind>content_indent);
            if(started){
                if(style=='|'){
                    for(size_t t=0;t<blanks+1;t++){
                        failed|=da_add(sizeof(char),&text,"\n");
                    }
                }else if(more||prev_more){
                    for(size_t t=0;t<blanks+1;t++){
                        failed|=da_add(sizeof(char),&text,"\n");
                    }
                }else if(blanks==0){
                    failed|=da_add(sizeof(char),&text," ");
                }else{
                    for(size_t t=0;t<blanks;t++){
                        failed|=da_add(sizeof(char),&text,"\n");
                    }
                }
            }else if(blanks>0){
                for(size_t t=0;t<blanks;t++){
                    failed|=da_add(sizeof(char),&text,"\n");
                }
            }

            size_t t=content_indent;
            while(file[i+t]!='\0'&&file[i+t]!='\n'&&file[i+t]!='\r'){
                t++;
            }
            failed|=da_add_range(sizeof(char),&text,&file[i+content_indent],t-content_indent);
            started=1;
            prev_more=more;
            blanks=0;
        }

        i=end;
        if(file[i]=='\r'){
            i++;
        }
        if(file[i]=='\n'){
            i++;
        }
    }

    if(started){
        if(chomp==2){
            for(size_t t=0;t<blanks+1;t++){
                failed|=da_add(sizeof(char),&text,"\n");
            }
        }else if(chomp==0){
            failed|=da_add(sizeof(char),&text,"\n");
        }
    }else if(chomp==2){
        for(size_t t=0;t<blanks;t++){
            failed|=da_add(sizeof(char),&text,"\n");
        }
    }

    failed|=da_add(sizeof(char),&text,"");
    if(failed||text.arr==NULL){
        da_clear(&text);
        return NULL;
    }

    confc_string_t *value;
    CONFC_MALLOC(value,sizeof(confc_string_t),da_clear(&text); return NULL);
    value->tp=CONFC_STRING;
    value->str=text.arr;
    text.arr=NULL;   /* 缓冲区直接交给节点，不用再拷一份 */
    da_clear(&text);
    return (confc_type_t *)value;

#undef i
}

static confc_type_t *yaml_parse_node(const char *file,size_t *i,int col,int parent_indent){
#define i (*i)

    char c=file[i];
    if(c=='['){
        return yaml_parse_flow_seq(file,&i);
    }
    if(c=='{'){
        return yaml_parse_flow_map(file,&i);
    }
    if(c=='\''||c=='\"'){
        return yaml_parse_quoted(file,&i);
    }
    if(c=='|'||c=='>'){
        return yaml_parse_block_scalar(file,&i,parent_indent);
    }
    if(yaml_is_seq_entry(file,i)){
        return yaml_parse_sequence(file,&i,col);
    }
    if(yaml_is_key_at(file,i)){
        return yaml_parse_mapping(file,&i,col);
    }
    return yaml_parse_plain(file,&i,parent_indent);

#undef i
}

static confc_type_t *yaml_parse_block(const char *file,size_t *i,int indent,int parent_indent){
#define i (*i)

    if(yaml_is_seq_entry(file,i)){
        return yaml_parse_sequence(file,&i,indent);
    }
    if(yaml_is_key_at(file,i)){
        return yaml_parse_mapping(file,&i,indent);
    }
    return yaml_parse_node(file,&i,indent,parent_indent);

#undef i
}

static confc_type_t *yaml_parse_document(const char *file,size_t *i){
#define i (*i)

    size_t pos;
    int ind;

    /* 跳过 %YAML 之类的指令行 */
    for(;;){
        if(!yaml_peek_line(file,&i,&pos,&ind)){
            return NULL;
        }
        if(file[pos]!='%'){
            break;
        }
        while(file[i]!='\0'&&file[i]!='\n'){
            i++;
        }
        if(file[i]=='\n'){
            i++;
        }
    }

    i=pos;
    /* 可选的文档开始 '---'，后面可以跟同一行的内容 */
    if(ind==0&&file[pos]=='-'&&file[pos+1]=='-'&&file[pos+2]=='-'&&
       (file[pos+3]=='\0'||file[pos+3]=='\r'||file[pos+3]=='\n'||file[pos+3]==' '||file[pos+3]=='\t')){
        i=pos+3;
        while(yaml_is_space(file[i])){
            i++;
        }
        if(yaml_at_eol(file,i)){
            yaml_finish_line(file,&i);
            if(!yaml_peek_line(file,&i,&pos,&ind)){
                return NULL;
            }
            i=pos;
        }
    }

    if(ind==0&&file[i]=='.'&&file[i+1]=='.'&&file[i+2]=='.'&&
       (file[i+3]=='\0'||file[i+3]=='\r'||file[i+3]=='\n'||file[i+3]==' '||file[i+3]=='\t')){
        return NULL;   /* 只有文档结束标记 */
    }

    confc_type_t *root=yaml_parse_block(file,&i,yaml_column(file,i),-1);

    /* 多文档：只保留第一个，后面的内容忽略 */
    if(yaml_peek_line(file,&i,&pos,&ind)&&ind==0&&file[pos]=='-'&&file[pos+1]=='-'&&file[pos+2]=='-'){
        confc_log_err("yaml_load: only the first document is parsed, the rest is ignored\n");
    }
    return root;

#undef i
}

yaml_t yaml_load(const char *filename){
    yaml_t ret={NULL};
    char *mem=confc_read_file(filename,"yaml_load");
    if(mem==NULL){
        return ret;
    }
    ret=yaml_load_from_memory(mem);
    free(mem);
    return ret;
}

yaml_t yaml_load_from_memory(const char *file){
    yaml_t ret={NULL};
    if(file==NULL){
        return ret;
    }
    size_t i=0;
    ret.root=yaml_parse_document(file,&i);
    return ret;
}

void yaml_write(FILE *fp,confc_t *doc){
    confc_write_yaml(fp,doc);
}


/* ---------- JSON ---------- */

/* 嵌套层数上限：解析是递归的，不设限的话 "[[[[..." 这样的输入会把栈打爆 */
#define JSON_MAX_DEPTH 256

/* 语法错误统一走这个宏：CONFC_DEBUG_OUTPUT 关闭时整条展开为空，偏移量不会被求值 */
#define JSON_SYNTAX_ERROR(pos) confc_log_err("%s: syntax error at offset %zu\n",__func__,(size_t)(pos))


/* 分配一个节点：size 是具体节点结构体的大小，tp 是类型标签，其余字段清零 */

/* value 的所有权交给 arr；成功返回 0。
   参数非法或分配失败返回 1，此时 value 仍归调用者 */

/* key 和 value 的所有权都交给 object，重复键覆盖旧值；成功返回 0。
   参数非法或分配失败返回 1，此时 key / value 仍归调用者 */

/* key 会被拷贝；value 的所有权交给 object（重复键覆盖旧值，失败也会释放 value） */


/* seg[0..len) 必须是十进制下标；越界或含非数字字符返回 NULL */








/* JSON 的空白只有这四种；注释不是 JSON 语法的一部分 */
static void json_skip_space(const char *file,size_t *i){
    while(file[*i]==' '||file[*i]=='\t'||file[*i]=='\n'||file[*i]=='\r'){
        (*i)++;
    }
}

/* 读 4 位十六进制；不是合法的 4 位十六进制时返回 (unsigned long)-1 */
static unsigned long json_parse_hex4(const char *file,size_t pos){
    unsigned long code=0;
    for(size_t k=0;k<4;k++){
        char c=file[pos+k];
        unsigned d;
        if(c>='0'&&c<='9'){
            d=(unsigned)(c-'0');
        }else if(c>='a'&&c<='f'){
            d=(unsigned)(c-'a'+10);
        }else if(c>='A'&&c<='F'){
            d=(unsigned)(c-'A'+10);
        }else{
            return (unsigned long)-1;
        }
        code=code*16+d;
    }
    return code;
}

/* 把码点按 UTF-8 追加到 text；分配失败时置 *failed */
static void json_append_utf8(da_str *text,unsigned long code,int *failed){
    char buf[4];
    *failed|=da_add_range(sizeof(char),text,buf,confc_utf8_encode(code,buf));
}

/* 解析 \uXXXX（file[pos] 是 'u'），UTF-8 追加到 text，返回消费的字符数。
   高代理项后面必须紧跟 \uXXXX 低代理项，落单的代理项返回 0 */
static size_t json_parse_esc_unicode(const char *file,size_t pos,da_str *text,int *failed){
    unsigned long code=json_parse_hex4(file,pos+1);
    if(code==(unsigned long)-1){
        return 0;
    }

    size_t used=6;   /* \uXXXX */
    if(code>=0xD800&&code<=0xDBFF){
        /* pos 是 'u'，所以下一个转义的反斜杠在 pos+5 */
        if(file[pos+5]!='\\'||file[pos+6]!='u'){
            return 0;
        }
        unsigned long low=json_parse_hex4(file,pos+7);
        if(low<0xDC00||low>0xDFFF){
            return 0;
        }
        code=0x10000+((code-0xD800)<<10)+(low-0xDC00);
        used=12;
    }else if(code>=0xDC00&&code<=0xDFFF){
        return 0;
    }

    json_append_utf8(text,code,failed);
    return used;
}

/* 处理 file[*j] 处的转义序列（file[*j] 是反斜杠），解码结果追加到 text，
   *j 移到转义之后；不是合法转义时返回 1。
   JSON 只认 \" \\ \/ \b \f \n \r \t \uXXXX，没有 C 里的 \a \v \xHH \NNN */
static int json_parse_escape(const char *file,size_t *j,da_str *text,int *failed){
    char e=file[*j+1];
    char ch=e;
    if(e=='u'){
        size_t used=json_parse_esc_unicode(file,*j+1,text,failed);
        if(used==0){
            return 1;
        }
        *j+=used;
        return 0;
    }

    switch(e){
    case 'b':
        ch='\b';
        break;
    case 'f':
        ch='\f';
        break;
    case 'n':
        ch='\n';
        break;
    case 'r':
        ch='\r';
        break;
    case 't':
        ch='\t';
        break;
    case '\"':
    case '\\':
    case '/':
        break;
    default:
        return 1;
    }
    *failed|=da_add(sizeof(char),text,&ch);
    *j+=2;
    return 0;
}

/* 校验 file[pos] 处的多字节 UTF-8 序列，返回它占的字节数（2~4）。
   截断、过长编码、代理区、超出 U+10FFFF 都返回 0 */
static size_t json_utf8_len(const char *file,size_t pos){
    unsigned char c=(unsigned char)file[pos];
    unsigned long code;
    unsigned long min;
    size_t n;
    if(c>=0xC2&&c<=0xDF){
        n=2;
        code=(unsigned long)(c&0x1F);
        min=0x80;
    }else if(c>=0xE0&&c<=0xEF){
        n=3;
        code=(unsigned long)(c&0x0F);
        min=0x800;
    }else if(c>=0xF0&&c<=0xF4){
        n=4;
        code=(unsigned long)(c&0x07);
        min=0x10000;
    }else{
        return 0;
    }

    for(size_t k=1;k<n;k++){
        unsigned char cc=(unsigned char)file[pos+k];
        if((cc&0xC0)!=0x80){
            return 0;
        }
        code=(code<<6)|(unsigned long)(cc&0x3F);
    }
    if(code<min||code>0x10FFFF||(code>=0xD800&&code<=0xDFFF)){
        return 0;
    }
    return n;
}

/* 解析一个字符串字面量（file[i] 必须是 '"'），返回 malloc 的以 '\0' 结尾的文本，
   由调用者 free；语法错误或分配失败返回 NULL。
   严格按 RFC 8259：不允许裸控制字符，裸字节必须是合法 UTF-8 */
static char *json_parse_string(const char *file,size_t *i){
#define i (*i)

    if(file[i]!='\"'){
        JSON_SYNTAX_ERROR(i);
        return NULL;
    }

    da_str text;
    da_init(&text);
    int failed=0;

    size_t run=i+1;   /* 还没追加的普通字符起点 */
    size_t j=i+1;
    for(;;){
        unsigned char c=(unsigned char)file[j];
        if(c=='\"'){
            failed|=confc_append_range(&text,&file[run],&file[j]);
            j++;
            break;
        }
        if(c<0x20){
            JSON_SYNTAX_ERROR(j);   /* 到 '\0' 还没闭合，或出现了裸控制字符 */
            failed=1;
            break;
        }
        if(c=='\\'){
            failed|=confc_append_range(&text,&file[run],&file[j]);
            if(json_parse_escape(file,&j,&text,&failed)!=0){
                JSON_SYNTAX_ERROR(j);
                failed=1;
                break;
            }
            run=j;
            continue;
        }
        if(c<0x80){
            j++;
            continue;
        }

        size_t n=json_utf8_len(file,j);
        if(n==0){
            JSON_SYNTAX_ERROR(j);
            failed=1;
            break;
        }
        j+=n;
    }

    failed|=da_add(sizeof(char),&text,"");
    if(failed||text.arr==NULL){
        da_clear(&text);
        return NULL;
    }
    i=j;
    return text.arr;

#undef i
}

/* 把 json_parse_string 的文本包成字符串节点；text 为 NULL 时错误已经记过 */
static confc_type_t *json_make_string(char *text){
    if(text==NULL){
        return NULL;
    }
    confc_type_t *value=confc_new_node(sizeof(confc_string_t),CONFC_STRING);
    if(value==NULL){
        free(text);
        return NULL;
    }
    ((confc_string_t *)value)->str=text;
    return value;
}

/* 把已经过文法校验的十进制整数文本（-?(0|[1-9][0-9]*)）转成 long；
   放不进 long 时返回 0，由调用方退化成浮点 */
static int json_text_to_long(const char *text,size_t len,long *out){
    size_t k=0;
    int neg=0;
    if(text[k]=='-'){
        neg=1;
        k++;
    }

    unsigned long acc=0;
    for(;k<len;k++){
        unsigned long d=(unsigned long)(text[k]-'0');
        if(acc>(~(unsigned long)0-d)/10){
            return 0;
        }
        acc=acc*10+d;
    }

    if(neg){
        if(acc>(unsigned long)LONG_MAX+1UL){
            return 0;
        }
        *out=(long)(0-acc);
    }else{
        if(acc>(unsigned long)LONG_MAX){
            return 0;
        }
        *out=(long)acc;
    }
    return 1;
}

/* 浮点交给 strtod：文本已经过文法校验，strtod 不会越出这段文本 */
static confc_type_t *json_make_float(const char *text,size_t len){
    char *buf;
    CONFC_MALLOC(buf,len+1,return NULL);
    memcpy(buf,text,len);
    buf[len]='\0';

    confc_type_t *value=confc_new_node(sizeof(confc_float_t),CONFC_FLOAT);
    if(value!=NULL){
        ((confc_float_t *)value)->v=strtod(buf,NULL);
    }
    free(buf);
    return value;
}

/* 解析一个数字，严格按 RFC 8259 的文法：
   -?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?
   没有小数部分和指数的记成 CONFC_INTEGER，放不进 long 时退化成 CONFC_FLOAT。
   数字后面该是分隔符，交给调用方检查 */
static confc_type_t *json_parse_number(const char *file,size_t *i){
#define i (*i)

    size_t start=i;
    size_t j=i;
    int is_float=0;

    if(file[j]=='-'){
        j++;
    }
    if(file[j]=='0'){
        j++;   /* 前导 0 后面不能再跟数字，"01" 由调用方的分隔符检查拒绝 */
    }else if(file[j]>='1'&&file[j]<='9'){
        while(file[j]>='0'&&file[j]<='9'){
            j++;
        }
    }else{
        JSON_SYNTAX_ERROR(j);
        return NULL;
    }

    if(file[j]=='.'){
        is_float=1;
        j++;
        if(file[j]<'0'||file[j]>'9'){
            JSON_SYNTAX_ERROR(j);
            return NULL;
        }
        while(file[j]>='0'&&file[j]<='9'){
            j++;
        }
    }
    if(file[j]=='e'||file[j]=='E'){
        is_float=1;
        j++;
        if(file[j]=='+'||file[j]=='-'){
            j++;
        }
        if(file[j]<'0'||file[j]>'9'){
            JSON_SYNTAX_ERROR(j);
            return NULL;
        }
        while(file[j]>='0'&&file[j]<='9'){
            j++;
        }
    }

    confc_type_t *value=NULL;
    long iv=0;
    if(!is_float&&json_text_to_long(&file[start],j-start,&iv)){
        value=confc_new_node(sizeof(confc_integer_t),CONFC_INTEGER);
        if(value!=NULL){
            ((confc_integer_t *)value)->v=iv;
        }
    }else{
        value=json_make_float(&file[start],j-start);
    }
    if(value==NULL){
        return NULL;
    }

    i=j;
    return value;

#undef i
}

/* 解析 true / false / null；后面该是分隔符，交给调用方检查 */
static confc_type_t *json_parse_literal(const char *file,size_t *i){
#define i (*i)

    size_t len=0;
    confc_type_t *value=NULL;
    if(strncmp(&file[i],"true",4)==0){
        len=4;
        value=confc_new_node(sizeof(confc_boolean_t),CONFC_BOOLEAN);
        if(value!=NULL){
            ((confc_boolean_t *)value)->v=1;
        }
    }else if(strncmp(&file[i],"false",5)==0){
        len=5;
        value=confc_new_node(sizeof(confc_boolean_t),CONFC_BOOLEAN);
    }else if(strncmp(&file[i],"null",4)==0){
        len=4;
        value=confc_new_node(sizeof(confc_type_t),CONFC_NULL);
    }else{
        JSON_SYNTAX_ERROR(i);
        return NULL;
    }
    if(value==NULL){
        return NULL;
    }

    i+=len;
    return value;

#undef i
}

static confc_type_t *json_parse_value(const char *file,size_t *i,int depth){
#define i (*i)

    json_skip_space(file,&i);
    char c=file[i];
    if(c=='{'||c=='['){
        /* 层数要在这里拦：解析是递归的，不设限的话 "[[[[..." 会把栈打爆 */
        if(depth>=JSON_MAX_DEPTH){
            confc_log_err("json_parse_value: nesting deeper than %d levels\n",JSON_MAX_DEPTH);
            return NULL;
        }
        if(c=='{'){
            return json_parse_object(file,&i,depth);
        }
        return json_parse_array(file,&i,depth);
    }
    if(c=='\"'){
        return json_make_string(json_parse_string(file,&i));
    }
    if(c=='t'||c=='f'||c=='n'){
        return json_parse_literal(file,&i);
    }
    if(c=='-'||(c>='0'&&c<='9')){
        return json_parse_number(file,&i);
    }

    JSON_SYNTAX_ERROR(i);
    return NULL;

#undef i
}

static confc_type_t *json_parse_array(const char *file,size_t *i,int depth){
#define i (*i)

    confc_type_t *value=confc_new_node(sizeof(confc_array_t),CONFC_ARRAY);
    if(value==NULL){
        return NULL;
    }
    confc_array_t *arr=(confc_array_t *)value;

    i++;   /* '[' */
    json_skip_space(file,&i);
    if(file[i]==']'){
        i++;
        return value;
    }

    for(;;){
        confc_type_t *item=json_parse_value(file,&i,depth+1);
        if(item==NULL){
            break;   /* 错误已经记过 */
        }
        if(confc_array_append(arr,item)!=0){
            confc_free_value(item);
            break;
        }

        json_skip_space(file,&i);
        if(file[i]==','){
            i++;
            continue;
        }
        if(file[i]==']'){
            i++;
            return value;
        }
        JSON_SYNTAX_ERROR(i);
        break;
    }

    confc_free_value(value);
    return NULL;

#undef i
}

static confc_type_t *json_parse_object(const char *file,size_t *i,int depth){
#define i (*i)

    confc_type_t *value=confc_new_node(sizeof(confc_table_t),CONFC_TABLE);
    if(value==NULL){
        return NULL;
    }
    confc_table_t *object=(confc_table_t *)value;

    i++;   /* '{' */
    json_skip_space(file,&i);
    if(file[i]=='}'){
        i++;
        return value;
    }

    for(;;){
        json_skip_space(file,&i);
        char *key=json_parse_string(file,&i);
        if(key==NULL){
            break;   /* 错误已经记过 */
        }

        json_skip_space(file,&i);
        if(file[i]!=':'){
            JSON_SYNTAX_ERROR(i);
            free(key);
            break;
        }
        i++;

        confc_type_t *member=json_parse_value(file,&i,depth+1);
        if(member==NULL){
            free(key);
            break;
        }
        if(confc_add_pair(object,key,member)!=0){
            free(key);
            break;
        }
        free(key);

        json_skip_space(file,&i);
        if(file[i]==','){
            i++;
            continue;
        }
        if(file[i]=='}'){
            i++;
            return value;
        }
        JSON_SYNTAX_ERROR(i);
        break;
    }

    confc_free_value(value);
    return NULL;

#undef i
}

static confc_type_t *json_parse_document(const char *file,size_t *i){
#define i (*i)

    /* RFC 8259 允许解析时忽略开头的 UTF-8 BOM */
    if((unsigned char)file[0]==0xEF&&(unsigned char)file[1]==0xBB&&(unsigned char)file[2]==0xBF){
        i=3;
    }

    confc_type_t *root=json_parse_value(file,&i,0);
    if(root==NULL){
        return NULL;   /* 错误已经记过 */
    }

    json_skip_space(file,&i);
    if(file[i]!='\0'){
        JSON_SYNTAX_ERROR(i);   /* 根值后面只允许空白 */
        confc_free_value(root);
        return NULL;
    }
    return root;

#undef i
}

json_t json_load(const char *filename){
    json_t ret={NULL};
    char *mem=confc_read_file(filename,"json_load");
    if(mem==NULL){
        return ret;
    }
    ret=json_load_from_memory(mem);
    free(mem);
    return ret;
}

json_t json_load_from_memory(const char *file){
    json_t ret={NULL};
    if(file==NULL){
        return ret;
    }
    size_t i=0;
    ret.root=json_parse_document(file,&i);
    return ret;
}

void json_write(FILE *fp,confc_t *doc){
    confc_write_json(fp,doc);
}
char *json_write_to_memory(confc_t *doc){
    return confc_write_json_to_memory(doc);
}


/* ---------- 写出 TOML / YAML / JSON ---------- */
static void confc_out_char(confc_out_t *out,int c){
    if(out->fp!=NULL){
        fputc(c,out->fp);
        return;
    }
    char ch=(char)c;
    out->failed|=da_add(sizeof(char),out->mem,&ch);
}

static void confc_out_str(confc_out_t *out,const char *s){
    if(out->fp!=NULL){
        fputs(s,out->fp);
        return;
    }
    out->failed|=confc_append_range(out->mem,s,s+strlen(s));
}

static void confc_out_write(confc_out_t *out,const char *s,size_t n){
    if(out->fp!=NULL){
        fwrite(s,1,n,out->fp);
        return;
    }
    out->failed|=da_add_range(sizeof(char),out->mem,s,n);
}

/* 格式化后走同一条输出路径；缓冲区按最长的输出（日期时间、%ld、%.17g）留足 */
static void confc_out_fmt(confc_out_t *out,const char *fmt,...){
    char buf[128];
    va_list ap;
    va_start(ap,fmt);
    vsnprintf(buf,sizeof(buf),fmt,ap);
    va_end(ap);
    confc_out_str(out,buf);
}


/* 浮点按 %.17g 输出，读回来还是同一个 double；没有小数点 / 指数时补 .0，
   免得三种解析器都把它当整数。YAML 的无穷 / NaN 要写成 .inf / .nan */
static void confc_write_float(confc_out_t *out,double v,int yaml_style){
    if(isnan(v)){
        confc_out_str(out,yaml_style?".nan":"nan");
        return;
    }
    if(isinf(v)){
        if(v<0){
            confc_out_str(out,yaml_style?"-.inf":"-inf");
        }else{
            confc_out_str(out,yaml_style?".inf":"inf");
        }
        return;
    }
    char buf[64];
    snprintf(buf,sizeof(buf),"%.17g",v);
    confc_out_str(out,buf);
    if(strpbrk(buf,".eE")==NULL){
        confc_out_str(out,".0");
    }
}

typedef enum {
    CONFC_QUOTE_TOML,
    CONFC_QUOTE_YAML,
    CONFC_QUOTE_JSON
}confc_quote_style_t;

/* YAML 另有 \a、\v 和 \xNN；DEL 在 JSON 中可以原样写出。 */
static void confc_write_string(confc_out_t *out,const char *s,confc_quote_style_t style){
    confc_out_char(out,'"');
    const char *start=s;
    for(;*s!='\0';s++){
        unsigned char c=(unsigned char)*s;
        const char *esc=NULL;
        switch(c){
        case '"':
            esc="\\\"";
            break;
        case '\\':
            esc="\\\\";
            break;
        case '\b':
            esc="\\b";
            break;
        case '\t':
            esc="\\t";
            break;
        case '\n':
            esc="\\n";
            break;
        case '\f':
            esc="\\f";
            break;
        case '\r':
            esc="\\r";
            break;
        case '\a':
            esc=style==CONFC_QUOTE_YAML?"\\a":NULL;
            break;
        case '\v':
            esc=style==CONFC_QUOTE_YAML?"\\v":NULL;
            break;
        default:
            if(c>=0x20&&(c!=0x7f||style==CONFC_QUOTE_JSON)){
                continue;
            }
            break;
        }
        if(s!=start){
            confc_out_write(out,start,(size_t)(s-start));
        }
        if(esc!=NULL){
            confc_out_str(out,esc);
        }else{
            confc_out_fmt(out,style==CONFC_QUOTE_YAML?"\\x%02X":"\\u%04X",(unsigned)c);
        }
        start=s+1;
    }
    if(s!=start){
        confc_out_write(out,start,(size_t)(s-start));
    }
    confc_out_char(out,'"');
}

/* 只含字母数字和 _ - 的键名可以裸写，其余（空串、带点、带引号、非 ASCII）要包起来 */
static int confc_toml_bare(const char *key){
    if(key[0]=='\0'){
        return 0;
    }
    for(const char *p=key;*p!='\0';p++){
        char c=*p;
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-')){
            return 0;
        }
    }
    return 1;
}

static void confc_toml_key(confc_out_t *out,const char *key){
    if(confc_toml_bare(key)){
        confc_out_str(out,key);
    }else{
        confc_write_string(out,key,CONFC_QUOTE_TOML);
    }
}

/* 表头路径：不带结尾 '\0'，输出时按长度写，回退上一层只要把 size 改回去 */
static int confc_toml_path(da_str *path,const char *key){
    confc_out_t out={NULL,path,0};
    if(path->size>0){
        confc_out_char(&out,'.');
    }
    confc_toml_key(&out,key);
    return out.failed;
}

static void confc_toml_header(confc_out_t *out,da_str *path,int aot){
    const char *text=path->size>0?path->arr:"";
    confc_out_char(out,'\n');
    confc_out_str(out,aot?"[[":"[");
    confc_out_write(out,text,path->size);
    confc_out_str(out,aot?"]]":"]");
    confc_out_char(out,'\n');
}

/* TOML 没有 null，其余类型都写得出来 */
static int confc_toml_ok(confc_type_t *v){
    if(v==NULL){
        return 0;
    }
    if(*v==CONFC_NULL){
        confc_log_err("confc_write_toml: null is not supported, skipped\n");
        return 0;
    }
    return 1;
}

/* time 是 UTC 秒、offset 是相对 UTC 的偏移（东为正）：先换算成当地墙钟再格式化 */
static void confc_toml_datetime(confc_out_t *out,unsigned long time,long offset){
    struct tm epoch={.tm_mday=1,.tm_year=70};
    time_t local=(time_t)time+(time_t)offset;
    struct tm *tm=gmtime(&local);
    if(tm==NULL){
        confc_log_err("confc_write_toml: datetime out of range, written as epoch\n");
        tm=&epoch;
        offset=0;
    }
    confc_out_fmt(out,"%04d-%02d-%02dT%02d:%02d:%02d",
        tm->tm_year+1900,tm->tm_mon+1,tm->tm_mday,tm->tm_hour,tm->tm_min,tm->tm_sec);
    if(offset==0){
        confc_out_char(out,'Z');
    }else{
        long a=offset<0?-offset:offset;
        confc_out_fmt(out,"%c%02ld:%02ld",offset<0?'-':'+',a/3600,(a%3600)/60);
    }
}

static void confc_toml_inline(confc_out_t *out,confc_table_t *t){
    int any=0;
    confc_out_char(out,'{');
    for(size_t i=0;i<t->size;i++){
        confc_type_t *v=t->pairs[i].value;
        if(!confc_toml_ok(v)){
            continue;
        }
        confc_out_str(out,any?", ":" ");
        any=1;
        confc_toml_key(out,t->pairs[i].key);
        confc_out_str(out," = ");
        confc_toml_value(out,v);
    }
    confc_out_str(out,any?" }":"}");
}

static void confc_toml_array(confc_out_t *out,confc_array_t *arr){
    int any=0;
    confc_out_char(out,'[');
    for(size_t i=0;i<arr->size;i++){
        confc_type_t *v=arr->items[i];
        if(!confc_toml_ok(v)){
            continue;
        }
        if(any){
            confc_out_str(out,", ");
        }
        any=1;
        confc_toml_value(out,v);
    }
    confc_out_char(out,']');
}

static void confc_toml_value(confc_out_t *out,confc_type_t *v){
    switch(*v){
    case CONFC_STRING:
        confc_write_string(out,((confc_string_t *)v)->str,CONFC_QUOTE_TOML);
        break;
    case CONFC_INTEGER:
        confc_out_fmt(out,"%lld",(long long)((confc_integer_t *)v)->v);
        break;
    case CONFC_FLOAT:
        confc_write_float(out,((confc_float_t *)v)->v,0);
        break;
    case CONFC_BOOLEAN:
        confc_out_str(out,((confc_boolean_t *)v)->v?"true":"false");
        break;
    case CONFC_DATETIME:
        confc_toml_datetime(out,((confc_datetime_t *)v)->time,((confc_datetime_t *)v)->offset);
        break;
    case CONFC_ARRAY:
    case CONFC_ARRAY_OF_TABLES:
        confc_toml_array(out,(confc_array_t *)v);
        break;
    case CONFC_TABLE:
        confc_toml_inline(out,(confc_table_t *)v);
        break;
    default:
        break;   /* null 已经在上一层跳过 */
    }
}

/* 数组表：每个元素一个 [[path]] 表头 */
static void confc_toml_aot(confc_out_t *out,confc_array_t *arr,da_str *path){
    for(size_t k=0;k<arr->size;k++){
        confc_type_t *item=arr->items[k];
        if(item==NULL||*item!=CONFC_TABLE){
            confc_log_err("confc_write_toml: array-of-tables element is not a table, skipped\n");
            continue;
        }
        confc_toml_header(out,path,1);
        confc_toml_table(out,(confc_table_t *)item,path);
    }
}

static void confc_toml_table(confc_out_t *out,confc_table_t *t,da_str *path){
    /* 第一遍：本层的标量和数组直接 key = value。TOML 要求表头之前的键都属于当前表，
       所以子表和数组表必须留到第二遍 */
    for(size_t i=0;i<t->size;i++){
        confc_type_t *v=t->pairs[i].value;
        if(v==NULL||*v==CONFC_TABLE||*v==CONFC_ARRAY_OF_TABLES){
            continue;
        }
        if(!confc_toml_ok(v)){
            continue;
        }
        confc_toml_key(out,t->pairs[i].key);
        confc_out_str(out," = ");
        confc_toml_value(out,v);
        confc_out_char(out,'\n');
    }
    for(size_t i=0;i<t->size;i++){
        confc_type_t *v=t->pairs[i].value;
        if(v==NULL||(*v!=CONFC_TABLE&&*v!=CONFC_ARRAY_OF_TABLES)){
            continue;
        }
        size_t save=path->size;
        if(confc_toml_path(path,t->pairs[i].key)!=0){
            confc_log_err("confc_write_toml: out of memory building table path\n");
        }else if(*v==CONFC_TABLE){
            confc_toml_header(out,path,0);
            confc_toml_table(out,(confc_table_t *)v,path);
        }else{
            confc_toml_aot(out,(confc_array_t *)v,path);
        }
        path->size=save;
    }
}

void confc_write_toml(FILE *fp,confc_t *doc){
    if(fp==NULL||doc==NULL||doc->root==NULL){
        confc_log_err("confc_write_toml: fp, doc or root is NULL\n");
        return;
    }
    if(*doc->root!=CONFC_TABLE){
        confc_log_err("confc_write_toml: TOML root must be a table\n");
        return;
    }
    da_str path;
    da_init(&path);
    confc_out_t out={fp,NULL,0};
    confc_toml_table(&out,(confc_table_t *)doc->root,&path);
    da_clear(&path);
}

static void confc_yaml_indent(confc_out_t *out,int indent){
    for(int i=0;i<indent;i++){
        confc_out_char(out,' ');
    }
}

/* 这套 YAML 表示里没有日期时间（解析时也不会产生），写不出去 */
static int confc_yaml_ok(confc_type_t *v){
    if(v==NULL){
        return 0;
    }
    if(*v==CONFC_DATETIME){
        confc_log_err("confc_write_yaml: datetime is not supported, skipped\n");
        return 0;
    }
    return 1;
}

/* 标量和空集合写成一行；非空集合由调用方换行后展开 */
static void confc_yaml_inline(confc_out_t *out,confc_type_t *v){
    switch(*v){
    case CONFC_NULL:
        confc_out_str(out,"null");
        break;
    case CONFC_STRING:
        confc_write_string(out,((confc_string_t *)v)->str,CONFC_QUOTE_YAML);
        break;
    case CONFC_INTEGER:
        confc_out_fmt(out,"%lld",(long long)((confc_integer_t *)v)->v);
        break;
    case CONFC_FLOAT:
        confc_write_float(out,((confc_float_t *)v)->v,1);
        break;
    case CONFC_BOOLEAN:
        confc_out_str(out,((confc_boolean_t *)v)->v?"true":"false");
        break;
    case CONFC_TABLE:
        confc_out_str(out,"{}");
        break;
    case CONFC_ARRAY:
    case CONFC_ARRAY_OF_TABLES:
        confc_out_str(out,"[]");
        break;
    default:
        break;
    }
}

/* 接在 "key:" 后面：标量 / 空集合同行写，非空集合换行后缩进两格展开 */
static void confc_yaml_value(confc_out_t *out,confc_type_t *v,int indent){
    int empty=(*v==CONFC_TABLE&&((confc_table_t *)v)->size==0)||
        ((*v==CONFC_ARRAY||*v==CONFC_ARRAY_OF_TABLES)&&((confc_array_t *)v)->size==0);
    if(*v==CONFC_TABLE&&!empty){
        confc_out_char(out,'\n');
        confc_yaml_table(out,(confc_table_t *)v,indent+2);
    }else if((*v==CONFC_ARRAY||*v==CONFC_ARRAY_OF_TABLES)&&!empty){
        confc_out_char(out,'\n');
        confc_yaml_array(out,(confc_array_t *)v,indent+2);
    }else{
        confc_out_char(out,' ');
        confc_yaml_inline(out,v);
        confc_out_char(out,'\n');
    }
}

static void confc_yaml_table(confc_out_t *out,confc_table_t *t,int indent){
    for(size_t i=0;i<t->size;i++){
        confc_type_t *v=t->pairs[i].value;
        if(!confc_yaml_ok(v)){
            continue;
        }
        confc_yaml_indent(out,indent);
        confc_write_string(out,t->pairs[i].key,CONFC_QUOTE_YAML);
        confc_out_char(out,':');
        confc_yaml_value(out,v,indent);
    }
}

static void confc_yaml_array(confc_out_t *out,confc_array_t *arr,int indent){
    for(size_t i=0;i<arr->size;i++){
        confc_type_t *v=arr->items[i];
        if(!confc_yaml_ok(v)){
            continue;
        }
        confc_yaml_indent(out,indent);
        int block=(*v==CONFC_TABLE&&((confc_table_t *)v)->size>0)||
            ((*v==CONFC_ARRAY||*v==CONFC_ARRAY_OF_TABLES)&&((confc_array_t *)v)->size>0);
        if(block){
            /* '-' 单独一行、内容缩进两格，比 "- key: value" 的紧凑写法好生成 */
            confc_out_char(out,'-');
            confc_yaml_value(out,v,indent);
        }else{
            confc_out_str(out,"- ");
            confc_yaml_inline(out,v);
            confc_out_char(out,'\n');
        }
    }
}

void confc_write_yaml(FILE *fp,confc_t *doc){
    if(fp==NULL||doc==NULL||doc->root==NULL){
        confc_log_err("confc_write_yaml: fp, doc or root is NULL\n");
        return;
    }
    confc_type_t *root=doc->root;
    if(!confc_yaml_ok(root)){
        return;
    }
    confc_out_t out={fp,NULL,0};
    if(*root==CONFC_TABLE&&((confc_table_t *)root)->size>0){
        confc_yaml_table(&out,(confc_table_t *)root,0);
    }else if((*root==CONFC_ARRAY||*root==CONFC_ARRAY_OF_TABLES)&&((confc_array_t *)root)->size>0){
        confc_yaml_array(&out,(confc_array_t *)root,0);
    }else{
        confc_yaml_inline(&out,root);
        confc_out_char(&out,'\n');
    }
}

/* JSON 没有日期时间，也写不了 inf / nan */
static int confc_json_ok(confc_type_t *v){
    if(v==NULL){
        return 0;
    }
    if(*v==CONFC_DATETIME){
        confc_log_err("confc_write_json: datetime is not supported, skipped\n");
        return 0;
    }
    if(*v==CONFC_FLOAT){
        double d=((confc_float_t *)v)->v;
        if(isnan(d)||isinf(d)){
            confc_log_err("confc_write_json: inf/nan is not supported, skipped\n");
            return 0;
        }
    }
    return 1;
}

static void confc_json_array(confc_out_t *out,confc_array_t *arr){
    int any=0;
    confc_out_char(out,'[');
    for(size_t i=0;i<arr->size;i++){
        confc_type_t *v=arr->items[i];
        if(!confc_json_ok(v)){
            continue;
        }
        if(any){
            confc_out_char(out,',');
        }
        any=1;
        confc_json_value(out,v);
    }
    confc_out_char(out,']');
}

static void confc_json_object(confc_out_t *out,confc_table_t *t){
    int any=0;
    confc_out_char(out,'{');
    for(size_t i=0;i<t->size;i++){
        confc_type_t *v=t->pairs[i].value;
        if(!confc_json_ok(v)){
            continue;
        }
        if(any){
            confc_out_char(out,',');
        }
        any=1;
        confc_write_string(out,t->pairs[i].key,CONFC_QUOTE_JSON);
        confc_out_char(out,':');
        confc_json_value(out,v);
    }
    confc_out_char(out,'}');
}

static void confc_json_value(confc_out_t *out,confc_type_t *v){
    switch(*v){
    case CONFC_NULL:
        confc_out_str(out,"null");
        break;
    case CONFC_STRING:
        confc_write_string(out,((confc_string_t *)v)->str,CONFC_QUOTE_JSON);
        break;
    case CONFC_INTEGER:
        confc_out_fmt(out,"%lld",(long long)((confc_integer_t *)v)->v);
        break;
    case CONFC_FLOAT:
        confc_write_float(out,((confc_float_t *)v)->v,0);
        break;
    case CONFC_BOOLEAN:
        confc_out_str(out,((confc_boolean_t *)v)->v?"true":"false");
        break;
    case CONFC_ARRAY:
    case CONFC_ARRAY_OF_TABLES:
        confc_json_array(out,(confc_array_t *)v);
        break;
    case CONFC_TABLE:
        confc_json_object(out,(confc_table_t *)v);
        break;
    default:
        break;   /* 日期时间已经在上一层跳过 */
    }
}

void confc_write_json(FILE *fp,confc_t *doc){
    if(fp==NULL||doc==NULL||doc->root==NULL){
        confc_log_err("confc_write_json: fp, doc or root is NULL\n");
        return;
    }
    if(!confc_json_ok(doc->root)){
        return;
    }
    confc_out_t out={fp,NULL,0};
    confc_json_value(&out,doc->root);
    confc_out_char(&out,'\n');
}

/* 写成 malloc 出来的字符串，调用者 free；doc / root 为空、根类型写不出去或分配失败返回 NULL */
char *confc_write_json_to_memory(confc_t *doc){
    if(doc==NULL||doc->root==NULL){
        confc_log_err("confc_write_json_to_memory: doc or root is NULL\n");
        return NULL;
    }
    if(!confc_json_ok(doc->root)){
        return NULL;
    }
    da_str mem;
    da_init(&mem);
    confc_out_t out={NULL,&mem,0};
    confc_json_value(&out,doc->root);
    confc_out_char(&out,'\n');
    confc_out_char(&out,'\0');
    if(out.failed){
        confc_log_err("confc_write_json_to_memory: out of memory\n");
        da_clear(&mem);
        return NULL;
    }
    return mem.arr;
}

/* ---------- 带缓存的查找 ---------- */

#ifdef RBTREE_H

/* 四种缓存是同一棵红黑树加三个计数：键是指向 key 字符串拷贝的 char *，
   值是 *_find 返回的那个指针和它最后一次被查时的逻辑时钟。
   指针指向 file 里的内容，所以 file 被改动或卸载之后，缓存里的值就不能再用了。
   缓存里没有的键才去 file 里找；查过文档的键都存进缓存，没找到的记成 NULL，
   下次连文档都不用再查。file 为 NULL 时没有文档可查，不往缓存里记。
   淘汰有两条线：超过 max_age 次查找没被查过的条目算超期，存新条目和 trim 时清；
   条目数超过 capacity 时从最久没被查的开始删。两者都是 0（不限制）时缓存只增不减；
   上限和期限在 init 时定下来，要改就先 free 再 init */
typedef struct {
    void *ptr;     /* *_find 返回的指针；文档里没有这个键时是 NULL */
    size_t last;   /* 最后一次被查时的 clock */
}confc_cache_entry_t;

typedef rbtree_key_t(char *,confc_cache_entry_t) confc_cache_pair_t;

static int confc_cache_cmp(void *a,void *b){
    return strcmp(*(char **)a,*(char **)b);
}

static void confc_cache_init(confc_cache_t *cache,size_t capacity,size_t max_age){
    if(cache==NULL){
        confc_log_err("confc_cache_init: cache is NULL\n");
        return;
    }
    if(rbtree_init(&cache->tree,sizeof(char *),sizeof(confc_cache_entry_t),confc_cache_cmp)!=0){
        confc_log_err("confc_cache_init: init failed\n");
    }
    cache->clock=0;
    cache->capacity=capacity;
    cache->max_age=max_age;
}

/* 缓存命中返回 1，值写进 *out（没找到过的键也在缓存里，值是 NULL）；未命中返回 0。
   每次调用把逻辑时钟加 1，命中的条目记下这次的时钟 */
static int confc_cache_get(confc_cache_t *cache,const char *key,void **out){
    if(cache==NULL||key==NULL){
        return 0;
    }
    cache->clock++;

    char *k=(char *)key;
    confc_cache_pair_t *pair=(confc_cache_pair_t *)rbtree_find(&cache->tree,&k);
    if(pair==NULL){
        return 0;
    }
    pair->value.last=cache->clock;
    *out=pair->value.ptr;
    return 1;
}

/* 摘掉一个条目：树按 key 找到节点并释放它，之后再放掉键名的拷贝 */
static void confc_cache_erase(confc_cache_t *cache,char *k){
    rbtree_erase(&cache->tree,&k);
    free(k);
}

/* 删掉超过期限没被查过的条目，返回删掉的条数；没设期限时什么都不做 */
static size_t confc_cache_drop_expired(confc_cache_t *cache){
    if(cache==NULL||cache->max_age==0){
        return 0;
    }

    size_t removed=0;
    for(size_t i=0;i<rbtree_size(&cache->tree);){
        confc_cache_pair_t *pair=(confc_cache_pair_t *)rbtree_at(&cache->tree,i);
        if(pair==NULL){
            break;
        }
        /* last 只会是过去的时钟读数，差值不会下溢 */
        if(cache->clock-pair->value.last>cache->max_age){
            confc_cache_erase(cache,pair->key);   /* 删掉后后面的条目往前挪，i 不动 */
            removed++;
        }else{
            i++;
        }
    }
    return removed;
}

/* 超过容量上限时，从最久没被查的条目开始删到不超为止 */
static void confc_cache_enforce_capacity(confc_cache_t *cache){
    if(cache==NULL){
        return;
    }
    while(cache->capacity>0&&rbtree_size(&cache->tree)>cache->capacity){
        confc_cache_pair_t *oldest=NULL;
        for(size_t i=0;i<rbtree_size(&cache->tree);i++){
            confc_cache_pair_t *pair=(confc_cache_pair_t *)rbtree_at(&cache->tree,i);
            if(pair!=NULL&&(oldest==NULL||pair->value.last<oldest->value.last)){
                oldest=pair;
            }
        }
        if(oldest==NULL){
            break;
        }
        confc_cache_erase(cache,oldest->key);
    }
}

/* 把 key 和查到的值存进缓存，key 拷贝一份；value 可以是 NULL（文档里没有这个键）。
   存之前先清掉超期条目，免得为了腾位置把还新鲜的条目挤出去 */
static void confc_cache_put(confc_cache_t *cache,const char *key,void *value){
    if(cache==NULL||key==NULL){
        return;
    }
    confc_cache_drop_expired(cache);

    confc_cache_pair_t pair;
    pair.key=malloc(strlen(key)+1);
    if(pair.key==NULL){
        confc_log_err("confc_cache_put: malloc %zu bytes failed: %s\n",strlen(key)+1,strerror(errno));
        return;
    }
    strcpy(pair.key,key);
    pair.value.ptr=value;
    pair.value.last=cache->clock;
    /* 返回非 0 要么是键已经在树里（这份拷贝没用上），要么是插入失败，两种都得放掉它 */
    if(rbtree_insert(&cache->tree,&pair)!=0){
        free(pair.key);
    }
    confc_cache_enforce_capacity(cache);
}

/* 先放掉每个条目里拷贝的 key，再清空树；clock / capacity / max_age 保留 */
static void confc_cache_free(confc_cache_t *cache){
    if(cache==NULL){
        confc_log_err("confc_cache_free: cache is NULL\n");
        return;
    }
    size_t size=rbtree_size(&cache->tree);
    for(size_t i=0;i<size;i++){
        confc_cache_pair_t *pair=(confc_cache_pair_t *)rbtree_at(&cache->tree,i);
        free(pair->key);
    }
    rbtree_clear(&cache->tree);
}

void ini_init_cache(ini_cache_t *cache,size_t capacity,size_t max_age){
    confc_cache_init(cache,capacity,max_age);
}

const char *ini_find_with_cache(ini_t *file,ini_cache_t *cache,const char *key){
    void *hit=NULL;
    if(confc_cache_get(cache,key,&hit)){
        return (const char *)hit;
    }

    const char *value=ini_find(file,key);
    if(file!=NULL){
        confc_cache_put(cache,key,(void *)value);
    }
    return value;
}

void ini_free_cache(ini_cache_t *cache){
    confc_cache_free(cache);
}

size_t ini_cache_trim(ini_cache_t *cache){
    return confc_cache_drop_expired(cache);
}

void toml_init_cache(toml_cache_t *cache,size_t capacity,size_t max_age){
    confc_cache_init(cache,capacity,max_age);
}

confc_type_t *toml_find_with_cache(toml_t *file,toml_cache_t *cache,const char *key){
    void *hit=NULL;
    if(confc_cache_get(cache,key,&hit)){
        return (confc_type_t *)hit;
    }

    confc_type_t *value=file==NULL?NULL:confc_find(file->root,key);
    if(file!=NULL){
        confc_cache_put(cache,key,value);
    }
    return value;
}

void toml_free_cache(toml_cache_t *cache){
    confc_cache_free(cache);
}

size_t toml_cache_trim(toml_cache_t *cache){
    return confc_cache_drop_expired(cache);
}

void yaml_init_cache(yaml_cache_t *cache,size_t capacity,size_t max_age){
    confc_cache_init(cache,capacity,max_age);
}

confc_type_t *yaml_find_with_cache(yaml_t *file,yaml_cache_t *cache,const char *key){
    void *hit=NULL;
    if(confc_cache_get(cache,key,&hit)){
        return (confc_type_t *)hit;
    }

    confc_type_t *value=file==NULL?NULL:confc_find(file->root,key);
    if(file!=NULL){
        confc_cache_put(cache,key,value);
    }
    return value;
}

void yaml_free_cache(yaml_cache_t *cache){
    confc_cache_free(cache);
}

size_t yaml_cache_trim(yaml_cache_t *cache){
    return confc_cache_drop_expired(cache);
}

void json_init_cache(json_cache_t *cache,size_t capacity,size_t max_age){
    confc_cache_init(cache,capacity,max_age);
}

confc_type_t *json_find_with_cache(json_t *file,json_cache_t *cache,const char *key){
    void *hit=NULL;
    if(confc_cache_get(cache,key,&hit)){
        return (confc_type_t *)hit;
    }

    confc_type_t *value=file==NULL?NULL:confc_find(file->root,key);
    if(file!=NULL){
        confc_cache_put(cache,key,value);
    }
    return value;
}

void json_free_cache(json_cache_t *cache){
    confc_cache_free(cache);
}

size_t json_cache_trim(json_cache_t *cache){
    return confc_cache_drop_expired(cache);
}

#endif

#ifndef DARRAY_H

/* 动态数组头：不直接按具体元素类型去别名访问调用方的 darray_t(T)，
   而是用 memcpy 读写，避免 -O2/-O3 下严格别名优化导致的错误。 */
typedef struct {
    void *arr;
    size_t size;
    size_t real;
}da_generic_t;

static void da_load_header(const void *array,da_generic_t *header){
    memcpy(header,array,sizeof(*header));
}
static void da_store_header(void *array,const da_generic_t *header){
    memcpy(array,header,sizeof(*header));
}

int da_init(void *array){
    memset(array,0,sizeof(da_generic_t));
    return 0;
}

int da_add(size_t tp_size,void *array,const void *buf){
    da_generic_t header;
    da_load_header(array,&header);
    if(header.size+1>=header.real){
        size_t real=header.real*3/2+1;
        void *p;
        CONFC_REALLOC(p,header.arr,real*tp_size,return 127);
        header.arr=p;
        header.real=real;
    }
    memcpy((char *)header.arr+header.size*tp_size,buf,tp_size);
    header.size++;
    da_store_header(array,&header);
    return 0;
}

int da_add_range(size_t tp_size,void *array,const void *buf,size_t n){
    da_generic_t header;
    da_load_header(array,&header);
    if(n==0){
        return 0;
    }
    if(n>~(size_t)0-header.size){
        confc_log_err("da_add_range: size overflow\n");
        return 127;
    }
    if(header.size+n>header.real){
        void *p;
        CONFC_REALLOC(p,header.arr,(header.size+n)*tp_size,return 127);
        header.arr=p;
        header.real=header.size+n;
    }
    memcpy((char *)header.arr+header.size*tp_size,buf,n*tp_size);
    header.size+=n;
    da_store_header(array,&header);
    return 0;
}

int da_clear(void *array){
    da_generic_t header;
    da_load_header(array,&header);
    free(header.arr);
    memset(array,0,sizeof(da_generic_t));
    return 0;
}

#endif

#undef confc_log_err
#undef CONFC_MALLOC
#undef CONFC_CALLOC
#undef CONFC_REALLOC
#undef toml_value_end
#undef IS_LEGAL
#undef JSON_MAX_DEPTH
#undef JSON_SYNTAX_ERROR

#endif

#endif