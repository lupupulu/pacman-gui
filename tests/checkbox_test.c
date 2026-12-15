#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "sdlgui.h"
#include "init.h"
#include "pacman.h"

static int changes;

static void changed(int on,void *data){
    int *state=data;
    *state=on;
    changes++;
}

static void click(float x,float y){
    sdlgui_set_mouse_pos(x,y);
    layout_root_update();
    sdlgui_set_mouse_button(1,0,0,0,0);
    layout_root_update();
    sdlgui_set_mouse_button(0,0,0,0,0);
    layout_root_update();
}

static void check_pixels(widget_checkbox_t *cb){
    SDL_Renderer *renderer=sdlgui_get_renderer();
    SDL_SetRenderDrawColor(renderer,0,0,0,255);
    SDL_RenderClear(renderer);
    layout_root_draw();
    int side=(int)cb->size;
    SDL_Rect rect={.x=0,.y=0,.w=side,.h=side};
    SDL_Surface *s=SDL_RenderReadPixels(renderer,&rect);
    assert(s!=NULL);
    int border=0,fill=0,check=0;
    for(int y=0;y<side;y++){
        for(int x=0;x<side;x++){
            Uint8 r,g,b,a;
            assert(SDL_ReadSurfacePixel(s,x,y,&r,&g,&b,&a));
            unsigned rgb=(unsigned)r<<16|(unsigned)g<<8|b;
            if(x<2||y<2||x>=side-2||y>=side-2){
                border+=rgb!=0;
            }else if(cb->on){
                fill+=rgb==(cb->on_color>>8);
                check+=rgb==(cb->check_color>>8);
            }else{
                assert(rgb==0);
            }
        }
    }
    assert(border>0);
    if(cb->on){
        assert(fill>0&&check>0);
    }
    SDL_DestroySurface(s);
}

static void check_filter_group(layout_t **rows){
    widget_checkbox_t *all=(widget_checkbox_t *)rows[0];
    widget_checkbox_t *first=(widget_checkbox_t *)rows[1];
    widget_checkbox_t *second=(widget_checkbox_t *)rows[2];
    assert(all->on&&first->on&&second->on);
    click(all->l.x+8,all->l.y+8);
    assert(!all->on&&!first->on&&!second->on);
    click(first->l.x+8,first->l.y+8);
    assert(!all->on&&first->on&&!second->on);
    click(second->l.x+8,second->l.y+8);
    assert(all->on&&first->on&&second->on);
    click(first->l.x+8,first->l.y+8);
    assert(!all->on&&!first->on&&second->on);
    click(all->l.x+8,all->l.y+8);
    assert(all->on&&first->on&&second->on);
    click(all->l.x+8,all->l.y+8);
    assert(!all->on&&!first->on&&!second->on);
}

static void check_filters(void){
    static pacman_t backend={.name="alpm"};
    pacman_register(&backend);
    assert(pacman_init_all()==1);
    assert(SDL_SetWindowSize(sdlgui_get_window(),800,540));
    assert(init_ui());
    layout_root_update();
    widget_sidebar_t *sidebar=(widget_sidebar_t *)layout_root_get()->sons[0];
    layout_t *panel=sidebar->controls;
    /* 模拟 alpm 提供 pacman 和 aur。两组均为标题、全部、两个子项。 */
    assert(panel->son_size==9);
    check_filter_group(&panel->sons[1]);
    check_filter_group(&panel->sons[5]);
    assert(!((widget_checkbox_t *)panel->sons[1])->on);
    init_ui_stop_threads();
}

/* 直接给界面层发送鼠标事件，用于验证窄窗口下的侧栏抽屉行为。 */
static int send_click(float x,float y){
    SDL_Event ev={0};
    ev.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    ev.button.button=SDL_BUTTON_LEFT;
    ev.button.down=true;
    ev.button.x=x;
    ev.button.y=y;
    ev.button.windowID=SDL_GetWindowID(sdlgui_get_window());
    int handled=init_ui_handle_event(&ev);
    ev.type=SDL_EVENT_MOUSE_BUTTON_UP;
    ev.button.down=false;
    handled|=init_ui_handle_event(&ev);
    layout_root_update();
    return handled;
}

static void check_narrow_drawer(void){
    assert(SDL_SetWindowSize(sdlgui_get_window(),360,640));
    layout_root_update();
    widget_sidebar_t *sidebar=(widget_sidebar_t *)layout_root_get()->sons[0];
    sidebar->animation_time=0;
    layout_t *pane=&sidebar->tabs->l;
    layout_t *panel=sidebar->controls;
    assert(sidebar->compact&&pane->enable);
    float width=layout_root_width();

    /* 紧凑栏里的展开按钮在可用宽度不足时无法被侧栏自己命中。 */
    assert(send_click(sidebar->l.x+20.0f,sidebar->l.y+28.0f));
    layout_root_update();
    assert(layout_root_width()==width*2.0f);
    assert(sidebar->sidebar_width>52.0f);
    assert(!pane->enable&&!pane->active);

    /* 页面禁用后筛选控件仍可点击。 */
    widget_checkbox_t *row=(widget_checkbox_t *)panel->sons[1];
    int before=row->on;
    click(row->l.x+8.0f,row->l.y+8.0f);
    assert(row->on!=before);

    /* 点击展开后的切换按钮收回侧栏，根布局和页面恢复正常。 */
    float toggle_x=sidebar->l.x+sidebar->sidebar_width-44.0f+16.0f;
    float toggle_y=sidebar->l.y+12.0f+16.0f;
    assert(send_click(toggle_x,toggle_y));
    assert(layout_root_width()==width);
    assert(sidebar->compact&&pane->enable&&pane->active);
}

int main(void){
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER,"dummy",SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER,"software",SDL_HINT_OVERRIDE);
    sdlgui_init("Checkbox test",240,120,NULL,NULL);
    int state=0;
    widget_checkbox_t *cb=widget_checkbox_create(
        layout_root_get_layout(),ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL_WIDTH,changed,&state
    );
    assert(cb);
    char text[]="Example";
    assert(widget_checkbox_set_text(cb,text));
    text[0]='X';
    assert(strcmp(cb->text->context,"Example")==0);
    layout_root_update();
    check_pixels(cb);

    cb->animation_time=1000;
    click(40,8);
    assert(state&&changes==1&&cb->on);
    cb->l.animation_start=SDL_GetTicks()-500;
    layout_root_update();
    assert(cb->progress>0&&cb->progress<1);
    float progress=cb->progress;
    widget_checkbox_set(cb,0);
    assert(cb->start_progress==progress&&!cb->on&&changes==1);
    cb->l.animation_start=SDL_GetTicks()-1000;
    layout_root_update();
    assert(cb->progress==0&&!cb->l.animating);

    cb->animation_time=0;
    click(8,8);
    assert(cb->on&&changes==2&&cb->progress==1);
    check_pixels(cb);
    if(theme_select_slice("dark")){
        check_pixels(cb);
    }
    cb->controllable=0;
    click(8,8);
    assert(cb->on&&changes==2);
    widget_checkbox_set(cb,0);
    assert(!cb->on&&cb->progress==0);
    layout_detach(&cb->l);
    layout_delete(&cb->l);
    check_filters();
    check_narrow_drawer();
    sdlgui_quit();
    init_ui_quit();
    return 0;
}
