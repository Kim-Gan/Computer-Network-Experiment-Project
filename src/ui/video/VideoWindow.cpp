#include "ui_VideoWindow.h"
#include "VideoWindow.h"
#include <QtWidgets>

VideoWindow::VideoWindow(QWidget *owner, bool live) : QDialog(owner) {
    Ui::VideoWindow ui;
    ui.setupUi(this);
    remote = ui.remote;
    preview = ui.preview;
    camera = ui.camera;
    mic = ui.micButton;
    auto hang = ui.hangButton;
    for (auto button : {camera, hang, ui.micButton, ui.speakerButton})
        button->setIcon(QIcon(":/icons/" + button->objectName() + ".svg"));
    auto audioControl = [this](QPushButton *button, QString enabled, QString muted){
        button->setToolTip("仅模拟开关，不操作实际音频设备");
        connect(button,&QPushButton::toggled,this,[=](bool off){
            button->setText(off ? muted : enabled);
        });
    };
    if (live) {
        setWindowTitle("LabLink / 视频通话");
        ui.modeLabel->setText("视频通话");
        ui.speakerButton->hide();
        ui.remoteLayout->setStretch(0,0);
        ui.remoteLayout->setStretch(1,1);
        ui.remoteLayout->setStretch(2,0);
        remote->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        camera->setToolTip("暂停向对方发送视频，摄像头可能仍在采集");
        auto full = new QShortcut(QKeySequence(Qt::Key_F11),this);
        connect(full,&QShortcut::activated,this,[this]{
            if (isFullScreen()) showNormal(); else showFullScreen();
        });
    } else {
        audioControl(ui.micButton,"麦克风","已静音");
        audioControl(ui.speakerButton,"扬声器","已关闭");
    }
    auto timer = new QTimer(this);
    connect(timer,&QTimer::timeout,this,[label=ui.duration, timer]() mutable {

        auto seconds = timer->property("clock").toLongLong() + 1;
        timer->setProperty("clock",seconds);
        label->setText(QString("%1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0')));
    });
    timer->setObjectName("callTimer");
    connect(this,&QDialog::finished,timer,&QTimer::stop);
    connect(hang,&QPushButton::clicked,this,&QDialog::reject);
    if (live) return;
    connect(camera,&QPushButton::toggled,this,[this](bool on){
        camera->setText(on ? "关闭摄像头" : "开启摄像头");
        preview->setText(on ? "本地 · 模拟预览" : "摄像头已关闭");
    });
}
void VideoWindow::start(QString number) {
    remote->setText("分机 " + number + "\n远端模拟画面");
    camera->setChecked(true);
    for (auto id : {"micButton","speakerButton"})
        findChild<QPushButton *>(id)->setChecked(false);
    findChild<QLabel *>("duration")->setText("00:00");
    auto timer = findChild<QTimer *>("callTimer");
    timer->setProperty("clock",0);
    timer->start(1000);
    show();
}
