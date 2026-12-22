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
    MainWindow();
    MockCall call;
    VideoWindow *video;
    QLineEdit *number;
    QComboBox *result;
    QPushButton *audio, *dialVideo, *cancel;
    QLabel *status;
};
