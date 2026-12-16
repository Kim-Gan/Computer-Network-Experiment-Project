#include "VideoWindow.h"
#include <QtWidgets>

VideoWindow::VideoWindow(QWidget *owner) : QDialog(owner) {
    setWindowTitle("LabLink  /  模拟视频");
    resize(680, 460);
    setStyleSheet("QDialog{background:#101c32} QLabel{color:white;background:#223653;border-radius:14px}");
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(20,20,20,20);
    auto stage = new QGridLayout;
    remote = new QLabel;
    remote->setAlignment(Qt::AlignCenter);
    remote->setStyleSheet("font-size:22px");
    stage->addWidget(remote,0,0);
    preview = new QLabel;
    preview->setAlignment(Qt::AlignCenter);
    preview->setStyleSheet("background:#365877;border:2px solid #7294af;border-radius:12px");
    preview->setFixedSize(170,104);
    stage->addWidget(preview,0,0,Qt::AlignRight | Qt::AlignBottom);
    layout->addLayout(stage,1);
    auto row = new QHBoxLayout;
    camera = new QPushButton("模拟摄像头");
    camera->setCheckable(true);
    camera->setAutoDefault(false);
    auto hang = new QPushButton("挂断");
    hang->setObjectName("end");
    row->addWidget(camera);
    row->addWidget(hang);
    layout->addLayout(row);
    connect(hang,&QPushButton::clicked,this,&QDialog::reject);
    connect(camera,&QPushButton::toggled,this,[this](bool on){
        camera->setText(on ? "关闭摄像头" : "开启摄像头");
        preview->setText(on ? "本地 · 模拟预览" : "摄像头已关闭");
    });
}
void VideoWindow::start(QString number) {
    remote->setText("分机 " + number + "\n远端模拟画面");
    camera->setChecked(true);
    show();
}
