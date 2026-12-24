#pragma once
#include <QWidget>
#include "mock/MockCall.h"
class QLineEdit;
class QComboBox;
class QPushButton;
class QLabel;
class VideoWindow;
class MainWindow : public QWidget {
public:
    explicit MainWindow(bool live = false);
    QPushButton *logout = nullptr, *answer = nullptr, *mute = nullptr;
    void setIdentity(const QString& extension);
    QPushButton* callBar = nullptr;
    void setBusy(bool busy);
    MockCall call;
    VideoWindow *video = nullptr;
    QLineEdit *number;
    QComboBox *result;
    QPushButton *audio, *dialVideo, *cancel;
    QLabel *status;
};
