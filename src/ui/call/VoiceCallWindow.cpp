#include "VoiceCallWindow.h"
#include <QApplication>
#include <QListWidget>

VoiceCallWindow::VoiceCallWindow(QWidget* parent) : QDialog(parent) {
    ui.setupUi(this);
    setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint);
    ui.content->setContentsMargins(28,36,28,28);
    ui.actions->setSpacing(12);
    ui.content->setStretch(0,2);
    ui.content->setStretch(4,1);
    ui.invite->setWordWrap(true);
    ui.caller->setTextFormat(Qt::PlainText);
    for (auto b : {primary(),hangup()}) {
        b->setAutoDefault(false);
        b->setIconSize({20,20});
    }
    hangup()->setIcon(QIcon(":/icons/hangButton.svg"));
    setStyleSheet(R"(
        QDialog { background: #101e34; }
        QLabel { background: transparent; color: #abc2df; font-size: 15px; }
        QLabel#caller { color: white; font-size: 25px; font-weight: bold; }
        QLabel#invite { color: #cee2ff; padding-top: 12px; }
        QLabel#clockLabel { color: white; font: 30px 'Consolas'; }
        QPushButton { background: #bf394c; color:white; border-radius: 14px;
                      padding: 12px; min-height: 24px; font-size: 15px; }
        QPushButton:hover { background: #db4156; }
        QPushButton#answerCall { background:#324b6c; }
        QPushButton#answerCall:hover { background:#415f87; }
        QPushButton:focus { border: 1px solid #a7cef7; }
    )");
    dismiss.setSingleShot(true);
    connect(&dismiss,&QTimer::timeout,this,&QWidget::hide);
}

void VoiceCallWindow::present(const QString& extension, bool video, bool incoming) {
    dismiss.stop();
    ended = false;
    target = extension;
    videoCall = video;
    hangup()->setIcon(QIcon(":/icons/hangButton.svg"));
    QString name;
    QIcon icon;
    auto list = parentWidget()->findChild<QListWidget*>("members");
    for (int i=0; list && i<list->count(); ++i) {
        auto item = list->item(i);
        if (item->data(Qt::UserRole).toString() != extension) continue;
        name = item->data(Qt::UserRole+1).toString();
        icon = item->icon();
        break;
    }
    identity = !name.isEmpty() ? name : extension.isEmpty() ? QStringLiteral("未知号码") : extension;
    if (icon.isNull()) ui.portrait->setText("LabLink");
    else ui.portrait->setPixmap(icon.pixmap(96,96));
    ui.caller->setText(identity);
    ui.detail->setText("分机 " + extension);
    ui.detail->setVisible(!name.isEmpty());
    setWindowTitle(video ? "LabLink · 视频通话" : "LabLink · 语音通话");
    primary()->setText(video ? "接听视频" : "接听语音");
    primary()->setIcon(QIcon());
    primary()->setStyleSheet("QPushButton{background:#118475} QPushButton:hover{background:#139b86}");
    sync(incoming,false,false,false,incoming ? (video ? "邀请你进行视频通话" : "邀请你进行语音通话") : "正在拨号…",{});
    showNormal();
    raise();
    activateWindow();
    if (incoming) QApplication::alert(this);
}

void VoiceCallWindow::sync(bool ringing, bool connected, bool stopping, bool muted,
                           const QString& status, const QString& time) {
    ui.invite->setText(status);
    ui.clockLabel->setText(time);
    primary()->setVisible(!stopping && (ringing || connected));
    if (connected && !primary()->styleSheet().isEmpty()) {
        primary()->setStyleSheet({});
        primary()->setIcon(QIcon(":/icons/micButton.svg"));
    }
    if (connected) primary()->setText(muted ? "恢复麦克风" : "静音");
    hangup()->setVisible(!stopping);
    hangup()->setText(ringing ? "拒接" : connected ? "挂断" : "取消呼叫");
}

void VoiceCallWindow::finishCall(const QString& reason,const QString& time) {
    ended = true;
    sync(false,false,true,false,reason,time);
    dismiss.start(time.isEmpty() ? 2000 : 1600);
}

void VoiceCallWindow::showFailure(const QString& reason, bool editNumber) {
    dismiss.stop();
    ended = true;
    sync(false,false,true,false,reason,{});
    hangup()->setIcon({});
    hangup()->setText("关闭");
    primary()->setIcon({});
    primary()->setText(editNumber ? "修改号码" : "重新拨号");
    primary()->setProperty("editNumber",editNumber);
    hangup()->show();
    primary()->show();
}

void VoiceCallWindow::reject() {
    if (ended) hide();
    else hangup()->click();
}
