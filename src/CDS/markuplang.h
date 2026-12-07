#ifndef MARKUPLANG_H
#define MARKUPLANG_H

#include <stddef.h>

typedef enum {
    HTML_NULL,
    HTML_STRING,
    HTML_ELEMENTS
}html_type_t;

typedef struct {
    char *key;
    char *content;  /* 没有等号的属性为 NULL，显式空值为 ""。 */
}html_attribute_t;

typedef struct html_element_t {
    char *tag;
    html_attribute_t *attr;
    size_t size;  /* 属性数 */

    html_type_t type;
    char *text;  /* HTML_STRING 节点。 */
    struct html_element_t *content;  /* HTML_ELEMENTS 节点的有序子节点，可混合元素和文本。 */
    size_t content_size;
}html_element_t;

typedef struct {
    html_element_t *elements;  /* 有序根节点，可混合元素和文本。 */
    size_t size;
}html_t;

/* 从文件或以 '\0' 结尾的内存解析 HTML 片段。支持 p、li、dt、dd 的隐式闭合，最多嵌套 256 层。
   成功返回独立持有数据的树，失败返回 NULL。用 html_unload 释放整棵树。 */
html_t *html_load(const char *filename);
html_t *html_load_from(const char *file);
void html_unload(html_t *file);

#ifdef MARKUPLANG_IMPLEMENTATION

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef MARKUPLANG_DEBUG_OUTPUT
#define html_log_err(...) fprintf(stderr,__VA_ARGS__)
#else
#define html_log_err(...) ((void)0)
#endif

#define HTML_MAX_DEPTH 256
#define HTML_SPACE " \t\r\n\f"
/* 字符和指针参数只传入没有副作用的表达式。 */
#define HTML_ASCII_LOWER(c) ((c)>='A'&&(c)<='Z'?(c)+('a'-'A'):(c))
#define HTML_IS_ALPHA(c) (((c)>='A'&&(c)<='Z')||((c)>='a'&&(c)<='z'))
#define HTML_IS_NAME_CHAR(c) (HTML_IS_ALPHA(c)||((c)>='0'&&(c)<='9')||\
    (c)=='-'||(c)=='_'||(c)==':'||(c)=='.'||(c)>=0x80)
#define HTML_IS_MARKUP(p) ((p)[0]=='<'&&\
    ((p)[1]=='!'||(p)[1]=='/'||HTML_IS_ALPHA((unsigned char)(p)[1])))

static void *html_reserve(void *items,size_t *capacity,size_t count,size_t width){
    if(count<=*capacity){
        return items;
    }
    size_t limit=(size_t)PTRDIFF_MAX/width;
    if(count>limit){
        html_log_err("html_reserve: size overflow\n");
        return NULL;
    }
    size_t next=*capacity<=limit/2?*capacity*2:limit;
    if(next<count){
        next=count;
    }
    void *result=realloc(items,next*width);
    if(result==NULL){
        html_log_err("html_reserve: out of memory\n");
        return NULL;
    }
    *capacity=next;
    return result;
}

static void html_free_nodes(html_element_t *nodes,size_t size){
    for(size_t i=0;i<size;i++){
        html_element_t *node=&nodes[i];
        for(size_t j=0;j<node->size;j++){
            free(node->attr[j].key);
            free(node->attr[j].content);
        }
        free(node->attr);
        free(node->tag);
        free(node->text);
        html_free_nodes(node->content,node->content_size);
    }
    free(nodes);
}

void html_unload(html_t *file){
    if(file!=NULL){
        html_free_nodes(file->elements,file->size);
        free(file);
    }
}

/* 仅折叠 ASCII 大小写，其他字节原样比较。 */
static const char *html_match_prefix(const char *p,const char *name){
    while(*name!='\0'){
        if(HTML_ASCII_LOWER((unsigned char)*p)!=(unsigned char)*name){
            return NULL;
        }
        p++;
        name++;
    }
    return p;
}

static char *html_copy_name(const char *begin,const char *end){
    size_t length=(size_t)(end-begin);
    char *name=malloc(length+1);
    if(name==NULL){
        html_log_err("html_copy_name: out of memory\n");
        return NULL;
    }
    for(size_t i=0;i<length;i++){
        ((unsigned char *)name)[i]=HTML_ASCII_LOWER((unsigned char)begin[i]);
    }
    name[length]='\0';
    return name;
}

static size_t html_encode_utf8(unsigned long code,unsigned char *out){
    if(code<0x80){
        out[0]=(unsigned char)code;
        return 1;
    }
    if(code<0x800){
        out[0]=(unsigned char)(0xc0|(code>>6));
        out[1]=(unsigned char)(0x80|(code&0x3f));
        return 2;
    }
    if(code<0x10000){
        out[0]=(unsigned char)(0xe0|(code>>12));
        out[1]=(unsigned char)(0x80|((code>>6)&0x3f));
        out[2]=(unsigned char)(0x80|(code&0x3f));
        return 3;
    }
    out[0]=(unsigned char)(0xf0|(code>>18));
    out[1]=(unsigned char)(0x80|((code>>12)&0x3f));
    out[2]=(unsigned char)(0x80|((code>>6)&0x3f));
    out[3]=(unsigned char)(0x80|(code&0x3f));
    return 4;
}

static const char *html_numeric_entity(const char *p,const char *end,unsigned long *code){
    unsigned long base=10;
    if(p<end&&(*p=='x'||*p=='X')){
        base=16;
        p++;
    }
    const char *begin=p;
    unsigned long value=0;
    while(p<end){
        unsigned char c=HTML_ASCII_LOWER((unsigned char)*p);
        unsigned long digit;
        if(c>='0'&&c<='9'){
            digit=(unsigned long)(c-'0');
        }else if(base==16&&c>='a'&&c<='f'){
            digit=(unsigned long)(c-'a'+10);
        }else{
            break;
        }
        if(value<=0x10ffff){
            value=value*base+digit;
        }
        p++;
    }
    if(p==begin||p==end||*p!=';'){
        return NULL;
    }
    if(value==0||value>0x10ffff||(value>=0xd800&&value<=0xdfff)){
        value=0xfffd;
    }
    *code=value;
    return p+1;
}

static const char *html_read_entity(const char *p,const char *end,unsigned long *code){
    static const struct {
        const char *name;
        unsigned long code;
    } named[]={
        {"amp;",'&'},{"lt;",'<'},{"gt;",'>'},{"quot;",'"'},{"apos;",'\''},
        {"nbsp;",0xa0},{"copy;",0xa9},{"reg;",0xae},{"trade;",0x2122},
        {"ndash;",0x2013},{"mdash;",0x2014},{"hellip;",0x2026}
    };
    if(p<end&&*p=='#'){
        return html_numeric_entity(p+1,end,code);
    }
    for(size_t i=0;i<sizeof(named)/sizeof(named[0]);i++){
        size_t length=strlen(named[i].name);
        if((size_t)(end-p)>=length&&memcmp(p,named[i].name,length)==0){
            *code=named[i].code;
            return p+length;
        }
    }
    return NULL;
}

static char *html_copy_text(const char *begin,const char *end,int decode){
    size_t length=(size_t)(end-begin);
    char *text=malloc(length+1);
    if(text==NULL){
        html_log_err("html_copy_text: out of memory\n");
        return NULL;
    }
    size_t used=0;
    /* 支持的引用写成 UTF-8 后始终短于原引用，输出不会超过输入长度。 */
    while(begin<end){
        if(decode&&*begin=='&'){
            unsigned long code;
            const char *after=html_read_entity(begin+1,end,&code);
            if(after!=NULL){
                used+=html_encode_utf8(code,(unsigned char *)text+used);
                begin=after;
                continue;
            }
        }
        text[used++]=*begin++;
    }
    text[used]='\0';
    return text;
}

static int html_read_attr_value(const char **cursor,const char **begin,const char **end){
    const char *p=*cursor+strspn(*cursor,HTML_SPACE);
    char quote=*p;
    if(quote=='\''||quote=='"'){
        *begin=++p;
        p=strchr(p,quote);
        if(p==NULL){
            return 0;
        }
        *end=p++;
    }else{
        *begin=p;
        p+=strcspn(p,HTML_SPACE ">\"'`=<");
        if(p==*begin){
            return 0;
        }
        *end=p;
    }
    *cursor=p;
    return 1;
}

static int html_parse_attribute(const char **cursor,html_element_t *node,size_t *capacity){
    const char *begin=*cursor;
    const char *end=begin+strcspn(begin,HTML_SPACE "=/>\"'`<");
    if(begin==end){
        return 0;
    }
    const char *p=end+strspn(end,HTML_SPACE);
    const char *value=NULL;
    const char *value_end=NULL;
    if(*p=='='){
        p++;
        if(!html_read_attr_value(&p,&value,&value_end)){
            return 0;
        }
        *cursor=p;
    }else{
        *cursor=end;
    }

    for(size_t i=0;i<node->size;i++){
        if(html_match_prefix(begin,node->attr[i].key)==end){
            return 1;  /* 重复属性保留第一次出现的值。 */
        }
    }
    html_attribute_t *attrs=html_reserve(node->attr,capacity,node->size+1,sizeof(*attrs));
    if(attrs==NULL){
        return 0;
    }
    node->attr=attrs;
    html_attribute_t *attr=&attrs[node->size++];
    attr->content=NULL;
    attr->key=html_copy_name(begin,end);
    if(attr->key==NULL){
        return 0;
    }
    if(value!=NULL){
        attr->content=html_copy_text(value,value_end,1);
        return attr->content!=NULL;
    }
    return 1;
}

static const char *html_tag_in(const char *p,const char *const names[],size_t count){
    for(size_t i=0;i<count;i++){
        const char *end=html_match_prefix(p,names[i]);
        if(end!=NULL&&!HTML_IS_NAME_CHAR((unsigned char)*end)){
            return end;
        }
    }
    return NULL;
}

#define HTML_TAG_IN(p,names) html_tag_in(p,names,sizeof(names)/sizeof((names)[0]))
static const char *const html_void_names[]={
    "area","base","br","col","embed","hr","img","input","link","meta",
    "param","source","track","wbr"
};

static int html_parse_start(const char **cursor,html_element_t *node,int *closed){
    const char *begin=*cursor+1;
    const char *p=begin;
    while(HTML_IS_NAME_CHAR((unsigned char)*p)){
        p++;
    }
    node->tag=html_copy_name(begin,p);
    if(node->tag==NULL){
        return 0;
    }

    size_t capacity=0;
    for(;;){
        const char *next=p+strspn(p,HTML_SPACE);
        if(*next=='>'){
            *cursor=next+1;
            break;
        }
        if(*next=='/'&&next[1]=='>'){
            /* HTML 按钮的文字一直延续到结束标签。 */
            *closed=strcmp(node->tag,"button")!=0;
            *cursor=next+2;
            return 1;
        }
        if((next==p&&(p[-1]!='"'&&p[-1]!='\''))||!html_parse_attribute(&next,node,&capacity)){
            return 0;
        }
        p=next;
    }

    *closed=HTML_TAG_IN(node->tag,html_void_names)!=NULL;
    return 1;
}

static const char *html_after_close(const char *p,const char *tag){
    if(tag==NULL||p[0]!='<'||p[1]!='/'){
        return NULL;
    }
    p=html_match_prefix(p+2,tag);
    if(p!=NULL){
        p+=strspn(p,HTML_SPACE);
        if(*p=='>'){
            return p+1;
        }
    }
    return NULL;
}

static const char *html_skip_declaration(const char *p){
    if(strncmp(p,"<!--",4)==0){
        p=strstr(p+4,"-->");
        return p==NULL?NULL:p+3;
    }
    p=html_match_prefix(p+2,"doctype");
    if(p==NULL||strspn(p,HTML_SPACE)==0){
        return NULL;
    }
    while(*p!='\0'){
        if(*p=='>'){
            return p+1;
        }
        if(*p=='\''||*p=='"'){
            p=strchr(p+1,*p);
            if(p==NULL){
                return NULL;
            }
        }
        p++;
    }
    return NULL;
}

static html_element_t *html_add_node(html_element_t **nodes,size_t *size,size_t *capacity,html_type_t type){
    html_element_t *items=html_reserve(*nodes,capacity,*size+1,sizeof(*items));
    if(items==NULL){
        return NULL;
    }
    *nodes=items;
    html_element_t *node=&items[(*size)++];
    *node=(html_element_t){.type=type};
    return node;
}

static int html_parse_raw(const char **cursor,html_element_t *node,int decode){
    const char *begin=*cursor;
    const char *end=begin;
    const char *after=NULL;
    while(*end!='\0'){
        after=html_after_close(end,node->tag);
        if(after!=NULL){
            break;
        }
        end++;
    }
    if(after==NULL){
        return 0;
    }
    *cursor=after;
    if(begin==end){
        return 1;
    }
    size_t capacity=0;
    html_element_t *text=html_add_node(&node->content,&node->content_size,&capacity,HTML_STRING);
    if(text==NULL){
        return 0;
    }
    text->text=html_copy_text(begin,end,decode);
    return text->text!=NULL;
}

static int html_parse_nodes(const char **cursor,const char *tag,html_element_t **nodes,size_t *size,size_t depth){
    static const char *const paragraph_end[]={
        "address","article","aside","blockquote","details","div","dl","dt","dd","fieldset",
        "figcaption","figure","footer","form","h1","h2","h3","h4","h5","h6","header","hgroup",
        "hr","li","main","menu","nav","ol","p","pre","search","section","table","ul"
    };
    static const char *const definition_tags[]={"dt","dd"};
    int definition=tag!=NULL&&HTML_TAG_IN(tag,definition_tags)!=NULL;
    int paragraph=tag!=NULL&&strcmp(tag,"p")==0;
    int list_item=tag!=NULL&&strcmp(tag,"li")==0;
    size_t capacity=0;
    while(**cursor!='\0'){
        const char *p=*cursor;
        if(!HTML_IS_MARKUP(p)){
            do{
                p++;
            }while(*p!='\0'&&!HTML_IS_MARKUP(p));
            html_element_t *text=html_add_node(nodes,size,&capacity,HTML_STRING);
            if(text==NULL){
                return 0;
            }
            text->text=html_copy_text(*cursor,p,1);
            if(text->text==NULL){
                return 0;
            }
            *cursor=p;
            continue;
        }
        if(p[1]=='/'){
            const char *after=html_after_close(p,tag);
            if(after!=NULL){
                *cursor=after;
                return 1;
            }
            const char *end=HTML_TAG_IN(p+2,html_void_names);
            if(end!=NULL){
                end+=strspn(end,HTML_SPACE);
                if(*end=='>'){
                    *cursor=end+1;
                    continue;
                }
            }
            return paragraph||list_item||definition;
        }
        if(p[1]=='!'){
            p=html_skip_declaration(p);
            if(p==NULL){
                return 0;
            }
            *cursor=p;
            continue;
        }
        const char *li_end=list_item?html_match_prefix(p+1,"li"):NULL;
        if((definition&&HTML_TAG_IN(p+1,definition_tags)!=NULL)||
            (paragraph&&HTML_TAG_IN(p+1,paragraph_end)!=NULL)||
            (li_end!=NULL&&!HTML_IS_NAME_CHAR((unsigned char)*li_end))){
            return 1;
        }
        if(depth==HTML_MAX_DEPTH){
            html_log_err("html_parse_nodes: nesting limit exceeded\n");
            return 0;
        }
        html_element_t *node=html_add_node(nodes,size,&capacity,HTML_ELEMENTS);
        int closed=0;
        if(node==NULL||!html_parse_start(cursor,node,&closed)){
            return 0;
        }
        if(closed){
            continue;
        }
        const char *name=node->tag;
        int decode=strcmp(name,"title")==0||strcmp(name,"textarea")==0;
        int raw=decode||strcmp(name,"script")==0||strcmp(name,"style")==0||strcmp(name,"xmp")==0||
            strcmp(name,"iframe")==0||strcmp(name,"noembed")==0||strcmp(name,"noframes")==0;
        int ok=raw?html_parse_raw(cursor,node,decode)
            :html_parse_nodes(cursor,name,&node->content,&node->content_size,depth+1);
        if(!ok){
            return 0;
        }
    }
    return tag==NULL||paragraph||list_item||definition;
}

html_t *html_load_from(const char *file){
    if(file==NULL){
        html_log_err("html_load_from: file is NULL\n");
        return NULL;
    }
    html_t *doc=malloc(sizeof(*doc));
    if(doc==NULL){
        html_log_err("html_load_from: out of memory\n");
        return NULL;
    }
    *doc=(html_t){0};
    const char *p=strncmp(file,"\xef\xbb\xbf",3)==0?file+3:file;
    if(!html_parse_nodes(&p,NULL,&doc->elements,&doc->size,0)){
        html_log_err("html_load_from: parsing failed at byte %zu\n",(size_t)(p-file));
        html_unload(doc);
        return NULL;
    }
    return doc;
}

static char *html_read_file(FILE *fp){
    char *file=NULL;
    size_t size=0;
    size_t capacity=0;
    char chunk[4096];
    size_t count;
    do{
        count=fread(chunk,1,sizeof(chunk),fp);
        if(ferror(fp)||memchr(chunk,'\0',count)!=NULL||count>(size_t)-1-size-1){
            html_log_err("html_read_file: read error, embedded NUL or size overflow\n");
            free(file);
            return NULL;
        }
        char *next=html_reserve(file,&capacity,size+count+1,sizeof(*file));
        if(next==NULL){
            free(file);
            return NULL;
        }
        file=next;
        memcpy(file+size,chunk,count);
        size+=count;
    }while(count==sizeof(chunk));
    file[size]='\0';
    return file;
}

html_t *html_load(const char *filename){
    if(filename==NULL){
        html_log_err("html_load: filename is NULL\n");
        return NULL;
    }
    FILE *fp=fopen(filename,"rb");
    if(fp==NULL){
        html_log_err("html_load: cannot open %s\n",filename);
        return NULL;
    }
    char *file=html_read_file(fp);
    fclose(fp);
    if(file==NULL){
        return NULL;
    }
    html_t *doc=html_load_from(file);
    free(file);
    return doc;
}

#undef HTML_TAG_IN
#undef HTML_IS_MARKUP
#undef HTML_IS_NAME_CHAR
#undef HTML_IS_ALPHA
#undef HTML_ASCII_LOWER
#undef HTML_SPACE
#undef HTML_MAX_DEPTH
#undef html_log_err

#endif
#endif
