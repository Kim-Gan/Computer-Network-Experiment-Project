#pragma once
#include <QDialog>
class QLabel;
class QPushButton;
class VideoWindow : public QDialog {
public:
    explicit VideoWindow(QWidget *owner, bool live = false);
    void start(QString number);
    QLabel *remote, *preview;
    QPushButton *camera, *mic, *speaker, *toAudio;
    QLabel *duration, *modeLabel;
protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
};
