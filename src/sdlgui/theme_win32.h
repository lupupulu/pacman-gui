/* Windows 10 不支持 DWM 自定义标题色。保留系统的窗口样式、拖动和
 * 缩放行为，标题栏按钮的绘制和命中测试共用同一套窗口坐标。 */
#include <commctrl.h>

static COLORREF frame_background;
static COLORREF frame_foreground;
static int frame_hover;
static int frame_pressed;
static const int frame_hits[]={HTCLOSE,HTMAXBUTTON,HTMINBUTTON};

typedef struct {
    RECT outer;
    RECT client;
    RECT buttons[3];
    UINT dpi;
}theme_frame_t;

static void theme_frame_layout(HWND hwnd,theme_frame_t *frame){
    RECT *outer=&frame->outer;
    RECT *client=&frame->client;
    GetWindowRect(hwnd,outer);
    GetClientRect(hwnd,client);
    POINT origin={0};
    ClientToScreen(hwnd,&origin);
    OffsetRect(client,origin.x-outer->left,origin.y-outer->top);
    OffsetRect(outer,-outer->left,-outer->top);

    frame->dpi=GetDpiForWindow(hwnd);
    int width=MulDiv(46,frame->dpi,96);
    int right=IsZoomed(hwnd)?client->right:outer->right-1;
    int top=IsZoomed(hwnd)?client->left:1;
    for(int i=0;i<3;i++){
        frame->buttons[i]=(RECT){right-width,top,right,client->top};
        right-=width;
    }
}

static int theme_frame_hit(HWND hwnd,POINT screen){
    theme_frame_t frame;
    theme_frame_layout(hwnd,&frame);
    ScreenToClient(hwnd,&screen);
    screen.x+=frame.client.left;
    screen.y+=frame.client.top;
    for(int i=0;i<3;i++){
        if(PtInRect(&frame.buttons[i],screen)){
            return frame_hits[i];
        }
    }
    return 0;
}

static void theme_frame_button(HDC dc,const RECT *rect,int hit,int zoomed){
    COLORREF bg=frame_background;
    COLORREF fg=frame_foreground;
    if(frame_hover==hit&&(frame_pressed==0||frame_pressed==hit)){
        if(hit==HTCLOSE){
            bg=frame_pressed?RGB(241,112,122):RGB(232,17,35);
            fg=RGB(255,255,255);
        }else{
            int delta=(frame_pressed?48:24)*(fg==0?-1:1);
            bg=RGB(SDL_clamp(GetRValue(bg)+delta,0,255),
                SDL_clamp(GetGValue(bg)+delta,0,255),SDL_clamp(GetBValue(bg)+delta,0,255));
        }
        SetDCBrushColor(dc,bg);
        FillRect(dc,rect,(HBRUSH)GetStockObject(DC_BRUSH));
    }
    /* 系统标题按钮字形分别为关闭、还原、最大化和最小化。 */
    wchar_t glyph=hit==HTCLOSE?0xE8BB:hit==HTMINBUTTON?0xE921:zoomed?0xE923:0xE922;
    RECT box=*rect;
    SetTextColor(dc,fg);
    DrawTextW(dc,&glyph,1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
}

static void theme_paint_frame(HWND hwnd){
    theme_frame_t frame;
    theme_frame_layout(hwnd,&frame);
    RECT client=frame.client;
    HDC dc=GetWindowDC(hwnd);
    if(dc==NULL){
        return;
    }
    ExcludeClipRect(dc,client.left,client.top,client.right,client.bottom);
    SetDCBrushColor(dc,frame_background);
    FillRect(dc,&frame.outer,(HBRUSH)GetStockObject(DC_BRUSH));
    SetBkMode(dc,TRANSPARENT);

    UINT dpi=frame.dpi;
    HFONT symbols=CreateFontW(-MulDiv(10,dpi,96),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,
        0,0,ANTIALIASED_QUALITY,0,L"Segoe MDL2 Assets");
    HGDIOBJ old=SelectObject(dc,symbols);
    for(int i=0;i<3;i++){
        theme_frame_button(dc,&frame.buttons[i],frame_hits[i],IsZoomed(hwnd));
    }
    SelectObject(dc,old);
    DeleteObject(symbols);

    int top=frame.buttons[0].top;
    int size=GetSystemMetricsForDpi(SM_CXSMICON,dpi);
    int left=client.left+MulDiv(2,dpi,96);
    HICON icon=(HICON)SendMessageW(hwnd,WM_GETICON,ICON_SMALL,0);
    if(icon!=NULL){
        DrawIconEx(dc,left,(top+client.top-size)/2,icon,size,size,0,NULL,DI_NORMAL);
        left+=size+MulDiv(4,dpi,96);
    }

    NONCLIENTMETRICSW metrics={.cbSize=sizeof(metrics)};
    HFONT font=NULL;
    if(SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS,sizeof(metrics),&metrics,0,dpi)){
        metrics.lfCaptionFont.lfQuality=CLEARTYPE_QUALITY;
        font=CreateFontIndirectW(&metrics.lfCaptionFont);
    }
    if(font==NULL){
        font=CreateFontW(-MulDiv(12,dpi,96),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,
            0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    }
    wchar_t title[256];
    GetWindowTextW(hwnd,title,256);
    RECT caption={left,top,frame.buttons[2].left,client.top};
    old=SelectObject(dc,font);
    SetTextColor(dc,frame_foreground);
    DrawTextW(dc,title,-1,&caption,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(dc,old);
    DeleteObject(font);
    ReleaseDC(hwnd,dc);
}

static LRESULT CALLBACK theme_frame_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,
    UINT_PTR id,DWORD_PTR data){
    (void)data;
    if(msg==WM_NCDESTROY){
        frame_pressed=frame_hover=0;
        RemoveWindowSubclass(hwnd,theme_frame_proc,id);
    }
    if((GetWindowLongW(hwnd,GWL_STYLE)&WS_CAPTION)!=WS_CAPTION||IsIconic(hwnd)){
        return DefSubclassProc(hwnd,msg,wp,lp);
    }
    if(msg==WM_NCHITTEST){
        POINT point={(short)LOWORD(lp),(short)HIWORD(lp)};
        int hit=theme_frame_hit(hwnd,point);
        if(hit!=0){
            return hit;
        }
        LRESULT native=DefSubclassProc(hwnd,msg,wp,lp);
        return native==HTMINBUTTON||native==HTMAXBUTTON||native==HTCLOSE?HTCAPTION:native;
    }
    if(msg==WM_NCLBUTTONDOWN||msg==WM_NCLBUTTONDBLCLK){
        if(wp==HTMINBUTTON||wp==HTMAXBUTTON||wp==HTCLOSE){
            frame_pressed=frame_hover=(int)wp;
            SetCapture(hwnd);
            theme_paint_frame(hwnd);
            return 0;
        }
    }
    /* 捕获期间收到的是客户区鼠标消息。拖出按钮后松开应取消操作。 */
    if(frame_pressed&&(msg==WM_MOUSEMOVE||msg==WM_LBUTTONUP)){
        POINT point;
        GetCursorPos(&point);
        int hit=theme_frame_hit(hwnd,point);
        if(msg==WM_LBUTTONUP){
            int pressed=frame_pressed;
            frame_pressed=frame_hover=0;
            ReleaseCapture();
            if(hit==pressed){
                int command=hit==HTCLOSE?SC_CLOSE:hit==HTMINBUTTON?SC_MINIMIZE:
                    IsZoomed(hwnd)?SC_RESTORE:SC_MAXIMIZE;
                PostMessageW(hwnd,WM_SYSCOMMAND,command,0);
            }
        }else if(hit==frame_hover){
            return 0;
        }else{
            frame_hover=hit;
        }
        theme_paint_frame(hwnd);
        return 0;
    }
    if(msg==WM_NCMOUSEMOVE){
        int hit=wp==HTMINBUTTON||wp==HTMAXBUTTON||wp==HTCLOSE?(int)wp:0;
        if(hit!=frame_hover){
            frame_hover=hit;
            TRACKMOUSEEVENT track={sizeof(track),TME_NONCLIENT|TME_LEAVE,hwnd,0};
            TrackMouseEvent(&track);
            theme_paint_frame(hwnd);
        }
        if(hit){
            return 0;
        }
    }
    if(msg==WM_NCMOUSELEAVE||msg==WM_CAPTURECHANGED){
        frame_hover=0;
        if(msg==WM_CAPTURECHANGED){
            frame_pressed=0;
        }
    }
    if(msg==WM_NCPAINT){
        theme_paint_frame(hwnd);
        return 0;
    }
    LRESULT result=DefSubclassProc(hwnd,msg,wp,lp);
    if(msg==WM_NCACTIVATE||msg==WM_SETTEXT||msg==WM_NCMOUSELEAVE||msg==WM_CAPTURECHANGED){
        theme_paint_frame(hwnd);
    }
    return result;
}

static void theme_update_frame(void){
    SDL_Window *window=sdlgui_get_window();
    if(window==NULL){
        return;
    }
    HWND hwnd=SDL_GetPointerProperty(SDL_GetWindowProperties(window),SDL_PROP_WINDOW_WIN32_HWND_POINTER,NULL);
    if(hwnd==NULL){
        return;
    }
    unsigned color=theme_get_color("color.0");
    frame_background=RGB(color>>24,color>>16,color>>8);
    int brightness=299*GetRValue(frame_background)+587*GetGValue(frame_background)+114*GetBValue(frame_background);
    frame_foreground=brightness<140000?RGB(255,255,255):RGB(0,0,0);
    /* 旧版 SDK 没有 DWMWA_CAPTION_COLOR、DWMWA_BORDER_COLOR 和 DWMWA_TEXT_COLOR。 */
    if(SUCCEEDED(DwmSetWindowAttribute(hwnd,35,&frame_background,sizeof(frame_background)))){
        DwmSetWindowAttribute(hwnd,34,&frame_background,sizeof(frame_background));
        DwmSetWindowAttribute(hwnd,36,&frame_foreground,sizeof(frame_foreground));
    }else if(SetWindowSubclass(hwnd,theme_frame_proc,1,0)){
        DWORD policy=DWMNCRP_DISABLED;
        DwmSetWindowAttribute(hwnd,DWMWA_NCRENDERING_POLICY,&policy,sizeof(policy));
    }
    RedrawWindow(hwnd,NULL,NULL,RDW_FRAME|RDW_INVALIDATE|RDW_UPDATENOW);
}
