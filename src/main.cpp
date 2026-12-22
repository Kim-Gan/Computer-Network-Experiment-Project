#include <QApplication>
#include "ui/main/MainWindow.h"
int runChecks(MainWindow &window);
int runLogin(QApplication&);
int main(int argc, char **argv) {
    QApplication app(argc,argv);
    if (!app.arguments().contains("--test") && !app.arguments().contains("--mock"))
        return runLogin(app);
    MainWindow window;
    window.show();
    if (app.arguments().contains("--test")) return runChecks(window);
    return app.exec();
}
