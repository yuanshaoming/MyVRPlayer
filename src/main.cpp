#include "mainwindow.h"
#include <QApplication>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication application(argc, argv);
    application.setOrganizationName(QString::fromUtf8("MyVRPlayer"));
    application.setApplicationName(QString::fromUtf8("MyVRPlayer"));
    MainWindow window;
    window.show();
    if (application.arguments().size() > 1) {
        const QString path = application.arguments().at(1);
        QTimer::singleShot(0, &window, [&window, path]() { window.openFile(path); });
    }
    return application.exec();
}
