#undef NDEBUG
#include <assert.h>
#include "pacman.h"

static int opened,closed,draws,events;
static layout_label_t *website;
static int launches;

/* 测试时拦截浏览器调用，核对真正交给 SDL 的地址。 */
bool SDLCALL SDL_OpenURL(const char *url){
    assert(SDL_strcmp(url,"https://example.org/demo")==0);
    launches++;
    return true;
}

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
    layout_t *body=layout_create(
        sizeof(layout_t),NULL,1,1,description_event,
        ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FILL
    );
    TTF_Font *font=theme_obtain_font(theme_get_font(TEXT_CONTEXT),theme_get_text_size(TEXT_CONTEXT));
    website=layout_label_create(body,360,30,ALIGN_POS_TOP_LEFT,ALIGN_SIZE_FIXED,ALIGN_POS_LEFT,
        font,"https://example.org/demo",theme_get_text_color(TEXT_CONTEXT));
    assert(website);
    package_detail_text(website);
    return body;
}

static void check_link(SDL_Keymod mod,int drag){
    draft_text_t *text=&website->text;
    float x=text->x+2,y=text->y+text->height/2;
    SDL_SetModState(mod);
    sdlgui_set_mouse_pos(x,y);
    sdlgui_set_mouse_button(1,0,0,0,0);
    sdlgui_render_frame();
    if(drag){
        sdlgui_set_mouse_pos(x+60,y);
        sdlgui_render_frame();
    }
    sdlgui_set_mouse_button(0,0,0,0,0);
    sdlgui_render_frame();
    SDL_SetModState(0);
    if(drag){
        assert(draft_text_selection_range(text,NULL,NULL));
    }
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
    layout_t *page=&tab->l.l;
    layout_label_t *title=(layout_label_t *)page->sons[page->son_size-1];
    assert(title->text.selectable&&SDL_strcmp(title->text.context,pkg.name)==0);
    assert(website->text.url_highlight);
    check_link(0,0);
    check_link(SDL_KMOD_CTRL,1);
    assert(launches==0);
    check_link(SDL_KMOD_CTRL,0);
    check_link(SDL_KMOD_GUI,0);
    assert(launches==2);
    click(100,40);
    assert(opened==1&&!closed);
    click(30,26);
    assert(host->enable&&!host->active);
    finish(tab);
    assert(host->active&&!host->overlay&&closed==1&&host->son_size==count);
    sdlgui_quit();
    return 0;
}
