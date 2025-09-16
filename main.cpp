#include "mainwindow.h"
#include <QApplication>
#include <QTextCodec>
#include <QWidget>
int main(int argc, char *argv[])
{
    // 启用高DPI缩放
    //QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    //QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication a(argc, argv);

    // 设置编码为UTF-8
    QTextCodec *codec = QTextCodec::codecForName("UTF-8");
    QTextCodec::setCodecForLocale(codec);

    MainWindow w;
    w.show();
    return a.exec();
}


