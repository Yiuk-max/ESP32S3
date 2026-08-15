#include <QApplication>
#include <QIcon>

#include "MainWindow.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("Esp32TelemetryPanel");
    QApplication::setOrganizationName("Yiuk");
    app.setWindowIcon(QIcon(":/app.ico"));   // 程序图标（由 resources.qrc 编译进可执行文件）

    MainWindow w;

    // 开机自启动（--tray）：直接进入系统托盘，不显示主窗口
    if (app.arguments().contains(QStringLiteral("--tray")))
        w.startInTray();
    else
        w.show();

    return app.exec();
}
