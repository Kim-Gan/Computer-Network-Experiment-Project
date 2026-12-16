#pragma once
#include <QDialog>
class QLabel;
class QPushButton;
class VideoWindow : public QDialog {
public:
    explicit VideoWindow(QWidget *owner);
    void start(QString number);
    QLabel *remote, *preview;
    QPushButton *camera;
};
