#define _POSIX_C_SOURCE 200809L
#include <gtk/gtk.h>
#include <stdint.h>
#include "common.h"

typedef struct {
    GtkWidget *root;
    GtkWidget *scroll;
    GtkWidget *list;
    GtkAdjustment *adjustment;
    cairo_surface_t *image;
    cairo_t *cr;
}gtk_scene_t;

static int render_frame(void *data,int offset){
    gtk_scene_t *scene=data;
    gtk_adjustment_set_value(scene->adjustment,offset);
    gtk_widget_allocate(scene->root,BENCH_WIDTH,BENCH_HEIGHT,-1,NULL);

    GtkSnapshot *snapshot=gtk_snapshot_new();
    gtk_widget_snapshot_child(scene->root,scene->scroll,snapshot);
    GskRenderNode *node=gtk_snapshot_free_to_node(snapshot);
    if(node==NULL){
        return 0;
    }
    cairo_set_source_rgb(scene->cr,1.0,1.0,1.0);
    cairo_paint(scene->cr);
    gsk_render_node_draw(node,scene->cr);
    gsk_render_node_unref(node);
    cairo_surface_flush(scene->image);
    return cairo_status(scene->cr)==CAIRO_STATUS_SUCCESS;
}

static unsigned frame_pixel(void *data,int y){
    gtk_scene_t *scene=data;
    const unsigned char *pixels=cairo_image_surface_get_data(scene->image);
    size_t offset=(size_t)cairo_image_surface_get_stride(scene->image)*(size_t)y+
        (BENCH_WIDTH/2)*sizeof(uint32_t);
    uint32_t value;
    memcpy(&value,pixels+offset,sizeof(value));
    return (unsigned)(value&0xFFFFFFu);
}

static void clear_rows(void *data){
    gtk_scene_t *scene=data;
    GtkWidget *row;
    while((row=gtk_widget_get_last_child(scene->list))!=NULL){
        gtk_box_remove(GTK_BOX(scene->list),row);
    }
}

static void append_row(GtkWidget *list,int index){
    GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
    gtk_widget_set_size_request(row,-1,BENCH_ROW_HEIGHT);
    gtk_widget_add_css_class(row,index%2?"bench-alt":"bench-base");

    char title[32];
    bench_row_title(title,sizeof(title),index);
    GtkWidget *label=gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(label),0.0f);
    gtk_widget_set_hexpand(label,TRUE);
    gtk_widget_set_margin_start(label,BENCH_INSET);

    GtkWidget *button=gtk_button_new_with_label("Details");
    gtk_widget_set_size_request(button,BENCH_BUTTON_WIDTH,BENCH_BUTTON_HEIGHT);
    gtk_widget_set_valign(button,GTK_ALIGN_CENTER);
    gtk_widget_set_margin_end(button,BENCH_INSET);
    gtk_box_append(GTK_BOX(row),label);
    gtk_box_append(GTK_BOX(row),button);
    gtk_box_append(GTK_BOX(list),row);
}

int main(int argc,char **argv){
    bench_options_t options;
    if(!bench_options(argc,argv,&options)){
        return EXIT_FAILURE;
    }

    double start=bench_now_ms();
    if(!gtk_init_check()){
        fputs("GTK4: unable to open a display. Use a desktop session or Xvfb.\n",stderr);
        return EXIT_FAILURE;
    }
    g_object_set(gtk_settings_get_default(),"gtk-enable-animations",FALSE,NULL);
    GtkWidget *window=gtk_window_new();
    gtk_widget_realize(window);
    gtk_scene_t scene={0};
    scene.image=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,BENCH_WIDTH,BENCH_HEIGHT);
    scene.cr=cairo_create(scene.image);

    /* 真实控件使用同样的行高、字体大小与背景色。 */
    char css[512];
    snprintf(css,sizeof(css),
        ".bench-list { font: 14px sans-serif; } .bench-base { background: #%06x; } "
        ".bench-alt { background: #%06x; } .bench-list button { min-width: 0; min-height: 0; "
        "padding: 0 8px; } .bench-scroll { background: #ffffff; } "
        ".bench-scroll scrollbar slider { min-width: 4px; min-height: 4px; }",
        bench_row_rgb(0),bench_row_rgb(1));
    GtkCssProvider *style=gtk_css_provider_new();
#if GTK_CHECK_VERSION(4,12,0)
    gtk_css_provider_load_from_string(style,css);
#else
    gtk_css_provider_load_from_data(style,css,-1);
#endif
    GdkDisplay *display=gdk_display_get_default();
    gtk_style_context_add_provider_for_display(display,GTK_STYLE_PROVIDER(style),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    scene.root=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
    scene.scroll=gtk_scrolled_window_new();
    gtk_widget_add_css_class(scene.scroll,"bench-scroll");
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scene.scroll),GTK_POLICY_EXTERNAL,GTK_POLICY_EXTERNAL);
    gtk_widget_set_vexpand(scene.scroll,TRUE);
    gtk_window_set_child(GTK_WINDOW(window),scene.root);
    gtk_box_append(GTK_BOX(scene.root),scene.scroll);

    scene.list=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
    gtk_widget_add_css_class(scene.list,"bench-list");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scene.scroll),scene.list);
    scene.adjustment=gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scene.scroll));
    gtk_widget_allocate(scene.root,BENCH_WIDTH,BENCH_HEIGHT,-1,NULL);
    /* 映射需要生成渲染节点的子树，顶层窗口保持隐藏。 */
    gtk_widget_map(scene.root);
    int ready=render_frame(&scene,0);
    bench_result_t result={0};
    result.init_ms=bench_now_ms()-start;
    result.memory[BENCH_EMPTY]=bench_memory();

    start=bench_now_ms();
    for(int i=0;i<options.rows;i++){
        append_row(scene.list,i);
    }
    gtk_widget_allocate(scene.root,BENCH_WIDTH,BENCH_HEIGHT,-1,NULL);
    result.build_ms=bench_now_ms()-start;
    result.memory[BENCH_BUILT]=bench_memory();

    char version[32],backend[64];
    snprintf(version,sizeof(version),"%u.%u.%u",
        gtk_get_major_version(),gtk_get_minor_version(),gtk_get_micro_version());
    snprintf(backend,sizeof(backend),"%s/Cairo",G_OBJECT_TYPE_NAME(display));
    result.toolkit="GTK4";
    result.version=version;
    result.backend=backend;
    int ok=ready&&bench_run(&options,&result,&scene,render_frame,frame_pixel,clear_rows);
    cairo_destroy(scene.cr);
    cairo_surface_destroy(scene.image);
    gtk_widget_unmap(scene.root);
    gtk_window_destroy(GTK_WINDOW(window));
    gtk_style_context_remove_provider_for_display(display,GTK_STYLE_PROVIDER(style));
    g_object_unref(style);
    return ok?EXIT_SUCCESS:EXIT_FAILURE;
}
