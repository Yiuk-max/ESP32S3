#include <QApplication>

#include "MainWindow.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("Esp32TelemetryPanel");
    QApplication::setOrganizationName("Yiuk");

    MainWindow w;
    w.show();
    return app.exec();
}
