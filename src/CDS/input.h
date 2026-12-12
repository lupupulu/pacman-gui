#ifndef INPUT_H
#define INPUT_H

#if !(defined (__GNUG__)&&defined(size_t))
typedef __SIZE_TYPE__ size_t;
#ifdef __BEOS__
typedef long ssize_t;
#endif
#endif

struct input_buffer_t;

/* 按键回调：直接操作触发它的那个缓冲区 */
typedef void(*input_key_func)(struct input_buffer_t*);
typedef struct {
    const char *key;
    input_key_func func;
}input_key_config_t;

typedef struct input_buffer_t{
    /* 当前行：size 不含结尾 '\0'，arr[size] 始终为 '\0' */
    struct{char *arr;size_t size,real;}data;
    /* 历史条目：每条都是 malloc 出来的字符串，归本缓冲区所有 */
    struct{char **arr;size_t size,real;}history;
    int in;                 /* 输入 fd，默认 0(stdin) */
    int out;                /* 回显 fd，默认 1(stdout) */
    size_t pos;             /* 光标在 data 里的字节偏移 */
    size_t arrange_pos;     /* echobuf 里已暂存、尚未写出的字节数 */
    size_t history_pos;     /* 历史游标，等于 history.size 表示停在当前行 */
    size_t limit;           /* 输入长度上限，0 表示不限制 */
    size_t echowidth;       /* prompt 的显示宽度，供跨行回退定位用 */
    size_t echobuf_size;    /* echobuf 容量，0 表示不暂存、直接写出 */

    const char *prompt;     /* 提示串，input 开始时回显；可为 NULL */
    input_key_config_t *config; /* 按键表，NULL 表示用内置默认表 */
    size_t config_size;

    char *echobuf;          /* 回显暂存缓冲，由 input 按需分配、input_clear 释放 */
    int pending;            /* 预读但未被按键序列消费的字节，-1 表示无 */

    unsigned now_is_buffer:1; /* 当前行是否尚未作为临时历史条目压栈 */
    unsigned done:1;          /* 本次 input 是否读完整行（stream 暂停时为 0） */

    unsigned stream:1;        /* 处理完当前可读输入就返回，不阻塞等待新字节 */
    unsigned echo:1;          /* 是否回显 */
    unsigned limit_count:1;   /* limit 按字符数而非字节数计 */
    unsigned auto_terminal:1; /* input 前后自动切换终端 raw/正常模式 */
    unsigned no_handle_char:1;/* 不做按键分发，读到的字节原样插入 */
}input_buffer_t;

#define IN_NO_ECHO        0x01
#define IN_NO_HANDLE_CHAR 0x02

/* 默认初始化：stdin/stdout、回显开、自动切换终端、内置按键表、无长度限制 */
int input_init(input_buffer_t *buffer);
/* 释放 data/history/echobuf 并恢复默认值，之后仍可继续用 */
void input_clear(input_buffer_t *buffer);
void input_set_mode(input_buffer_t *buffer,unsigned umask);

/* 非交互（非 tty）按行直读；input 在 !isatty(in) 时自动转调它 */
int input_basic(input_buffer_t *buffer);
/* 交互式行编辑。返回 0 成功(看 done 判断是否整行)、1 EOF、-1 读错误 */
int input(input_buffer_t *buffer);

/* 以下编辑函数都作用于 buffer，可在自定义按键回调里直接调用 */
void input_insert(input_buffer_t *buffer,const char *c,size_t len);
void input_backspace(input_buffer_t *buffer);
void input_delete(input_buffer_t *buffer);
void input_left(input_buffer_t *buffer);
void input_right(input_buffer_t *buffer);
void input_to_start(input_buffer_t *buffer);
void input_to_end(input_buffer_t *buffer);
void input_last_word(input_buffer_t *buffer);
void input_next_word(input_buffer_t *buffer);
void input_clear_left(input_buffer_t *buffer);
void input_clear_right(input_buffer_t *buffer);
void input_clear_last_word(input_buffer_t *buffer);
void input_last_history(input_buffer_t *buffer);
void input_next_history(input_buffer_t *buffer);
void input_add_history(input_buffer_t *buffer,const char *line);

#ifdef INPUT_READLINE_COMPAT
/* readline 兼容：调用形式与 GNU readline 一致，共用一个默认缓冲区缓存历史。
   注意这会占用 readline/add_history 这两个名字，不要和真正的 libreadline 同时链接。 */
extern input_buffer_t input_readline_buffer;
char *readline(const char *prompt);
void add_history(const char *line);
#endif

#ifdef INPUT_IMPLEMENTATION

#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <termios.h>
#include <poll.h>
#endif
#define __USE_XOPEN
#include <wchar.h>

#ifdef INPUT_DEBUG_OUTPUT
#include <stdio.h>
#define input_log_err(...) fprintf(stderr,__VA_ARGS__)
#else
#define input_log_err(...) ((void)0)
#endif

#ifndef ECHO_BUF_SIZE
#define ECHO_BUF_SIZE 256
#define UNDEF_ECHO_BUF_SIZE
#endif

#ifndef DARRAY_H

static inline int da_add(size_t tp_size,void *array,const void *buf);
static inline int da_add_loc_range(size_t tp_size,void *array,const void *buf,size_t n,size_t i);
static inline int da_resize(size_t tp_size,void *array,size_t size);
static inline int da_fake_pop(size_t tp_size,void *array);
static inline int da_pop(size_t tp_size,void *array);
static inline int da_clear(void *array);

#endif

#define IS_SHOWN(c) \
    (((c)>=0x20&&(c)<=127)||((c)<0))
#define IS_LEGAL(c) (\
        ((c)>='A'&&(c)<='Z')||\
        ((c)>='a'&&(c)<='z')||\
        ((c)>='0'&&(c)<='9')||\
        (c)=='_'||\
        ((char)c)<0\
    )

static inline int set_terminal_echo(int fd,int enable);
static int input_readable(int fd);
static int input_read_byte(input_buffer_t *buffer,int *out);
static void input_nul(input_buffer_t *buffer);
static int input_end(input_buffer_t *buffer,int ret);
static int input_finish_line(input_buffer_t *buffer);
static int input_normal_char(input_buffer_t *buffer,unsigned char c);
static int input_deal_keys(input_buffer_t *buffer,unsigned char c);
static size_t input_scan_keys(const input_key_config_t *cfg,size_t n,const char *buf,size_t i,int *any_prefix);
static void input_insert_shown(input_buffer_t *buffer,const char *buf,size_t count);
static int input_load_history(input_buffer_t *buffer,const char *line);

static inline void input_output(input_buffer_t *buffer,const char *s,size_t l);
static void input_echo_to_buf(input_buffer_t *buffer,const char *str,size_t size);
static void input_echo_flush(input_buffer_t *buffer);

static size_t input_next_char(const char *str,size_t pos,size_t size);
static size_t input_last_char(const char *str,size_t pos);
static size_t input_char_width(const char *c);
static int input_char_len(const char *c);
static size_t input_count_chars(const char *s,size_t size);

static void input_clean_show(input_buffer_t *buffer,size_t tpos);
static void input_to_pos(input_buffer_t *buffer,size_t tpos);
static size_t input_to_pos_next(input_buffer_t *buffer,size_t dpos,size_t tpos);
static size_t input_to_pos_back(input_buffer_t *buffer,size_t dpos,size_t tpos);

/* 内置按键表：沿用原有 emacs 风格绑定；config 为 NULL 时使用 */
static input_key_config_t input_default_keys[]={
    {"\x01"     , input_to_start       },
    {"\x02"     , input_to_start       },
    {"\x06"     , input_to_end         },
    {"\x08"     , input_backspace      },
    {"\x0B"     , input_clear_right    },
    {"\x17"     , input_clear_last_word},
    {"\x1b[1;5C", input_next_word      },
    {"\x1b[1;5D", input_last_word      },
    {"\x1b[3~"  , input_delete         },
    {"\x1b[A"   , input_last_history   },
    {"\x1b[B"   , input_next_history   },
    {"\x1b[C"   , input_right          },
    {"\x1b[D"   , input_left           },
    {"\x1b[F"   , input_to_end         },
    {"\x1b[H"   , input_to_start       },
    {"\x7f"     , input_backspace      }
};
static const size_t input_default_keys_size=sizeof(input_default_keys)/sizeof(input_key_config_t);

int input_init(input_buffer_t *buffer){
    if(!buffer){
        input_log_err("input_init: buffer is NULL\n");
        return -1;
    }
    memset(buffer,0,sizeof(*buffer));
    buffer->in=0;
    buffer->out=1;
    buffer->echo=1;
    buffer->auto_terminal=1;
    buffer->now_is_buffer=1;
    buffer->pending=-1;
    return 0;
}

void input_clear(input_buffer_t *buffer){
    if(!buffer){
        input_log_err("input_clear: buffer is NULL\n");
        return ;
    }
    da_clear(&buffer->data);
    for(size_t i=0;i<buffer->history.size;i++){
        free(buffer->history.arr[i]);
    }
    da_clear(&buffer->history);
    free(buffer->echobuf);
    input_init(buffer);
}

void input_set_mode(input_buffer_t *buffer,unsigned umask){
    if(!buffer){
        input_log_err("input_set_mode: buffer is NULL\n");
        return ;
    }
    buffer->echo=!(umask&IN_NO_ECHO);
    buffer->no_handle_char=!!(umask&IN_NO_HANDLE_CHAR);
}

#ifdef _WIN32
static int set_terminal_echo(int fd,int enable){
    HANDLE handle=(HANDLE)_get_osfhandle(fd);
    DWORD mode;
    if(!GetConsoleMode(handle,&mode)){
        return 1;
    }
    DWORD flags=ENABLE_ECHO_INPUT|ENABLE_LINE_INPUT;
    return !SetConsoleMode(handle,enable?mode|flags:mode&~flags);
}

static int input_readable(int fd){
    return WaitForSingleObject((HANDLE)_get_osfhandle(fd),0)==WAIT_OBJECT_0;
}
#else
/* 单槽保存原始终端设置：换 fd 时重新 tcgetattr，避免把 A 的设置恢复到 B 上 */
static inline int set_terminal_echo(int fd,int enable){
    static struct termios original_termios;
    static int saved_fd=-1;
    struct termios new_termios;

    if(saved_fd!=fd){
        if(tcgetattr(fd,&original_termios)==-1){
            input_log_err("set_terminal_echo: tcgetattr failed: %s\n",strerror(errno));
            return 1;
        }
        saved_fd=fd;
    }

    new_termios=original_termios;

    if(!enable){
        new_termios.c_lflag&=~(ECHO|ICANON|ECHOE|ECHOK|ECHONL);
        new_termios.c_lflag|=TOSTOP;
        new_termios.c_cc[VMIN]=1;
        new_termios.c_cc[VTIME]=0;
    }

    if(tcsetattr(fd,TCSANOW,&new_termios)==-1){
        input_log_err("set_terminal_echo: tcsetattr failed: %s\n",strerror(errno));
        return 1;
    }

    return 0;
}

static int input_readable(int fd){
    struct pollfd pfd;
    pfd.fd=fd;
    pfd.events=POLLIN;
    pfd.revents=0;
    int ret=poll(&pfd,1,0);
    return ret>0&&(pfd.revents&(POLLIN|POLLHUP|POLLERR));
}

#endif

/* 取一个待处理字节：优先消费 pending，stream 模式无可读数据时返回 1。
   返回 0 拿到字节(*out)、1 流暂停、2 EOF、-1 读错误 */
static int input_read_byte(input_buffer_t *buffer,int *out){
    if(buffer->pending>=0){
        *out=buffer->pending;
        buffer->pending=-1;
        return 0;
    }
    if(buffer->stream&&!input_readable(buffer->in)){
        return 1;
    }
    for(;;){
        char ch;
        int ret=read(buffer->in,&ch,1);
        if(ret==-1){
            if(errno==EINTR){
                continue;
            }
            input_log_err("input_read_byte: read failed: %s\n",strerror(errno));
            return -1;
        }
        if(ret==0){
            return 2;
        }
        *out=(unsigned char)ch;
        return 0;
    }
}

/* 保证 arr[size] 处有 '\0'，不改变 size */
static void input_nul(input_buffer_t *buffer){
    if(buffer->data.size+1>=buffer->data.real){
        if(da_resize(sizeof(char),&buffer->data,buffer->data.size+7)!=0){
            return ;
        }
    }
    buffer->data.arr[buffer->data.size]='\0';
}

static int input_end(input_buffer_t *buffer,int ret){
    if(buffer->auto_terminal){
        set_terminal_echo(buffer->in,1);
    }
    input_nul(buffer);
    return ret;
}

static int input_finish_line(input_buffer_t *buffer){
    input_echo_to_buf(buffer,"\n",1);
    input_echo_flush(buffer);
    if(!buffer->now_is_buffer){
        free(buffer->history.arr[buffer->history.size-1]);
        da_pop(sizeof(char*),&buffer->history);
    }
    buffer->now_is_buffer=1;
    buffer->done=1;
    return input_end(buffer,0);
}

int input_basic(input_buffer_t *buffer){
    if(!buffer){
        input_log_err("input_basic: buffer is NULL\n");
        return -1;
    }
    buffer->data.size=0;
    buffer->pos=0;
    buffer->done=0;
    buffer->pending=-1;

    if(buffer->prompt){
        input_output(buffer,buffer->prompt,strlen(buffer->prompt));
    }

    for(;;){
        if(buffer->stream&&!input_readable(buffer->in)){
            buffer->done=0;
            input_nul(buffer);
            return 0;
        }
        char c;
        int ret=read(buffer->in,&c,1);
        if(ret==-1){
            if(errno==EINTR){
                continue;
            }
            input_log_err("input_basic: read failed: %s\n",strerror(errno));
            buffer->done=0;
            input_nul(buffer);
            return -1;
        }
        if(ret==0){
            buffer->done=0;
            input_nul(buffer);
            return 1;
        }
        if(c=='\n'){
            buffer->done=1;
            input_nul(buffer);
            return 0;
        }
        if(da_add(sizeof(char),&buffer->data,&c)!=0){
            buffer->done=0;
            input_nul(buffer);
            return -1;
        }
    }
}

int input(input_buffer_t *buffer){
    if(!buffer){
        input_log_err("input: buffer is NULL\n");
        return -1;
    }
    if(!isatty(buffer->in)){
        return input_basic(buffer);
    }

    /* 重置行状态，保留历史与 echobuf 以便复用 */
    buffer->data.size=0;
    if(buffer->data.arr){
        buffer->data.arr[0]='\0';
    }
    buffer->pos=0;
    buffer->done=0;
    buffer->pending=-1;
    buffer->history_pos=buffer->history.size;
    buffer->now_is_buffer=1;

    if(!buffer->echobuf){
        buffer->echobuf=malloc(ECHO_BUF_SIZE);
        if(buffer->echobuf){
            buffer->echobuf_size=ECHO_BUF_SIZE;
        }else{
            input_log_err("input: malloc %d bytes failed: %s\n",ECHO_BUF_SIZE,strerror(errno));
            buffer->echobuf_size=0;
        }
    }
    buffer->arrange_pos=0;

    buffer->echowidth=0;
    if(buffer->prompt){
        input_echo_to_buf(buffer,buffer->prompt,strlen(buffer->prompt));
        input_echo_flush(buffer);
        size_t i=0;
        while(buffer->prompt[i]){
            buffer->echowidth+=input_char_width(&buffer->prompt[i]);
            int cl=input_char_len(&buffer->prompt[i]);
            i+=cl>0?(size_t)cl:1;
        }
    }

    if(buffer->auto_terminal){
        set_terminal_echo(buffer->in,0);
    }

    for(;;){
        int c;
        int sr=input_read_byte(buffer,&c);
        if(sr==1){
            buffer->done=0;
            return input_end(buffer,0);
        }
        if(sr==2){
            buffer->done=0;
            return input_end(buffer,1);
        }
        if(sr==-1){
            buffer->done=0;
            return input_end(buffer,-1);
        }

        if(c==0x04){
            buffer->done=0;
            return input_end(buffer,1);
        }
        if(c=='\n'){
            return input_finish_line(buffer);
        }
        if(buffer->no_handle_char){
            char cc=(char)c;
            input_insert(buffer,&cc,1);
            continue;
        }
        if(input_deal_keys(buffer,(unsigned char)c)==-1){
            int cr=input_normal_char(buffer,(unsigned char)c);
            if(cr==1){
                return input_finish_line(buffer);
            }
            if(cr==-1){
                buffer->done=0;
                return input_end(buffer,1);
            }
            if(cr==-2){
                buffer->done=0;
                return input_end(buffer,-1);
            }
        }
    }
}

/* 处理一个普通字符（可能是多字节）：补齐后续字节直到能转成宽字符再插入。
   返回 0 继续、1 遇到换行(整行结束)、-1 EOF、-2 读错误 */
static int input_normal_char(input_buffer_t *buffer,unsigned char c){
    char mb[8];
    memset(mb,0,sizeof(mb));
    mb[0]=(char)c;
    size_t got=1;
    int cl=input_char_len(mb);
    while(cl<=0){
        char ch;
        int rr=read(buffer->in,&ch,1);
        if(rr==0){
            return -1;
        }
        if(rr==-1){
            if(errno==EINTR){
                continue;
            }
            return -2;
        }
        if(ch=='\n'){
            return 1;
        }
        if(got+1>=sizeof(mb)){
            break;
        }
        mb[got++]=ch;
        cl=input_char_len(mb);
    }
    if(cl>0){
        input_insert(buffer,mb,(size_t)cl);
    }
    return 0;
}

/* 扫描第 i 个字节的候选按键：返回完整命中的下标（无则 n），
   并用 *any_prefix 报告是否还有可继续延伸的前缀 */
static size_t input_scan_keys(const input_key_config_t *cfg,size_t n,const char *buf,size_t i,int *any_prefix){
    *any_prefix=0;
    for(size_t j=0;j<n;j++){
        size_t len=strlen(cfg[j].key);
        if(i<len&&(unsigned char)cfg[j].key[i]==(unsigned char)buf[i]){
            if(i==len-1){
                return j;
            }
            *any_prefix=1;
        }
    }
    return n;
}

/* 按键分发：逐字节收窄候选按键。
   返回 0 命中并执行了回调、1 已把若干字节当文本插入、-1 首字节不是任何按键前缀 */
static int input_deal_keys(input_buffer_t *buffer,unsigned char c){
    const input_key_config_t *cfg=buffer->config?buffer->config:input_default_keys;
    size_t n=buffer->config?buffer->config_size:input_default_keys_size;
    char buf[16];
    size_t i=0;
    buf[i]=(char)c;
    for(;;){
        int any_prefix=0;
        size_t matched=input_scan_keys(cfg,n,buf,i,&any_prefix);
        if(matched<n){
            cfg[matched].func(buffer);
            return 0;
        }
        if(!any_prefix){
            /* buf[i] 不属于任何序列：插入此前收集的可打印字节，
               当前字节退回 pending，交主循环重新处理，避免丢字节 */
            input_insert_shown(buffer,buf,i);
            if(i>0){
                buffer->pending=(unsigned char)buf[i];
            }
            return i==0?-1:1;
        }
        if(i+1>=sizeof(buf)){
            input_insert_shown(buffer,buf,i+1);
            return 1;
        }
        char ch;
        int ret=read(buffer->in,&ch,1);
        if(ret<=0){
            input_insert_shown(buffer,buf,i+1);
            return 1;
        }
        i++;
        buf[i]=ch;
    }
}

static void input_insert_shown(input_buffer_t *buffer,const char *buf,size_t count){
    char echo[16];
    size_t n=0;
    for(size_t k=0;k<count;k++){
        if(IS_SHOWN(buf[k])){
            echo[n++]=buf[k];
        }
    }
    if(n){
        input_insert(buffer,echo,n);
    }
}

static size_t input_next_char(const char *str,size_t pos,size_t size){
    if(pos>=size){
        return pos;
    }
    wchar_t wc;
    int r=mbtowc(&wc,str+pos,size-pos);
    if(r<=0){
        return pos+1;
    }
    return pos+r;
}

static size_t input_last_char(const char *str,size_t pos){
    if(!pos){
        return 0;
    }
    wchar_t wc;
    size_t i=1;
    while(pos-i&&mbtowc(&wc,str+pos-i,MB_CUR_MAX)<0){
        i++;
    }
    return pos-i;
}

static size_t input_char_width(const char *c){
    wchar_t wc;
    int r=mbtowc(&wc,c,MB_CUR_MAX);
    if(r<0){
        return 0;
    }
#ifdef _WIN32
    int w=wc>=0x2E80?2:1;
#else
    int w=wcwidth(wc);
#endif
    return w<0?0:(size_t)w;
}

static int input_char_len(const char *c){
    wchar_t wc;
    return mbtowc(&wc,c,MB_CUR_MAX);
}

static size_t input_count_chars(const char *s,size_t size){
    size_t n=0,pos=0;
    while(pos<size){
        pos=input_next_char(s,pos,size);
        n++;
    }
    return n;
}

void input_insert(input_buffer_t *buffer,const char *c,size_t len){
    if(!buffer||!c||!len){
        return ;
    }
    if(buffer->limit){
        size_t cur=buffer->limit_count?input_count_chars(buffer->data.arr,buffer->data.size):buffer->data.size;
        size_t add=buffer->limit_count?input_count_chars(c,len):len;
        if(cur+add>buffer->limit){
            return ;
        }
    }
    if(buffer->data.size+len+1>=buffer->data.real){
        if(da_resize(sizeof(char),&buffer->data,buffer->data.size+len+7)!=0){
            return ;
        }
    }
    if(da_add_loc_range(sizeof(char),&buffer->data,c,len,buffer->pos)!=0){
        return ;
    }
    buffer->data.arr[buffer->data.size]='\0';
    input_output(buffer,buffer->data.arr+buffer->pos,buffer->data.size-buffer->pos);
    size_t dpos=buffer->pos+len;
    buffer->pos=buffer->data.size;
    input_to_pos(buffer,dpos);
}

static void input_clean_show(input_buffer_t *buffer,size_t tpos){
    size_t dpos=buffer->pos;
    size_t cnt=0,width=0;
    while(dpos<buffer->data.size){
        width=input_char_width(&buffer->data.arr[dpos]);
        input_echo_to_buf(buffer,"  ",width);
        dpos=input_next_char(buffer->data.arr,dpos,buffer->data.size);
        cnt+=width;
    }
    while(cnt){
        input_echo_to_buf(buffer,"\b",1);
        cnt--;
    }
    if(tpos<buffer->pos){
        dpos=buffer->pos;
        if(dpos==buffer->data.size){
            input_echo_to_buf(buffer,"\b \b",3);
            dpos=input_last_char(buffer->data.arr,dpos);
        }
        while(dpos>tpos){
            width=input_char_width(&buffer->data.arr[dpos]);
            input_echo_to_buf(buffer,"\b\b",width);
            input_echo_to_buf(buffer,"  ",width);
            input_echo_to_buf(buffer,"\b\b",width);
            dpos=input_last_char(buffer->data.arr,dpos);
        }
        buffer->pos=tpos;
    }
    input_echo_flush(buffer);
}

static void input_to_pos(input_buffer_t *buffer,size_t tpos){
    if(tpos>buffer->pos){
        buffer->pos=input_to_pos_next(buffer,buffer->pos,tpos);
    }else if(tpos<buffer->pos){
        buffer->pos=input_to_pos_back(buffer,buffer->pos,tpos);
    }
    input_echo_flush(buffer);
}

static size_t input_to_pos_next(input_buffer_t *buffer,size_t dpos,size_t tpos){
    while(dpos<tpos){
        if(buffer->data.arr[dpos]=='\n'){
            input_echo_to_buf(buffer,"\n\r",2);
        }else{
            input_echo_to_buf(buffer,"\033[C\033[C",3*input_char_width(&buffer->data.arr[dpos]));
        }
        dpos=input_next_char(buffer->data.arr,dpos,buffer->data.size);
    }
    return dpos;
}

static size_t input_to_pos_back(input_buffer_t *buffer,size_t dpos,size_t tpos){
    while(dpos>tpos){
        dpos=input_last_char(buffer->data.arr,dpos);
        if(buffer->data.arr[dpos]=='\n'){
            input_echo_to_buf(buffer,"\033[A\r",4);
            size_t i=dpos;
            size_t width=0;
            while(buffer->data.arr[i]!='\n'&&i){
                i=input_last_char(buffer->data.arr,i);
                width+=input_char_width(&buffer->data.arr[i]);
            }
            if(i==0){
                width+=buffer->echowidth;
            }
            for(size_t k=0;k<width;k++){
                input_echo_to_buf(buffer,"\033[C",3);
            }
        }else{
            input_echo_to_buf(buffer,"\033[D\033[D",3*input_char_width(&buffer->data.arr[dpos]));
        }
    }
    return dpos;
}

void input_backspace(input_buffer_t *buffer){
    if(!buffer->pos){
        return ;
    }
    size_t dpos=input_last_char(buffer->data.arr,buffer->pos),opos=buffer->pos;
    input_to_pos(buffer,dpos);
    input_clean_show(buffer,buffer->pos);
    memmove(buffer->data.arr+dpos,buffer->data.arr+opos,buffer->data.size-opos);
    buffer->data.size-=opos-dpos;
    buffer->data.arr[buffer->data.size]='\0';
    input_output(buffer,buffer->data.arr+buffer->pos,buffer->data.size-buffer->pos);
    buffer->pos=buffer->data.size;
    input_to_pos(buffer,dpos);
}

void input_delete(input_buffer_t *buffer){
    if(buffer->pos>=buffer->data.size){
        return ;
    }
    size_t dpos=input_next_char(buffer->data.arr,buffer->pos,buffer->data.size);
    if(buffer->pos==buffer->data.size-1){
        input_clean_show(buffer,buffer->pos);
        buffer->data.size-=dpos-buffer->pos;
        buffer->data.arr[buffer->data.size]='\0';
        return ;
    }
    input_clean_show(buffer,buffer->pos);
    memmove(buffer->data.arr+buffer->pos,buffer->data.arr+dpos,buffer->data.size-dpos);
    buffer->data.size-=dpos-buffer->pos;
    buffer->data.arr[buffer->data.size]='\0';
    input_output(buffer,buffer->data.arr+buffer->pos,buffer->data.size-buffer->pos);
    dpos=buffer->pos;
    buffer->pos=buffer->data.size;
    input_to_pos(buffer,dpos);
}

void input_left(input_buffer_t *buffer){
    if(!buffer->pos){
        return ;
    }
    size_t dpos=input_last_char(buffer->data.arr,buffer->pos);
    input_output(buffer,"\033[D\033[D",3*input_char_width(&buffer->data.arr[dpos]));
    buffer->pos=dpos;
}

void input_right(input_buffer_t *buffer){
    if(buffer->pos>=buffer->data.size){
        return ;
    }
    size_t dpos=input_next_char(buffer->data.arr,buffer->pos,buffer->data.size);
    input_output(buffer,"\033[C\033[C",3*input_char_width(&buffer->data.arr[buffer->pos]));
    buffer->pos=dpos;
}

void input_to_start(input_buffer_t *buffer){
    input_to_pos(buffer,0);
}

void input_to_end(input_buffer_t *buffer){
    input_to_pos(buffer,buffer->data.size);
}

void input_last_word(input_buffer_t *buffer){
    if(!buffer->pos){
        return ;
    }
    size_t dpos=input_last_char(buffer->data.arr,buffer->pos);
    int legal=IS_LEGAL(buffer->data.arr[dpos]);
    if(!legal){
        while(dpos&&!IS_LEGAL(buffer->data.arr[dpos])){
            dpos=input_last_char(buffer->data.arr,dpos);
        }
    }
    while(dpos&&IS_LEGAL(buffer->data.arr[dpos])){
        dpos=input_last_char(buffer->data.arr,dpos);
    }
    if(!IS_LEGAL(buffer->data.arr[dpos])){
        dpos=input_next_char(buffer->data.arr,dpos,buffer->data.size);
    }
    input_to_pos(buffer,dpos);
}

void input_next_word(input_buffer_t *buffer){
    if(buffer->pos>=buffer->data.size){
        return ;
    }
    int legal=IS_LEGAL(buffer->data.arr[buffer->pos]);
    size_t dpos=buffer->pos;
    if(!legal){
        while(dpos<buffer->data.size&&!IS_LEGAL(buffer->data.arr[dpos])){
            dpos=input_next_char(buffer->data.arr,dpos,buffer->data.size);
        }
    }
    while(dpos<buffer->data.size&&IS_LEGAL(buffer->data.arr[dpos])){
        dpos=input_next_char(buffer->data.arr,dpos,buffer->data.size);
    }
    input_to_pos(buffer,dpos);
}

void input_clear_left(input_buffer_t *buffer){
    while(buffer->pos){
        input_backspace(buffer);
    }
}

void input_clear_right(input_buffer_t *buffer){
    while(buffer->pos!=buffer->data.size){
        input_delete(buffer);
    }
}

void input_clear_last_word(input_buffer_t *buffer){
    if(!buffer->pos){
        return ;
    }
    size_t dpos=input_last_char(buffer->data.arr,buffer->pos);
    int legal=IS_LEGAL(buffer->data.arr[dpos]);
    if(!legal){
        while(dpos&&!IS_LEGAL(buffer->data.arr[dpos])){
            dpos=input_last_char(buffer->data.arr,dpos);
        }
    }
    while(dpos&&IS_LEGAL(buffer->data.arr[dpos])){
        dpos=input_last_char(buffer->data.arr,dpos);
    }
    if(!IS_LEGAL(buffer->data.arr[dpos])){
        dpos=input_next_char(buffer->data.arr,dpos,buffer->data.size);
    }
    size_t opos=buffer->pos;
    input_to_pos(buffer,dpos);
    input_clean_show(buffer,buffer->pos);
    memmove(buffer->data.arr+dpos,buffer->data.arr+opos,buffer->data.size-opos);
    buffer->data.size-=opos-dpos;
    buffer->data.arr[buffer->data.size]='\0';
    input_output(buffer,buffer->data.arr,buffer->data.size-buffer->pos);
    buffer->pos=buffer->data.size;
    input_to_pos(buffer,dpos);
}

/* 用 realloc 载入历史行，失败时保留原内容，不像旧实现那样先清空再 malloc */
static int input_load_history(input_buffer_t *buffer,const char *line){
    size_t len=strlen(line);
    if(da_resize(sizeof(char),&buffer->data,len+7)!=0){
        return 127;
    }
    memcpy(buffer->data.arr,line,len);
    buffer->data.arr[len]='\0';
    buffer->data.size=len;
    buffer->pos=len;
    return 0;
}

void input_last_history(input_buffer_t *buffer){
    if(!buffer->history_pos){
        return ;
    }
    input_clean_show(buffer,0);
    if(buffer->now_is_buffer){
        size_t size=buffer->data.size+1;
        char *p=malloc(size);
        if(!p){
            input_log_err("input_last_history: malloc %zu bytes failed: %s\n",size,strerror(errno));
            return ;
        }
        if(buffer->data.size){
            memcpy(p,buffer->data.arr,buffer->data.size);
        }
        p[buffer->data.size]='\0';
        if(da_add(sizeof(char*),&buffer->history,&p)!=0){
            free(p);
            return ;
        }
        buffer->now_is_buffer=0;
    }
    buffer->history_pos--;
    if(input_load_history(buffer,buffer->history.arr[buffer->history_pos])!=0){
        return ;
    }
    input_output(buffer,buffer->data.arr,buffer->data.size);
}

void input_next_history(input_buffer_t *buffer){
    if(!buffer->history.size||buffer->history_pos>=buffer->history.size-1){
        return ;
    }
    input_clean_show(buffer,0);
    buffer->history_pos++;
    if(input_load_history(buffer,buffer->history.arr[buffer->history_pos])!=0){
        return ;
    }
    if(buffer->history_pos==buffer->history.size-1){
        free(buffer->history.arr[buffer->history.size-1]);
        da_pop(sizeof(char*),&buffer->history);
        buffer->now_is_buffer=1;
    }
    input_output(buffer,buffer->data.arr,buffer->data.size);
}

void input_add_history(input_buffer_t *buffer,const char *line){
    if(!buffer||!line){
        input_log_err("input_add_history: buffer or line is NULL\n");
        return ;
    }
    size_t size=strlen(line)+1;
    char *str=malloc(size);
    if(!str){
        input_log_err("input_add_history: malloc %zu bytes failed: %s\n",size,strerror(errno));
        return ;
    }
    memcpy(str,line,size);
    if(da_add(sizeof(char*),&buffer->history,&str)!=0){
        free(str);
        return ;
    }
    buffer->history_pos=buffer->history.size;
}

static inline void input_output(input_buffer_t *buffer,const char *s,size_t l){
    if(!buffer->echo||!l){
        return ;
    }
    if(write(buffer->out,s,l)<0){
        input_log_err("input_output: write failed: %s\n",strerror(errno));
    }
}

static void input_echo_to_buf(input_buffer_t *buffer,const char *str,size_t size){
    if(!buffer->echo||!size){
        return ;
    }
    if(!buffer->echobuf||!buffer->echobuf_size){
        input_output(buffer,str,size);
        return ;
    }
    if(size>=buffer->echobuf_size){
        input_echo_flush(buffer);
        input_output(buffer,str,size);
    }else if(buffer->arrange_pos+size>=buffer->echobuf_size){
        input_echo_flush(buffer);
        memcpy(buffer->echobuf+buffer->arrange_pos,str,size);
        buffer->arrange_pos+=size;
    }else{
        memcpy(buffer->echobuf+buffer->arrange_pos,str,size);
        buffer->arrange_pos+=size;
    }
}

static void input_echo_flush(input_buffer_t *buffer){
    if(!buffer->arrange_pos){
        return ;
    }
    input_output(buffer,buffer->echobuf,buffer->arrange_pos);
    buffer->arrange_pos=0;
}

#ifdef INPUT_READLINE_COMPAT

input_buffer_t input_readline_buffer;
static int input_readline_ready=0;

static void input_readline_prepare(void){
    if(!input_readline_ready){
        input_init(&input_readline_buffer);
        input_readline_ready=1;
    }
}

char *readline(const char *prompt){
    input_readline_prepare();
    input_readline_buffer.prompt=prompt;
    int ret=input(&input_readline_buffer);
    if(ret!=0){
        da_clear(&input_readline_buffer.data);
        return NULL;
    }
    /* 把行内存交给调用者 free，缓冲区只保留历史与 echobuf 供下次复用 */
    char *line=input_readline_buffer.data.arr;
    input_readline_buffer.data.arr=NULL;
    input_readline_buffer.data.size=0;
    input_readline_buffer.data.real=0;
    return line;
}

void add_history(const char *line){
    input_readline_prepare();
    input_add_history(&input_readline_buffer,line);
}

#endif

#ifndef DARRAY_H

/* 动态数组头：不直接按具体元素类型去别名访问调用方的数组头，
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

static inline int da_add(size_t tp_size,void *array,const void *buf){
    da_generic_t header;
    da_load_header(array,&header);
    if(header.size+1>=header.real){
        size_t real=header.real*3/2+1;
        void *p=realloc(header.arr,real*tp_size);
        if(!p){
            input_log_err("da_add: realloc %zu bytes failed: %s\n",real*tp_size,strerror(errno));
            return 127;
        }
        header.arr=p;
        header.real=real;
    }
    memcpy((char *)header.arr+header.size*tp_size,buf,tp_size);
    header.size++;
    da_store_header(array,&header);
    return 0;
}

static inline int da_add_loc_range(size_t tp_size,void *array,const void *buf,size_t n,size_t i){
    da_generic_t header;
    da_load_header(array,&header);
    if(i>header.size){
        input_log_err("da_add_loc_range: index %zu > size %zu\n",i,header.size);
        return 127;
    }
    if(n==0){
        return 0;
    }
    if(n>~(size_t)0-header.size){
        input_log_err("da_add_loc_range: size overflow\n");
        return 127;
    }
    if(header.size+n>header.real){
        void *p=realloc(header.arr,(header.size+n)*tp_size);
        if(!p){
            input_log_err("da_add_loc_range: realloc %zu bytes failed: %s\n",(header.size+n)*tp_size,strerror(errno));
            return 127;
        }
        header.arr=p;
        header.real=header.size+n;
    }
    memmove((char *)header.arr+tp_size*(i+n),(char *)header.arr+tp_size*i,tp_size*(header.size-i));
    memcpy((char *)header.arr+tp_size*i,buf,tp_size*n);
    header.size+=n;
    da_store_header(array,&header);
    return 0;
}

static inline int da_resize(size_t tp_size,void *array,size_t size){
    da_generic_t header;
    da_load_header(array,&header);
    void *p=realloc(header.arr,size*tp_size);
    if(!p){
        input_log_err("da_resize: realloc %zu bytes failed: %s\n",size*tp_size,strerror(errno));
        return 127;
    }
    header.arr=p;
    header.real=size;
    if(header.real<header.size){
        header.size=header.real;
    }
    da_store_header(array,&header);
    return 0;
}

static inline int da_fake_pop(size_t tp_size,void *array){
    da_generic_t header;
    da_load_header(array,&header);
    if(header.size<header.real/2){
        void *p=realloc(header.arr,header.real/2*tp_size);
        if(p){
            header.arr=p;
            header.real/=2;
            da_store_header(array,&header);
        }else{
            input_log_err("da_fake_pop: realloc %zu bytes failed: %s\n",header.real/2*tp_size,strerror(errno));
        }
    }
    return 0;
}

static inline int da_pop(size_t tp_size,void *array){
    da_generic_t header;
    da_load_header(array,&header);
    if(!header.size){
        return 0;
    }
    header.size--;
    da_store_header(array,&header);
    return da_fake_pop(tp_size,array);
}

static inline int da_clear(void *array){
    da_generic_t header;
    da_load_header(array,&header);
    free(header.arr);
    memset(array,0,sizeof(da_generic_t));
    return 0;
}

#endif

#undef IS_SHOWN
#undef IS_LEGAL

#ifdef UNDEF_ECHO_BUF_SIZE
#undef ECHO_BUF_SIZE
#undef UNDEF_ECHO_BUF_SIZE
#endif

#undef input_log_err

#endif

#endif
