#include "MainWindow.h"

#include <QApplication>
#include <QFile>
#include <QStyleFactory>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName("QtPaint");
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));       // base neutra para o estilo da faixa de opções
    QFile qss(QStringLiteral(":/ribbon.qss"));
    if (qss.open(QIODevice::ReadOnly)) app.setStyleSheet(QString::fromUtf8(qss.readAll()));
    MainWindow w;
    w.show();
    return app.exec();
}
