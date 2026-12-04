#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Line Access"));
    QApplication::setApplicationDisplayName(QStringLiteral("产线人员身份核验与门禁管理"));

    MainWindow window;
    window.show();
    return app.exec();
}
