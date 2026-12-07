#ifndef RBTREE_H
#define RBTREE_H

#include <stddef.h>

/* 声明一个 {key, value} 结构：rbtree_key_t(int,char *) kv; 是一个变量，
   typedef rbtree_key_t(int,char *) kv_t; 是一个类型。
   key 必须排在前面：rbtree_insert / rbtree_find / rbtree_erase 收到的都是它的地址 */
#define rbtree_key_t(k,v) \
struct{\
    k key;\
    v value;\
}

/* 比较两个键：a 排在 b 前面返回负数，相等返回 0，排在后面返回正数（和 strcmp、qsort 一致） */
typedef int(*rbtree_cmp_func)(void*,void*);

typedef struct rbtree_node_t{
    struct rbtree_node_t *parent;
    struct rbtree_node_t *children[2];   /* 0 是左孩子，1 是右孩子 */
    unsigned color:1;                    /* 0 黑，1 红 */
    size_t size;                         /* 子树里的节点数，含自己 */

    char key[];                          /* key 的字节，后面紧跟 value 的字节 */
}rbtree_node_t;

typedef struct {
    rbtree_node_t *root;
    size_t ksize,vsize;                  /* key、value 各占的字节数 */
    rbtree_cmp_func cmp;
}rbtree_t;

int rbtree_init(rbtree_t *t,size_t ksize,size_t vsize,rbtree_cmp_func cmp);
int rbtree_insert(rbtree_t *t,void *key);
int rbtree_erase(rbtree_t *t,void *key);
void *rbtree_find(rbtree_t *t,void *key);
size_t rbtree_size(rbtree_t *t);
void *rbtree_at(rbtree_t *t,size_t index);
int rbtree_clear(rbtree_t *t);

#ifdef RBTREE_IMPLEMENTATION

#include <stdlib.h>
#include <string.h>

#ifdef RBTREE_DEBUG_OUTPUT
#include <stdio.h>
#include <errno.h>
#define rbtree_log_err(...) fprintf(stderr,__VA_ARGS__)
#else
#define rbtree_log_err(...) ((void)0)
#endif

/* children 的下标和 color 的取值 */
#define RBTREE_LEFT 0
#define RBTREE_RIGHT 1
#define RBTREE_BLACK 0
#define RBTREE_RED 1

static size_t rbtree_child_size(rbtree_node_t *node){
    return node==NULL?0:node->size;
}

/* 子树大小只在旋转和增删时变，每次都从两个孩子重算，不做增量维护 */
static void rbtree_update_size(rbtree_node_t *node){
    node->size=1+rbtree_child_size(node->children[RBTREE_LEFT])+
        rbtree_child_size(node->children[RBTREE_RIGHT]);
}

/* 按 cmp 往下找键等于 key 的节点；找不到返回 NULL */
static rbtree_node_t *rbtree_find_node(rbtree_t *t,const void *key){
    rbtree_node_t *cur=t->root;
    while(cur!=NULL){
        int res=t->cmp((void *)key,cur->key);
        if(res==0){
            return cur;
        }
        cur=cur->children[res<0?RBTREE_LEFT:RBTREE_RIGHT];
    }
    return NULL;
}

/* 分配一个红叶子节点，键值从 pair 拷进来；失败返回 NULL */
static rbtree_node_t *rbtree_new_node(rbtree_t *t,const void *pair){
    size_t payload=t->ksize+t->vsize;
    rbtree_node_t *node=malloc(sizeof(*node)+payload);
    if(node==NULL){
        rbtree_log_err("rbtree_new_node: malloc %zu bytes failed: %s\n",sizeof(*node)+payload,strerror(errno));
        return NULL;
    }
    node->parent=NULL;
    node->children[RBTREE_LEFT]=NULL;
    node->children[RBTREE_RIGHT]=NULL;
    node->size=1;
    node->color=RBTREE_RED;
    memcpy(node->key,pair,payload);
    return node;
}

/* 把 node 朝 dir 一侧压下去一层：它另一侧的孩子 child 顶上来接替它的位置，
   node 变成 child 的 dir 侧孩子。子树大小按新的位置重算 */
static void rbtree_rotate(rbtree_t *t,rbtree_node_t *node,int dir){
    int other=1-dir;
    rbtree_node_t *child=node->children[other];
    rbtree_node_t *parent=node->parent;

    node->children[other]=child->children[dir];
    if(node->children[other]!=NULL){
        node->children[other]->parent=node;
    }

    child->parent=parent;
    if(parent==NULL){
        t->root=child;
    }else{
        parent->children[parent->children[RBTREE_RIGHT]==node?RBTREE_RIGHT:RBTREE_LEFT]=child;
    }

    child->children[dir]=node;
    node->parent=child;

    /* 先算压在下面的 node，再算顶到上面的 child */
    rbtree_update_size(node);
    rbtree_update_size(child);
}

/* 新节点是红叶子，可能和红色的父亲连在一起：从它往上把连续的红色消掉 */
static void rbtree_insert_fixup(rbtree_t *t,rbtree_node_t *node){
    while(node!=t->root&&node->parent->color==RBTREE_RED){
        rbtree_node_t *parent=node->parent;
        rbtree_node_t *grand=parent->parent;   /* 父亲是红，所以祖父一定在，而且是黑 */
        int dir=(grand->children[RBTREE_RIGHT]==parent)?RBTREE_RIGHT:RBTREE_LEFT;
        rbtree_node_t *uncle=grand->children[1-dir];

        if(uncle!=NULL&&uncle->color==RBTREE_RED){
            /* 叔叔也是红：父亲和叔叔染黑、祖父染红，再从祖父往上查 */
            parent->color=RBTREE_BLACK;
            uncle->color=RBTREE_BLACK;
            grand->color=RBTREE_RED;
            node=grand;
            continue;
        }

        if(parent->children[1-dir]==node){
            /* node 在内侧：先把它转到外侧 */
            rbtree_rotate(t,parent,dir);
            node=parent;
            parent=node->parent;
        }
        /* 外侧：父亲染黑、祖父染红，再让祖父朝 node 原来那一侧压下去 */
        parent->color=RBTREE_BLACK;
        grand->color=RBTREE_RED;
        rbtree_rotate(t,grand,1-dir);
        break;
    }
    t->root->color=RBTREE_BLACK;
}

/* 摘掉一个黑节点之后修复。node 是它留下的位置（可能是 NULL），parent 是这个位置的父节点，
   side 是 node 在 parent 的哪一侧；node 这一侧比兄弟那一侧少了一层黑 */
static void rbtree_erase_fixup(rbtree_t *t,rbtree_node_t *parent,rbtree_node_t *node,int side){
    while(node!=t->root&&(node==NULL||node->color==RBTREE_BLACK)){
        rbtree_node_t *sibling=parent->children[1-side];
        if(sibling->color==RBTREE_RED){
            /* 兄弟是红：兄弟染黑、父亲染红并转一次，换成兄弟是黑的情形 */
            sibling->color=RBTREE_BLACK;
            parent->color=RBTREE_RED;
            rbtree_rotate(t,parent,side);
            sibling=parent->children[1-side];
        }

        int near_red=sibling->children[side]!=NULL&&sibling->children[side]->color==RBTREE_RED;
        int far_red=sibling->children[1-side]!=NULL&&sibling->children[1-side]->color==RBTREE_RED;
        if(!near_red&&!far_red){
            /* 兄弟的孩子都是黑：兄弟染红，把“少一层黑”往上推给父亲 */
            sibling->color=RBTREE_RED;
            node=parent;
            parent=node->parent;
            if(parent!=NULL){
                side=(parent->children[RBTREE_RIGHT]==node)?RBTREE_RIGHT:RBTREE_LEFT;
            }
            continue;
        }

        if(!far_red){
            /* 近侧孩子是红、远侧是黑：近侧孩子染黑、兄弟染红，把红孩子转到远侧 */
            sibling->children[side]->color=RBTREE_BLACK;
            sibling->color=RBTREE_RED;
            rbtree_rotate(t,sibling,1-side);
            sibling=parent->children[1-side];
        }
        /* 远侧孩子是红：兄弟接父亲的颜色，父亲和远侧孩子染黑，转一次就补齐了 */
        sibling->color=parent->color;
        parent->color=RBTREE_BLACK;
        sibling->children[1-side]->color=RBTREE_BLACK;
        rbtree_rotate(t,parent,side);
        node=t->root;
    }
    if(node!=NULL){
        node->color=RBTREE_BLACK;
    }
}

/* 后序释放：先放孩子再放自己 */
static void rbtree_free_subtree(rbtree_node_t *node){
    if(node==NULL){
        return;
    }
    rbtree_free_subtree(node->children[RBTREE_LEFT]);
    rbtree_free_subtree(node->children[RBTREE_RIGHT]);
    free(node);
}

int rbtree_init(rbtree_t *t,size_t ksize,size_t vsize,rbtree_cmp_func cmp){
    if(t==NULL){
        rbtree_log_err("rbtree_init: tree is NULL\n");
        return 1;
    }
    /* cmp 为 NULL 也先把字段写好：调用方不看返回值就接着 insert / erase / find 时，
       读到的也是一棵空树和 NULL 比较函数，而不是没初始化的栈内容 */
    t->root=NULL;
    t->ksize=ksize;
    t->vsize=vsize;
    t->cmp=cmp;
    if(cmp==NULL){
        rbtree_log_err("rbtree_init: cmp is NULL\n");
        return 1;
    }
    return 0;
}

int rbtree_insert(rbtree_t *t,void *key){
    if(t==NULL||key==NULL||t->cmp==NULL){
        rbtree_log_err("rbtree_insert: tree, key or cmp is NULL\n");
        return 127;
    }
    if(t->ksize>~(size_t)0-t->vsize||t->ksize+t->vsize>~(size_t)0-sizeof(rbtree_node_t)){
        rbtree_log_err("rbtree_insert: key/value size overflow\n");
        return 127;
    }

    rbtree_node_t *parent=NULL;
    rbtree_node_t *cur=t->root;
    int side=RBTREE_LEFT;
    while(cur!=NULL){
        int res=t->cmp(key,cur->key);
        if(res==0){
            /* 键已存在：只换 value */
            memcpy(cur->key+t->ksize,(char *)key+t->ksize,t->vsize);
            return 1;
        }
        parent=cur;
        side=(res<0)?RBTREE_LEFT:RBTREE_RIGHT;
        cur=cur->children[side];
    }

    rbtree_node_t *node=rbtree_new_node(t,key);
    if(node==NULL){
        return 127;
    }
    node->parent=parent;
    if(parent==NULL){
        t->root=node;
    }else{
        parent->children[side]=node;
        /* 新叶子是 1，祖先的子树各多一个节点 */
        for(rbtree_node_t *p=parent;p!=NULL;p=p->parent){
            p->size++;
        }
    }

    rbtree_insert_fixup(t,node);
    return 0;
}

int rbtree_erase(rbtree_t *t,void *key){
    if(t==NULL||key==NULL||t->cmp==NULL){
        return 1;
    }
    rbtree_node_t *node=rbtree_find_node(t,key);
    if(node==NULL){
        return 1;
    }

    /* 两个孩子都在时改摘后继：把后继的键值搬过来，再去摘后继（它最多只有一个孩子） */
    if(node->children[RBTREE_LEFT]!=NULL&&node->children[RBTREE_RIGHT]!=NULL){
        rbtree_node_t *succ=node->children[RBTREE_RIGHT];
        while(succ->children[RBTREE_LEFT]!=NULL){
            succ=succ->children[RBTREE_LEFT];
        }
        memcpy(node->key,succ->key,t->ksize+t->vsize);
        node=succ;
    }

    int only=(node->children[RBTREE_LEFT]!=NULL)?RBTREE_LEFT:RBTREE_RIGHT;
    rbtree_node_t *child=node->children[only];
    rbtree_node_t *parent=node->parent;
    int side=RBTREE_LEFT;
    if(parent==NULL){
        t->root=child;
    }else{
        side=(parent->children[RBTREE_RIGHT]==node)?RBTREE_RIGHT:RBTREE_LEFT;
        parent->children[side]=child;
    }
    if(child!=NULL){
        child->parent=parent;
    }

    int removed_black=(node->color==RBTREE_BLACK);
    free(node);

    /* 祖先的子树各少一个节点 */
    for(rbtree_node_t *p=parent;p!=NULL;p=p->parent){
        p->size--;
    }

    if(removed_black){
        rbtree_erase_fixup(t,parent,child,side);
    }
    return 0;
}

void *rbtree_find(rbtree_t *t,void *key){
    if(t==NULL||key==NULL||t->cmp==NULL){
        return NULL;
    }
    rbtree_node_t *node=rbtree_find_node(t,key);
    return node==NULL?NULL:node->key;
}

size_t rbtree_size(rbtree_t *t){
    return t==NULL?0:rbtree_child_size(t->root);
}

void *rbtree_at(rbtree_t *t,size_t index){
    if(t==NULL){
        return NULL;
    }
    rbtree_node_t *cur=t->root;
    while(cur!=NULL){
        size_t left=rbtree_child_size(cur->children[RBTREE_LEFT]);
        if(index<left){
            cur=cur->children[RBTREE_LEFT];
        }else if(index==left){
            return cur->key;
        }else{
            index-=left+1;
            cur=cur->children[RBTREE_RIGHT];
        }
    }
    return NULL;
}

int rbtree_clear(rbtree_t *t){
    if(t==NULL){
        rbtree_log_err("rbtree_clear: tree is NULL\n");
        return 1;
    }
    rbtree_free_subtree(t->root);
    t->root=NULL;
    return 0;
}

#undef rbtree_log_err
#undef RBTREE_LEFT
#undef RBTREE_RIGHT
#undef RBTREE_BLACK
#undef RBTREE_RED

#endif

#endif
