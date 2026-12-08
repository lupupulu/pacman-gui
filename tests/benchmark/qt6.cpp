#include <QApplication>
#include <QBoxLayout>
#include <QColor>
#include <QFont>
#include <QImage>
#include <QLabel>
#include <QPalette>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QString>
#include "common.h"

struct qt_scene_t {
    QScrollArea scroll;
    QImage image{BENCH_WIDTH,BENCH_HEIGHT,QImage::Format_ARGB32_Premultiplied};
    QWidget *content=nullptr;
    QVBoxLayout *list=nullptr;
};

static int render_frame(void *data,int offset){
    auto *scene=static_cast<qt_scene_t *>(data);
    scene->scroll.verticalScrollBar()->setValue(offset);
    scene->image.fill(Qt::white);
    scene->scroll.render(&scene->image);
    return !scene->image.isNull();
}

static unsigned frame_pixel(void *data,int y){
    auto *scene=static_cast<qt_scene_t *>(data);
    return scene->image.pixel(BENCH_WIDTH/2,y)&0xFFFFFFu;
}

static void clear_rows(void *data){
    auto *scene=static_cast<qt_scene_t *>(data);
    while(scene->list->count()>0){
        auto *item=scene->list->takeAt(scene->list->count()-1);
        delete item->widget();
        delete item;
    }
    scene->content->setFixedSize(BENCH_WIDTH,BENCH_HEIGHT);
    scene->list->activate();
}

static void append_row(QVBoxLayout *list,int index){
    auto *row=new QWidget;
    row->setFixedHeight(BENCH_ROW_HEIGHT);
    row->setAutoFillBackground(true);
    QPalette palette=row->palette();
    palette.setColor(QPalette::Window,QColor::fromRgb(bench_row_rgb(index)));
    row->setPalette(palette);

    auto *line=new QHBoxLayout(row);
    line->setContentsMargins(BENCH_INSET,0,BENCH_INSET,0);
    line->setSpacing(0);
    char title[32];
    bench_row_title(title,sizeof(title),index);
    auto *label=new QLabel(QString::fromUtf8(title));
    auto *button=new QPushButton(QStringLiteral("Details"));
    button->setFixedSize(BENCH_BUTTON_WIDTH,BENCH_BUTTON_HEIGHT);
    line->addWidget(label,1);
    line->addWidget(button,0,Qt::AlignVCenter);
    list->addWidget(row);
}

int main(int argc,char **argv){
    bench_options_t options;
    if(!bench_options(argc,argv,&options)){
        return EXIT_FAILURE;
    }

    double start=bench_now_ms();
    /* 参数由基准处理，Qt 只接收程序名。 */
    int qt_argc=1;
    char *qt_argv[]={argv[0],nullptr};
    QApplication app(qt_argc,qt_argv);
    app.setStyle(QStringLiteral("Fusion"));
    QFont font(QStringLiteral("sans-serif"));
    font.setPixelSize(14);
    app.setFont(font);
    qt_scene_t scene;
    scene.scroll.setAttribute(Qt::WA_DontShowOnScreen);
    scene.scroll.setFrameShape(QFrame::NoFrame);
    scene.scroll.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scene.scroll.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scene.scroll.resize(BENCH_WIDTH,BENCH_HEIGHT);
    scene.content=new QWidget;
    scene.content->setAutoFillBackground(true);
    QPalette content_palette=scene.content->palette();
    content_palette.setColor(QPalette::Window,Qt::white);
    scene.content->setPalette(content_palette);
    scene.content->setFixedSize(BENCH_WIDTH,BENCH_HEIGHT);
    scene.list=new QVBoxLayout(scene.content);
    scene.list->setContentsMargins(0,0,0,0);
    scene.list->setSpacing(0);
    scene.scroll.setWidget(scene.content);
    scene.scroll.show();
    int ready=render_frame(&scene,0);
    bench_result_t result={};
    result.init_ms=bench_now_ms()-start;
    result.memory[BENCH_EMPTY]=bench_memory();

    start=bench_now_ms();
    scene.content->hide();
    scene.content->setFixedSize(BENCH_WIDTH,options.rows*BENCH_ROW_HEIGHT);
    for(int i=0;i<options.rows;i++){
        append_row(scene.list,i);
    }
    scene.content->show();
    scene.list->activate();
    result.build_ms=bench_now_ms()-start;
    result.memory[BENCH_BUILT]=bench_memory();

    QByteArray backend=QGuiApplication::platformName().toUtf8()+"/Raster";
    result.toolkit="Qt6 Widgets";
    result.version=qVersion();
    result.backend=backend.constData();
    return ready&&bench_run(&options,&result,&scene,render_frame,frame_pixel,clear_rows)?
        EXIT_SUCCESS:EXIT_FAILURE;
}
