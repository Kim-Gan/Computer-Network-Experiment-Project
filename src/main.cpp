#include <QApplication>
#include <QMessageBox>
#include "database/DatabaseManager.h"
#include "ui/main/MainWindow.h"
int runChecks(MainWindow &window);
bool checkContactPersistence();
int runLogin(QApplication&);
int main(int argc, char **argv) {
    QApplication app(argc,argv);
    if (!app.arguments().contains("--test") && !app.arguments().contains("--mock")) {
        lablink::DatabaseManager database;
        QString error;
        if (!database.open(error))
            QMessageBox::warning(nullptr, "LabLink", "本地数据库不可用，历史记录功能受限。\n" + error);
        return runLogin(app);
    }
    if (app.arguments().contains("--test") && !checkContactPersistence()) return 29;
    lablink::DatabaseManager mockDatabase;
    QString error;
    if (!mockDatabase.open(error, ":memory:")) return 20;
    MainWindow window;
    window.show();
    if (app.arguments().contains("--test")) return runChecks(window);
    return app.exec();
}
