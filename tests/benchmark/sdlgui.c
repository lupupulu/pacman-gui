#define _POSIX_C_SOURCE 200809L
#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
#include "sdlgui.h"
#include "common.h"

static int render_frame(void *scene,int offset){
    layout_list_t *list=scene;
    SDL_Renderer *renderer=sdlgui_get_renderer();
    layout_list_set_slide(list,(float)offset);
    if(!SDL_SetRenderDrawColor(renderer,255,255,255,255)||!SDL_RenderClear(renderer)){
        return 0;
    }
    layout_root_update();
    layout_root_draw();
    return SDL_FlushRenderer(renderer);
}

static unsigned frame_pixel(void *scene,int y){
    (void)scene;
    SDL_Rect point={.x=BENCH_WIDTH/2,.y=y,.w=1,.h=1};
    SDL_Surface *surface=SDL_RenderReadPixels(sdlgui_get_renderer(),&point);
    if(surface==NULL){
        return 0;
    }
    Uint8 r=0,g=0,b=0;
    SDL_ReadSurfacePixel(surface,0,0,&r,&g,&b,NULL);
    SDL_DestroySurface(surface);
    return ((unsigned)r<<16)|((unsigned)g<<8)|b;
}

static void clear_rows(void *scene){
    layout_list_clear(scene);
}

static int row_event(void *p,layout_event_t ev,...){
    switch(ev){
    case LAYOUT_EV_DRAW: layout_rect_draw(p);return 0;
    case LAYOUT_EV_UPDATE: layout_update(p);return 0;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

static int add_row(layout_list_t *list,TTF_Font *font,int index){
    layout_rect_t *row=layout_create(sizeof(*row),NULL,BENCH_WIDTH,BENCH_ROW_HEIGHT,
        row_event,ALIGN_POS_FREE,ALIGN_SIZE_FIXED);
    if(row==NULL){
        return 0;
    }

    row->color=(bench_row_rgb(index)<<8)|0xFFu;
    char title[32];
    bench_row_title(title,sizeof(title),index);
    float label_width=BENCH_WIDTH-BENCH_BUTTON_WIDTH-3*BENCH_INSET;
    layout_label_t *label=layout_label_create(
        row,
        label_width,
        BENCH_ROW_HEIGHT,
        ALIGN_POS(ALIGN_START,ALIGN_CENTER,BENCH_INSET,0),ALIGN_SIZE_FIXED,
        ALIGN_POS_LEFT,
        font,
        title,
        0x232629FF
    );
    widget_button_t *button=widget_button_create_raw(
        row,
        BENCH_BUTTON_WIDTH,
        BENCH_BUTTON_HEIGHT,
        3.0f,
        ALIGN_POS(ALIGN_END,ALIGN_CENTER,-BENCH_INSET,0),ALIGN_SIZE_FIXED,
        font,
        "Details",
        0xDEE3E8FF,
        0xDEE3E8FF,
        0xDEE3E8FF,
        0x232629FF,
        0,
        NULL,
        NULL
    );
    if(label==NULL||button==NULL||!layout_list_add(list,&row->l)){
        layout_delete(&row->l);
        return 0;
    }
    return 1;
}

int main(int argc,char **argv){
    bench_options_t options;
    if(!bench_options(argc,argv,&options)){
        return EXIT_FAILURE;
    }

    double start=bench_now_ms();
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER,"dummy",SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER,"software",SDL_HINT_OVERRIDE);
    sdlgui_init("SDLGUI benchmark",BENCH_WIDTH,BENCH_HEIGHT,NULL,NULL);
    sdlgui_set_mouse_pos(-1.0f,-1.0f);
    SDL_Renderer *renderer=sdlgui_get_renderer();
    SDL_Texture *canvas=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,
        SDL_TEXTUREACCESS_TARGET,BENCH_WIDTH,BENCH_HEIGHT);
    if(canvas==NULL||!SDL_SetRenderTarget(renderer,canvas)){
        fprintf(stderr,"SDLGUI: cannot create offscreen target: %s\n",SDL_GetError());
        SDL_DestroyTexture(canvas);
        sdlgui_quit();
        return EXIT_FAILURE;
    }
    TTF_Font *font=theme_obtain_font("sans-serif",14.0f);
    layout_list_t *list=layout_list_create(
        layout_root_get_layout(),BENCH_WIDTH,BENCH_HEIGHT,ALIGN_POS_FREE,ALIGN_SIZE_FIXED,0,NULL
    );
    int ready=font!=NULL&&list!=NULL&&render_frame(list,0);
    bench_result_t result={0};
    result.init_ms=bench_now_ms()-start;
    result.memory[BENCH_EMPTY]=bench_memory();

    start=bench_now_ms();
    for(int i=0;ready&&i<options.rows;i++){
        ready=add_row(list,font,i);
    }
    if(ready){
        layout_root_update();
    }
    result.build_ms=bench_now_ms()-start;
    result.memory[BENCH_BUILT]=bench_memory();

    int version=SDL_GetVersion();
    char version_text[32];
    snprintf(version_text,sizeof(version_text),"SDL %d.%d.%d",
        SDL_VERSIONNUM_MAJOR(version),SDL_VERSIONNUM_MINOR(version),SDL_VERSIONNUM_MICRO(version));
    result.toolkit="SDLGUI";
    result.version=version_text;
    result.backend=SDL_GetRendererName(renderer);
    int ok=ready&&bench_run(&options,&result,list,render_frame,frame_pixel,clear_rows);
    if(!ok){
        fprintf(stderr,"SDLGUI benchmark failed: %s\n",SDL_GetError());
    }
    SDL_SetRenderTarget(renderer,NULL);
    SDL_DestroyTexture(canvas);
    sdlgui_quit();
    return ok?EXIT_SUCCESS:EXIT_FAILURE;
}
