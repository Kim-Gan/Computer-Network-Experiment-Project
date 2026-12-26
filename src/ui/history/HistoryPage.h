#pragma once
#include <QWidget>
class MainWindow;
class QTableWidget;
class QLabel;
class QComboBox;
class QLineEdit;
class QPushButton;

class HistoryPage final : public QWidget {
public:
    explicit HistoryPage(MainWindow* window);
    void display(bool reset = true);
    void setBusy(bool value);
private:
    MainWindow* phone;
    QTableWidget* table;
    QComboBox* filter;
    QLineEdit* search;
    QLabel* summary;
    QPushButton *redial, *details;
    void showDetails();
    QString warning;
    bool busy = false;
    void applyFilter();
    void updateButton();
};
