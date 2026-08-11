#include <QApplication>
#include <QIcon>

#include "MainWindow.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("Esp32TelemetryPanel");
    QApplication::setOrganizationName("Yiuk");
    app.setWindowIcon(QIcon(":/app.ico"));   // 程序图标（由 resources.qrc 编译进可执行文件）

    MainWindow w;
    w.show();
    return app.exec();
}
