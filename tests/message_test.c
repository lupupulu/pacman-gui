#undef NDEBUG
#include <assert.h>
#include <locale.h>
#include <string.h>
#include "pacman.h"
#include "sdlgui_i18n.h"

static int mock_install(package_t *pkg){
    return strcmp(pkg->name,"demo-ok")==0;
}

static void check_install(char *name,const char *expected){
    pacman_t backend={.official=1,.install_package=mock_install};
    package_t pkg={.from=&backend,.name=name};
    layout_t *root=layout_root_get_layout();
    size_t before=root->son_size;
    assert(pacman_action_start(&pkg,PACMAN_ACTION_INSTALL));
    Uint64 start=SDL_GetTicks();
    while(!pacman_action_poll()){
        assert(SDL_GetTicks()-start<5000);
        SDL_Delay(1);
    }
    assert(!pacman_action_poll());
    assert(root->son_size==before+1);
    widget_message_t *view=(widget_message_t *)root->sons[before];
    assert(strcmp(view->message->context,expected)==0);
}

/* 只检查圆角以内的区域，避免把背景边缘当成文字。 */
static void check_message_pixels(widget_message_t *view){
    layout_root_draw();
    float scale=sdlgui_get_scale();
    SDL_Rect box={
        .x=(int)((view->l.x+10)*scale),
        .y=(int)((view->l.y+6)*scale),
        .w=(int)((view->l.width-20)*scale),
        .h=(int)((view->l.height-12)*scale)
    };
    SDL_Surface *surface=SDL_RenderReadPixels(sdlgui_get_renderer(),&box);
    assert(surface!=NULL);
    Uint8 r,g,b,a;
    assert(SDL_ReadSurfacePixel(surface,0,0,&r,&g,&b,&a));
    int background=r+g+b;
    int visible=0;
    for(int y=0;y<surface->h&&!visible;y++){
        for(int x=0;x<surface->w;x++){
            assert(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
            if(SDL_abs(r+g+b-background)>120){
                visible=1;
                break;
            }
        }
    }
    SDL_DestroySurface(surface);
    assert(visible);
}

int main(void){
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER,"dummy",SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER,"software",SDL_HINT_OVERRIDE);
    sdlgui_init("SDLGUI message test",480,320,NULL,NULL);
    setlocale(LC_NUMERIC,"C");
    layout_t *root=layout_root_get_layout();
    char text[]="100% ready";
    sdlgui_message(text);
    text[0]='X';
    sdlgui_message_fmt("%s %04d %.1f%%","Progress",7,2.0);
    assert(root->son_size==2);
    widget_message_t *first=(widget_message_t *)root->sons[0];
    widget_message_t *second=(widget_message_t *)root->sons[1];
    assert(strcmp(first->message->context,"100% ready")==0);
    assert(strcmp(second->message->context,"Progress 0007 2.0%")==0);

    /* 直接推进消息自身的时钟，避免测试需要等待整个动画周期。 */
    first->fade_time=1000;
    first->last_time=1000;
    second->fade_time=0;
    second->last_time=10000;
    layout_root_update();
    assert(first->alpha==0&&second->alpha==255);
    assert(first->message->cache!=NULL&&second->message->cache!=NULL);
    assert(first->l.y+first->l.height<second->l.y);
    first->l.animation_start=SDL_GetTicks()-1500;
    sdlgui_render_frame();
    assert(first->alpha==255);
    unsigned background=theme_get_color("message.background");
    assert(first->background->color==background);
    assert(first->message->color==theme_get_color("message.text"));
    float radius=theme_get_size("message.rrect");
    assert(radius<0.0f?first->background->auto_radius:first->background->r==radius);
    check_message_pixels(first);
    first->l.animation_start=SDL_GetTicks()-2500;
    sdlgui_render_frame();
    assert(first->alpha>0&&first->alpha<255);
    assert((first->background->color&0xFFu)==((background&0xFFu)*first->alpha+127u)/255u);
    first->l.animation_start=SDL_GetTicks()-3000;
    layout_root_update();
    assert(root->son_size==1&&root->sons[0]==&second->l);
    second->last_time=0;
    layout_root_update();
    assert(root->son_size==0);

    sdlgui_message_fmt("%s\n%s","First line","Second line");
    layout_root_update();
    widget_message_t *multi=(widget_message_t *)root->sons[0];
    assert(multi->message->height>theme_get_text_size(TEXT_CONTEXT));
    assert(multi->l.width<=layout_root_width());
    multi->fade_time=0;
    multi->last_time=0;
    layout_root_update();
    assert(root->son_size==0);

    pacman_list_installed_all();
    char expected[256];
    SDL_snprintf(expected,sizeof(expected),_("Installed %s successfully"),"demo-ok");
    check_install("demo-ok",expected);
    SDL_snprintf(expected,sizeof(expected),_("Failed to install %s"),"demo-fail");
    check_install("demo-fail",expected);
    for(size_t i=0;i<root->son_size;i++){
        ((widget_message_t *)root->sons[i])->fade_time=0;
    }
    layout_root_update();
    check_message_pixels((widget_message_t *)root->sons[0]);
    check_message_pixels((widget_message_t *)root->sons[1]);
    pacman_quit_all();
    sdlgui_quit();
    return 0;
}
