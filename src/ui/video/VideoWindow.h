#pragma once
#include <QDialog>
class QLabel;
class QPushButton;
class VideoWindow : public QDialog {
public:
    explicit VideoWindow(QWidget *owner, bool live = false);
    void start(QString number);
    QLabel *remote, *preview;
    QPushButton *retryVideo, *camera, *mic, *speaker;
protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
};
