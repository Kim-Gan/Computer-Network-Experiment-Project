#include "ui_VideoWindow.h"
#include "VideoWindow.h"
#include <QtWidgets>

VideoWindow::VideoWindow(QWidget *owner, bool live) : QDialog(owner) {
    Ui::VideoWindow ui;
    ui.setupUi(this);
    setWindowFlags(Qt::Window);
    setWindowModality(Qt::NonModal);
    remote = ui.remote;
    retryVideo = new QPushButton("重新加载视频",this);
    retryVideo->setAutoDefault(false);
    retryVideo->setCursor(Qt::PointingHandCursor);
    retryVideo->hide();
    ui.remoteLayout->addWidget(retryVideo,0,0,Qt::AlignBottom|Qt::AlignHCenter);
    ui.remoteLayout->setContentsMargins(0,0,0,8);
    preview = ui.preview;
    camera = ui.camera;
    mic = ui.micButton;
    speaker = ui.speakerButton;
    setWindowTitle(live ? "LabLink · 视频通话" : "LabLink · 模拟视频");
    ui.modeLabel->setText(live ? "视频通话" : "视频通话（模拟）");
    remote->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    preview->setFixedSize(164,124);
    ui.previewInset->setAttribute(Qt::WA_TransparentForMouseEvents);
    for (auto button : {camera, mic, speaker, ui.hangButton}) {
        button->setIcon(QIcon(":/icons/" + button->objectName() + ".svg"));
        button->setIconSize({20,20});
        button->setCursor(Qt::PointingHandCursor);
    }
    auto fullShortcut = new QShortcut(QKeySequence(Qt::Key_F11),this);
    connect(fullShortcut,&QShortcut::activated,ui.fullButton,&QPushButton::click);
    connect(ui.fullButton,&QPushButton::clicked,this,[this]{
        if (isFullScreen()) showNormal(); else showFullScreen();
    });
    connect(ui.hangButton,&QPushButton::clicked,this,&QDialog::reject);
    camera->setToolTip(live ? "关闭或开启本地视频采集" : "仅模拟摄像头开关");
    speaker->setToolTip("仅控制本次通话的本机播放");
    connect(mic,&QPushButton::toggled,this,[this](bool muted){
        mic->setText(muted ? "恢复麦克风" : "麦克风");
    });
    connect(speaker,&QPushButton::toggled,this,[this](bool muted){
        speaker->setText(muted ? "恢复扬声器" : "扬声器");
    });
    connect(camera,&QPushButton::toggled,this,[this,live](bool on){
        camera->setText(on ? "关闭摄像头" : "打开摄像头");
        if (!live) preview->setText(on ? "本地模拟预览" : "摄像头已关闭");
    });
    if (live) return;
    auto timer = new QTimer(this);
    timer->setObjectName("callTimer");
    connect(timer,&QTimer::timeout,this,[label=ui.duration, timer]{
        auto seconds = timer->property("clock").toLongLong() + 1;
        timer->setProperty("clock",seconds);
        label->setText(QString("通话中 %1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0')));
    });
    connect(this,&QDialog::finished,timer,&QTimer::stop);
}

void VideoWindow::changeEvent(QEvent *event) {
    QDialog::changeEvent(event);
    if (event->type()==QEvent::WindowStateChange)
        findChild<QPushButton*>("fullButton")->setText(isFullScreen() ? "退出全屏  F11" : "全屏  F11");
}

void VideoWindow::resizeEvent(QResizeEvent *event) {
    QDialog::resizeEvent(event);
    const int w = qBound(104,width()/5,256);
    preview->setFixedSize(w+4,w*3/4+4);
    preview->parentWidget()->layout()->activate();
    remote->parentWidget()->layout()->activate();
}

void VideoWindow::start(QString number) {
    remote->setText("分机 " + number + "\n远端模拟画面");
    camera->setChecked(true);
    mic->setChecked(false);
    speaker->setChecked(false);
    findChild<QLabel *>("duration")->setText("通话中 00:00");
    auto timer = findChild<QTimer *>("callTimer");
    timer->setProperty("clock",0);
    timer->start(1000);
    show();
}
