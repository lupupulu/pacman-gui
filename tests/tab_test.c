#undef NDEBUG
#include <assert.h>
#include "pacman.h"

static int opened,closed,draws,events;

static int description_event(void *p,layout_event_t ev,...){
    switch(ev){
    case LAYOUT_EV_UPDATE: layout_update(p);return 0;
    case LAYOUT_EV_CLEAR: closed++;return 0;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

static layout_t *description(package_t *pkg){
    assert(pkg->name);
    opened++;
    return layout_create(
        sizeof(layout_t),NULL,1,1,description_event,
        ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL
    );
}

static void click(float x,float y){
    sdlgui_set_mouse_pos(x,y);
    layout_root_update();
    sdlgui_set_mouse_button(1,0,0,0,0);
    layout_root_update();
    sdlgui_set_mouse_button(0,0,0,0,0);
    layout_root_update();
}

static void finish(widget_tab_t *tab){
    tab->l.l.animation_start=SDL_GetTicks()-tab->duration;
    layout_root_update();
}

static int child_event(void *p,layout_event_t ev,...){
    switch(ev){
    case LAYOUT_EV_DRAW: draws++;return 0;
    case LAYOUT_EV_UPDATE: layout_update(p);return 0;
    case LAYOUT_EV_MOUSE_UPDATE: events++;return 0;
    case LAYOUT_EV_PARENT_UPDATE: return 42;
    default: return LAYOUT_EVENT_UNHANDLED;
    }
}

int main(void){
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER,"dummy",SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER,"software",SDL_HINT_OVERRIDE);
    sdlgui_init("Tab test",640,480,NULL,NULL);
    layout_t *host=layout_create(
        sizeof(*host),layout_root_get_layout(),1,1,NULL,
        ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL
    );
    assert(host);
    layout_t *child=layout_create(
        sizeof(*child),host,1,1,child_event,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL
    );
    assert(child);
    assert(layout_dispatch(NULL,LAYOUT_EV_DRAW)==LAYOUT_EVENT_UNHANDLED);
    assert(layout_dispatch(host,LAYOUT_EV_DRAW)==LAYOUT_EVENT_UNHANDLED);
    assert(layout_dispatch(child,LAYOUT_EV_PARENT_UPDATE)==42);
    sdlgui_set_mouse_pos(20,20);
    layout_root_update();
    host->active=host->enable=0;
    events=0;
    layout_root_update();
    layout_root_draw();
    assert(!events&&!draws);
    host->children_when_disabled=1;
    layout_root_update();
    layout_root_draw();
    assert(!events&&draws==1);
    host->children_when_inactive=1;
    layout_root_update();
    assert(events==1);
    host->children_when_disabled=host->children_when_inactive=0;
    host->active=host->enable=1;

    widget_tab_t *tab=widget_tab_create(host);
    assert(tab&&!tab->l.l.enable);
    tab->duration=10000;
    widget_tab_enable(tab);
    assert(!host->active&&host->enable);
    tab->l.l.animation_start=SDL_GetTicks()-5000;
    layout_root_update();
    assert(tab->l.l.x>300&&tab->l.l.x<340&&events==1);
    widget_tab_disable(tab);
    finish(tab);
    assert(host->active&&host->enable&&!host->overlay&&!tab->l.l.enable);
    widget_tab_enable(tab);
    finish(tab);
    assert(!host->active&&!host->enable&&tab->l.l.active);
    assert(tab->l.l.width==host->width&&tab->l.l.height==host->height);
    layout_root_draw();
    assert(draws==1);
    tab->duration=0;
    widget_tab_disable(tab);
    assert(host->active&&host->enable&&!host->children_when_disabled&&!host->children_when_inactive);

    pacman_t backend={.create_description=description};
    package_t pkg={.name="pacman",.version="7",.from=&backend};
    layout_list_t *list=layout_list_create(host,1,1,ALIGN_POS_CENTER,ALIGN_SIZE_FILL,0,NULL);
    layout_rect_t *card=layout_package_create(&pkg);
    assert(list&&card&&layout_list_add(list,&card->l));
    layout_root_update();
    size_t count=host->son_size;
    click(100,40);
    assert(opened==1&&host->overlay&&!host->active);
    tab=(widget_tab_t *)host->overlay;
    finish(tab);
    layout_root_draw();
    click(100,40);
    assert(opened==1&&!closed);
    click(30,26);
    assert(host->enable&&!host->active);
    finish(tab);
    assert(host->active&&!host->overlay&&closed==1&&host->son_size==count);
    sdlgui_quit();
    return 0;
}
