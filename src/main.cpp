#include <QApplication>
#include "ui/main/MainWindow.h"
int runChecks(MainWindow &window);
int main(int argc, char **argv) {
    QApplication app(argc,argv);
    MainWindow window;
    window.show();
    if (app.arguments().contains("--test")) return runChecks(window);
    return app.exec();
}
