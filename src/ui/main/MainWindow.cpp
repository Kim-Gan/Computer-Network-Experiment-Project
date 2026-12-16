#include "MainWindow.h"
#include "ui/video/VideoWindow.h"
#include <QtWidgets>

MainWindow::MainWindow() {
    setWindowTitle("LabLink · 拨号");
    resize(470,460);
    setStyleSheet(R"(
        QWidget {font: 15px 'Microsoft YaHei UI';color:#18314b}
        QWidget#home {background:#f3f7fb}
        QLabel#title {font-size:30px;font-weight:bold;color:#124388}
        QLabel#hint {color:#516982}
        QLineEdit,QComboBox {background:white;padding:10px;border:1px solid #ccd9e6;border-radius:8px}
        QLineEdit {font-size:27px;letter-spacing:3px}
        QPushButton {background:#1461bb;color:white;border-radius:9px;padding:13px;font-weight:bold}
        QPushButton:hover {background:#104e96}
        QPushButton:disabled {background:#adbdce}
        QPushButton#end {background:#c43345}
    )");
    setObjectName("home");
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(34,28,34,30);
    layout->setSpacing(12);
    auto title = new QLabel("LabLink");
    title->setObjectName("title");
    layout->addWidget(title);
    auto hint = new QLabel("本地模拟  /  未连接 SIP 服务器");
    hint->setObjectName("hint");
    layout->addWidget(hint);
    layout->addSpacing(12);
    layout->addWidget(new QLabel("分机号码"));
    number = new QLineEdit;
    number->setPlaceholderText("例如 1002");
    layout->addWidget(number);
    layout->addWidget(new QLabel("模拟对方响应"));
    result = new QComboBox;
    result->addItems({"自动接听","拒接","无人接听（5 秒）"});
    layout->addWidget(result);
    status = new QLabel("等待拨号");
    layout->addWidget(status);
    auto row = new QHBoxLayout;
    audio = new QPushButton("语音呼叫");
    dialVideo = new QPushButton("视频呼叫");
    row->addWidget(audio);
    row->addWidget(dialVideo);
    layout->addLayout(row);
    cancel = new QPushButton;
    cancel->setObjectName("end");
    layout->addWidget(cancel);
    cancel->hide();
    video = new VideoWindow(this);
    auto dial = [this](bool camera){
        auto target = number->text().trimmed();
        if (!QRegularExpression("^[0-9]{1,12}$").match(target).hasMatch()) {
            status->setText("请输入 1 至 12 位数字分机号");
            return;
        }
        call.dial(target,camera,static_cast<MockCall::Result>(result->currentIndex()));
    };
    connect(audio,&QPushButton::clicked,this,[dial]{dial(false);});
    connect(dialVideo,&QPushButton::clicked,this,[dial]{dial(true);});
    connect(cancel,&QPushButton::clicked,this,[this]{call.end();});
    connect(video,&QDialog::finished,this,[this]{call.end();});
    connect(&call,&MockCall::changed,this,[this](QString text){
        bool idle = call.state == MockCall::Idle;
        bool connected = call.state == MockCall::Connected;
        number->setEnabled(idle);
        result->setEnabled(idle);
        audio->setEnabled(idle);
        dialVideo->setEnabled(idle);
        cancel->setVisible(!idle);
        cancel->setText(connected ? "挂断" : "取消呼叫");
        status->setText(call.number + "  ·  " + text);
        if (connected && call.video) video->start(call.number);
        if (idle) video->hide();
    });
}
