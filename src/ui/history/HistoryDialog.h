#pragma once
#include <QDialog>
class MainWindow;
class QTableWidget;
class QLabel;
class QComboBox;
class QLineEdit;
class QPushButton;

class HistoryDialog final : public QDialog {
public:
    explicit HistoryDialog(MainWindow* window);
    void display();
private:
    MainWindow* phone;
    QTableWidget* table;
    QComboBox* filter;
    QLineEdit* search;
    QLabel* summary;
    QPushButton* redial;
    QString warning;
    void applyFilter();
    void updateButton();
};
