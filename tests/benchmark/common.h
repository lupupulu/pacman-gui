#ifndef SDLGUI_BENCHMARK_COMMON_H
#define SDLGUI_BENCHMARK_COMMON_H

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

#ifdef __APPLE__
#include <mach/mach.h>
#endif

enum {
    BENCH_WIDTH=800,
    BENCH_HEIGHT=480,
    BENCH_ROW_HEIGHT=40,
    BENCH_BUTTON_WIDTH=96,
    BENCH_BUTTON_HEIGHT=28,
    BENCH_INSET=12,
    BENCH_WARMUP=24,
    BENCH_SWEEP=48
};

typedef struct {
    int rows;
    int frames;
}bench_options_t;

typedef int (*bench_render_fn)(void *scene,int offset);
typedef unsigned (*bench_pixel_fn)(void *scene,int y);
typedef void (*bench_clear_fn)(void *scene);

typedef struct {
    long rss;
    long pss;
    long uss;
    long pss_anon;
}bench_memory_t;

enum {
    BENCH_EMPTY,
    BENCH_BUILT,
    BENCH_FIRST,
    BENCH_SCROLLED,
    BENCH_CLEARED,
    BENCH_STAGE_COUNT
};

typedef struct {
    const char *toolkit;
    const char *version;
    const char *backend;
    double init_ms;
    double build_ms;
    bench_memory_t memory[BENCH_STAGE_COUNT];
}bench_result_t;

/* 缺少系统指标时写成 null，避免将未知值当作零。 */
static bench_memory_t bench_memory(void){
    bench_memory_t memory={-1,-1,-1,-1};
#if defined(__linux__)
    FILE *file=fopen("/proc/self/smaps_rollup","r");
    if(file!=NULL){
        char line[192],key[32];
        long private_clean=-1,private_dirty=-1;
        while(fgets(line,sizeof(line),file)!=NULL){
            long value;
            if(sscanf(line,"%31[^:]: %ld kB",key,&value)!=2){
                continue;
            }
            if(strcmp(key,"Rss")==0){
                memory.rss=value;
            }else if(strcmp(key,"Pss")==0){
                memory.pss=value;
            }else if(strcmp(key,"Pss_Anon")==0){
                memory.pss_anon=value;
            }else if(strcmp(key,"Private_Clean")==0){
                private_clean=value;
            }else if(strcmp(key,"Private_Dirty")==0){
                private_dirty=value;
            }
        }
        fclose(file);
        if(private_clean>=0&&private_dirty>=0){
            memory.uss=private_clean+private_dirty;
        }
    }
    if(memory.rss<0){
        file=fopen("/proc/self/status","r");
        if(file!=NULL){
            char line[192];
            while(fgets(line,sizeof(line),file)!=NULL){
                if(sscanf(line,"VmRSS: %ld kB",&memory.rss)==1){
                    break;
                }
            }
            fclose(file);
        }
    }
#elif defined(__APPLE__)
    mach_task_basic_info_data_t info;
    mach_msg_type_number_t count=MACH_TASK_BASIC_INFO_COUNT;
    if(task_info(mach_task_self(),MACH_TASK_BASIC_INFO,(task_info_t)&info,&count)==KERN_SUCCESS){
        memory.rss=(long)(info.resident_size/1024);
    }
#endif
    return memory;
}

static void bench_print_kib(const char *key,long value){
    printf("\"%s\":",key);
    if(value<0){
        fputs("null",stdout);
    }else{
        printf("%ld",value);
    }
}

static double bench_now_ms(void){
    struct timespec now;
    if(clock_gettime(CLOCK_MONOTONIC,&now)!=0){
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (double)now.tv_sec*1000.0+(double)now.tv_nsec/1000000.0;
}

static int bench_parse_int(const char *text,long min,long max,int *out){
    char *end;
    errno=0;
    long value=strtol(text,&end,10);
    if(errno!=0||end==text||*end!='\0'||value<min||value>max){
        return 0;
    }
    *out=(int)value;
    return 1;
}

static int bench_options(int argc,char **argv,bench_options_t *options){
    options->rows=1000;
    options->frames=180;
    if(argc==1){
        return 1;
    }
    if(argc==3&&bench_parse_int(argv[1],16,20000,&options->rows)&&
        bench_parse_int(argv[2],10,10000,&options->frames)){
        return 1;
    }
    fprintf(stderr,"Usage: %s [rows:16..20000 frames:10..10000]\n",argv[0]);
    return 0;
}

/* 交替背景用于校验视口实际绘制了相应位置的行。 */
static unsigned bench_row_rgb(int index){
    return index%2?0xF1F3F5u:0xFFFFFFu;
}

static void bench_row_title(char *buffer,size_t size,int index){
    snprintf(buffer,size,"Package %05d",index);
}

/* 从列表中段开始，以 17 px 步进，在两端折返。 */
static int bench_offset(int frame,int max_offset){
    int position=(max_offset/2+frame*17)%(max_offset*2);
    return position<=max_offset?position:max_offset*2-position;
}

static int bench_compare(const void *a,const void *b){
    double left=*(const double *)a;
    double right=*(const double *)b;
    return (left>right)-(left<right);
}

static int bench_run(const bench_options_t *options,bench_result_t *result,void *scene,
    bench_render_fn render,bench_pixel_fn pixel,bench_clear_fn clear){
    double start=bench_now_ms();
    if(!render(scene,0)){
        return 0;
    }
    double first_ms=bench_now_ms()-start;
    result->memory[BENCH_FIRST]=bench_memory();

    /* 读回发生在计时之外，验证滚动前后均有实际变化。 */
    if(pixel(scene,BENCH_ROW_HEIGHT/2)!=bench_row_rgb(0)||!render(scene,BENCH_ROW_HEIGHT)||
        pixel(scene,BENCH_ROW_HEIGHT/2)!=bench_row_rgb(1)){
        fprintf(stderr,"%s: rendered pixels do not match the expected scroll position\n",result->toolkit);
        return 0;
    }

    int max_offset=options->rows*BENCH_ROW_HEIGHT-BENCH_HEIGHT;
    for(int i=0;i<BENCH_WARMUP;i++){
        if(!render(scene,bench_offset(i,max_offset))){
            return 0;
        }
    }

    double *samples=(double *)malloc((size_t)options->frames*sizeof(*samples));
    if(samples==NULL){
        perror("malloc");
        return 0;
    }
    for(int i=0;i<options->frames;i++){
        start=bench_now_ms();
        if(!render(scene,bench_offset(i+BENCH_WARMUP,max_offset))){
            free(samples);
            return 0;
        }
        samples[i]=bench_now_ms()-start;
    }
    qsort(samples,(size_t)options->frames,sizeof(*samples),bench_compare);
    double p50=(samples[(options->frames-1)/2]+samples[options->frames/2])*0.5;
    double p95=samples[(options->frames*95+99)/100-1];
    free(samples);

    /* 在计时之外访问整段列表，捕捉不同区域首次绘制产生的缓存。 */
    for(int i=0;i<BENCH_SWEEP;i++){
        if(!render(scene,i*max_offset/(BENCH_SWEEP-1))){
            return 0;
        }
    }
    result->memory[BENCH_SCROLLED]=bench_memory();

    clear(scene);
    if(!render(scene,0)||pixel(scene,BENCH_ROW_HEIGHT*3/2)!=0xFFFFFFu){
        fprintf(stderr,"%s: unable to render the cleared viewport\n",result->toolkit);
        return 0;
    }
    result->memory[BENCH_CLEARED]=bench_memory();

    struct rusage usage;
    long peak_rss=-1;
    if(getrusage(RUSAGE_SELF,&usage)==0){
        peak_rss=usage.ru_maxrss;
#ifdef __APPLE__
        peak_rss/=1024;
#endif
    }
    /* smaps 的阶段实测值可能高于系统记录的 RSS 高水位。 */
    for(int i=0;i<BENCH_STAGE_COUNT;i++){
        if(result->memory[i].rss>peak_rss){
            peak_rss=result->memory[i].rss;
        }
    }

    printf("{\"toolkit\":\"%s\",\"version\":\"%s\",\"backend\":\"%s\","
        "\"rows\":%d,\"frames\":%d,\"init_ms\":%.6f,\"build_ms\":%.6f,\"first_ms\":%.6f,"
        "\"p50_ms\":%.6f,\"p95_ms\":%.6f,",
        result->toolkit,result->version,result->backend,options->rows,options->frames,
        result->init_ms,result->build_ms,first_ms,p50,p95);
    bench_print_kib("peak_rss_kib",peak_rss);
    fputs(",\"memory\":{",stdout);
    static const char *stages[]={"empty","built","first","scrolled","cleared"};
    for(int i=0;i<BENCH_STAGE_COUNT;i++){
        const bench_memory_t *memory=&result->memory[i];
        printf("%s\"%s\":{",i>0?",":"",stages[i]);
        bench_print_kib("rss_kib",memory->rss);
        putchar(',');
        bench_print_kib("pss_kib",memory->pss);
        putchar(',');
        bench_print_kib("uss_kib",memory->uss);
        putchar(',');
        bench_print_kib("pss_anon_kib",memory->pss_anon);
        putchar('}');
    }
    puts("}}");
    return 1;
}

#endif
