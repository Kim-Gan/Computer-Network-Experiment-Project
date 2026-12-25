#include "SipEngine.h"
#ifdef LABLINK_INTEGRATED
#include "ui/main/MainWindow.h"
#include "contacts/PresenceMonitor.h"
#include "ui/video/VideoWindow.h"
#include "ui/video/VideoSink.h"
#endif
#include <QApplication>
#include <QCloseEvent>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QRegularExpression>
#include <QVBoxLayout>

class LoginWindow final : public QWidget {
    using State = lablink::SipAccount::State;
    lablink::SipEngine engine;
    QLineEdit server{"192.168.56.10"}, extension{"1001"}, password;
    QLabel status;
    QPushButton action{"登录"};
    QTimer timer;
    QElapsedTimer elapsed;
    State phase = State::Offline;
    bool closing = false;
#ifdef LABLINK_INTEGRATED
    MainWindow phone{true};
    lablink::PresenceMonitor presence;
    QElapsedTimer presenceClock;
    QLineEdit& number = *phone.number;
    QLabel& callStatus = *phone.status;
    QPushButton &dial = *phone.audio, &accept = *phone.answer,
                &stop = *phone.cancel, &mute = *phone.mute;
    bool eventFilter(QObject* object, QEvent* event) override {
        if (object == &phone && event->type() == QEvent::Close) {
            event->ignore();
            QTimer::singleShot(0,this,[this]{ close(); });
            return true;
        }
        return QWidget::eventFilter(object,event);
    }
#else
    QWidget phone;
    QLineEdit number;
    QLabel callStatus;
    QPushButton dial{"语音呼叫"}, accept{"接听"}, stop{"挂断"}, mute{"静音"};
#endif
    QElapsedTimer duration;
    bool notified = false;
#if defined(LABLINK_INTEGRATED) && PJMEDIA_HAS_VIDEO
    VideoSink localView, remoteView;
    unsigned revision = 0;
    QElapsedTimer frameClock;
    void clearVideo() {
        localView.reset();
        remoteView.reset();
        frameClock.invalidate();
        phone.video->hide();
        phone.video->remote->clear();
        phone.video->preview->clear();
    }
    void updateVideo(lablink::SipCall& call, const QString& time) {
        call.pollCamera();
        auto* v = phone.video;
        v->modeLabel->setText(call.cameraState.unconfirmed() ? "摄像头状态未获对方确认" : "视频通话");
        if (!frameClock.isValid() || revision != call.mediaRevision) {
            localView.reset();
            remoteView.reset();
            revision = call.mediaRevision;
            v->remote->setText(call.remoteSlot < 0 ? "未协商远端视频，当前可语音通话" : "等待对方画面…");
            v->preview->setText("等待本地画面…");
            v->setWindowTitle("视频通话 · " + number.text() + "  (F11 全屏)");
            if (!frameClock.isValid()) v->show();
            frameClock.start();
        }
        v->findChild<QLabel*>("duration")->setText(time);
        v->mic->setChecked(call.muted);
        v->speaker->setChecked(call.speakerMuted);
        v->camera->setEnabled(call.encoderSlot >= 0);
        v->camera->setChecked(call.sending);
        if (frameClock.elapsed() < 50) return;
        frameClock.restart();
        if (call.cameraState.peerOff) {
            remoteView.reset();
            v->remote->setText("对方已关闭摄像头");
        } else if (call.remoteSlot >= 0) {
            if (v->remote->text() == "对方已关闭摄像头")
                v->remote->setText("等待对方画面…");
            if (remoteView.attach(call.remoteSlot, 640, 480)) remoteView.paint(v->remote);
            else v->remote->setText("远端视频连接失败");
        }
        if (!call.sending || call.encoderSlot < 0) {
            localView.reset();
            v->preview->setText(call.cameraError ? "摄像头启动失败，请重试" : call.sending ? "未启用上行视频" : "摄像头已关闭");
            return;
        }
        pjsua_vid_conf_port_info info{};
        if (pjsua_vid_conf_get_port_info(call.encoderSlot, &info) == PJ_SUCCESS &&
            info.transmitter_cnt && localView.attach(info.transmitters[0], 320, 240))
            localView.paint(v->preview);
        else v->preview->setText("等待摄像头…");
    }
#endif

    void refreshPhone() {
        auto& call = engine.account()->call;
#ifdef LABLINK_INTEGRATED
        if (call && call->incoming && !notified) {
            auto match = QRegularExpression("sips?:([0-9]+)@").match(QString::fromStdString(call->peer));
            number.setText(match.captured(1));
            phone.history.begin(number.text(),true,call->video);
        }
        if (call && call->wasConnected) phone.history.answered();
#endif
        if (call && call->ended) {
#if defined(LABLINK_INTEGRATED) && PJMEDIA_HAS_VIDEO
            clearVideo();
#endif
            int code = call->code;
#ifdef LABLINK_INTEGRATED
            phone.history.finish(code,call->cancelled,call->rejectedLocally);
#endif
            callStatus.setText(call->rejectedLocally ? "已拒接来电" :
                call->cancelled ? "已取消呼叫" :
                code == PJSIP_SC_DECLINE ? "对方已拒接" :
                code == PJSIP_SC_BUSY_HERE || code == PJSIP_SC_BUSY_EVERYWHERE ? "对方忙线" :
                code == 408 || code == 480 ? "无人接听或分机不可用" :
                code >= 300 ? QString("呼叫结束（SIP %1）").arg(code) : "通话已结束");
            call.reset();
            if (closing) { submit(); return; }
        }
#ifdef LABLINK_INTEGRATED
        phone.setBusy(bool(call));
#endif
        action.setEnabled(!call);
        number.setEnabled(!call);
        dial.setVisible(!call);
        accept.setVisible(call && call->incoming);
        accept.setText(call && call->video ? "接听视频" : "接听");
        stop.setVisible(bool(call));
        mute.setVisible(call && call->connected && !call->stopping);
        if (!call) {
            notified = false;
            duration.invalidate();
            return;
        }
        if (call->incoming && !notified) {
            notified = true;
#ifdef LABLINK_INTEGRATED
            phone.showNormal();
            phone.raise();
            QApplication::alert(&phone);
#else
            showNormal();
            raise();
            QApplication::alert(this);
#endif
        }
        stop.setEnabled(!call->stopping);
        stop.setText(call->incoming ? "拒接" : call->connected ? "挂断" : "取消呼叫");
        mute.setText(call->muted ? "恢复麦克风" : "静音");
        QString text = call->incoming ? "来电" : "等待接听";
        if (call->video) text.prepend("视频 · ");
        if (call->connected) {
            if (!duration.isValid()) duration.start();
            auto t = duration.elapsed() / 1000;
            text = QString("通话中 %1:%2").arg(t/60,2,10,QChar('0')).arg(t%60,2,10,QChar('0'));
#if defined(LABLINK_INTEGRATED) && PJMEDIA_HAS_VIDEO
            if (call->video && !call->stopping) updateVideo(*call, text);
#endif
            if (call->muted) text += " · 已静音";
            if (call->audioError) text += " · 音频设备连接失败";
        }
        if (call->stopping) text = "正在结束";
        callStatus.setText(text + "  " + QString::fromStdString(call->peer).left(64));
    }

    void phoneAction(QPushButton* button) {
        if (phase != State::Online) return;
        auto* acc = engine.account();
        auto& call = acc->call;
        try {
            bool video = false;
#if defined(LABLINK_INTEGRATED) && PJMEDIA_HAS_VIDEO
            video = button == phone.dialVideo;
#endif
            if ((button == &dial || video) && !call) {
                auto id = number.text().trimmed();
                if (!QRegularExpression("^[0-9]{1,16}$").match(id).hasMatch()
                    || id == extension.text().trimmed()) {
                    callStatus.setText("请输入其他成员的数字分机号");
                    return;
                }
#ifdef LABLINK_INTEGRATED
                phone.history.begin(id,false,video);
#endif
                acc->dial(id.toStdString(), server.text().trimmed().toStdString(), video);
            } else if (call && !call->ended) {
                if (button == &accept && call->incoming) call->reply(PJSIP_SC_OK);
                if (button == &stop) {
#if defined(LABLINK_INTEGRATED) && PJMEDIA_HAS_VIDEO
                    if (call->video) clearVideo();
#endif
                    call->stop();
                }
                if (button == &mute && call->connected) call->toggleMute();
#if defined(LABLINK_INTEGRATED) && PJMEDIA_HAS_VIDEO
                if (button == phone.video->camera && call->connected && !call->stopping) {
                    localView.reset();
                    phone.video->preview->clear();
                    try { call->toggleCamera(); }
                    catch (const pj::Error&) {
                        phone.video->camera->setChecked(call->sending);
                        if (!call->sending) call->cameraError = true;
                        throw;
                    }
                    if (!call->sending) phone.video->preview->setText("摄像头已关闭");
                }
                if (button == phone.video->speaker && call->connected && !call->stopping)
                    call->toggleSpeaker();
#endif
            }
            refreshPhone();
        } catch (const pj::Error& e) {
#ifdef LABLINK_INTEGRATED
            if (!call) phone.history.finish(0,false,false,true);
#endif
            callStatus.setText(QString("通话操作失败（%1），请检查音视频设备").arg(e.status));
        }
    }

    void showState(State state, const QString& text, bool error = false) {
        phase = state;
#ifdef LABLINK_INTEGRATED
        if (state == State::Online) {
            phone.setIdentity(extension.text().trimmed(), server.text().trimmed(),engine.account()->getId());
            presence.start(*engine.account(),server.text().trimmed(),extension.text().trimmed(),
                           phone.contactNumbers());
            presenceClock.start();
            refreshPhone();
            phone.show();
            hide();
        } else {
            presence.clear();
            show();
            phone.hide();
        }
#else
        phone.setVisible(state == State::Online);
#endif
        if (state != State::Online) {
            duration.invalidate();
            notified = false;
            callStatus.clear();
        }
        bool idle = state == State::Offline;
        for (auto field : {&server, &extension, &password}) field->setEnabled(idle);
        action.setEnabled(idle || state == State::Online);
        action.setText(idle ? "登录" : state == State::Online ? "退出登录" :
                       state == State::Registering ? "正在登录…" : "正在退出…");
        status.setStyleSheet(error ? "color:#ba3030" : "color:#11766a");
        status.setText(text);
    }

    void finish(const QString& message, bool error = true) {
#ifdef LABLINK_INTEGRATED
        presence.clear();
        phone.hide();
        phone.history.finish(0,false,false,true);
#endif
        timer.stop();
#if defined(LABLINK_INTEGRATED) && PJMEDIA_HAS_VIDEO
        clearVideo();
#endif
        engine.reset();
        showState(State::Offline, message, error);
        password.setFocus();
        if (closing) close();
    }

    void submit() {
        try {
            if (phase == State::Online) {
                showState(State::Unregistering, "正在取消分机注册…");
                engine.logout();
            } else if (phase == State::Offline) {
                auto host = server.text().trimmed();
                auto id = extension.text().trimmed();
                if (QHostAddress(host).protocol() != QAbstractSocket::IPv4Protocol ||
                    !QRegularExpression("^[0-9]{1,16}$").match(id).hasMatch() ||
                    password.text().isEmpty()) {
                    showState(State::Offline, "请填写服务器 IPv4 地址、数字分机号和密码。", true);
                    return;
                }
                showState(State::Registering, "正在连接 FreeSWITCH…");
                engine.login(host.toStdString(), id.toStdString(), password.text().toStdString());
                password.clear();
            } else return;
            elapsed.restart();
            timer.start(20);
        } catch (const pj::Error&) {
            password.clear();
            finish("请求失败，请检查服务器地址和网络。");
        }
    }

    void tick() {
        try {
            engine.poll();
            const auto* acc = engine.account();
            auto state = acc->state();
            if (state == State::Failed) {
                int code = acc->sipCode();
                if (phase == State::Unregistering)
                    finish("未确认注销，服务器记录可能暂时保留。");
                else if (code == 401 || code == 403)
                    finish(QString("认证未通过（%1），请检查分机号和密码。").arg(code));
                else finish(QString("注册失败，请检查网络和服务（SIP %1，PJ %2）。")
                            .arg(code).arg(acc->status()));
            } else if (state == State::Online && phase == State::Registering) {
                showState(State::Online, "已登录  ·  分机 " + extension.text().trimmed());
            } else if (state == State::Offline) {
                if (phase == State::Unregistering) finish("已退出登录", false);
                else finish("注册已失效，请重新登录。");
            } else if (phase == State::Online) {
                refreshPhone();
#ifdef LABLINK_INTEGRATED
                if (presenceClock.elapsed()>=500) {
                    presenceClock.restart();
                    presence.refresh([this](const QString& number,lablink::Presence state){
                        phone.setPresence(number,state);
                    });
                }
#endif
            } else if (phase != State::Online && elapsed.elapsed() > 15000) {
                finish(phase == State::Unregistering ? "注销超时，未收到服务器确认。" :
                       "登录超时，请检查虚拟机和服务器地址。");
            }
        } catch (const pj::Error&) { finish("通信异常，请重新登录。"); }
    }

    void closeEvent(QCloseEvent* e) override {
        if (phase == State::Online || phase == State::Unregistering) {
            e->ignore();
            closing = true;
            if (phase == State::Online) {
                if (engine.account()->call) phoneAction(&stop);
                else submit();
            }
        } else e->accept();
    }

public:
    LoginWindow() {
        setWindowTitle("LabLink · 分机登录");
        setMinimumWidth(420);
        setStyleSheet(R"(
            QWidget { background:white; color:#122f51; font: 10pt "Microsoft YaHei UI"; }
            QLabel#brand { color:#155bcf; font:bold 24pt "Segoe UI"; }
            QLineEdit { border:1px solid #ccd8ea; border-radius:7px; padding:10px; }
            QLineEdit:focus { border:1px solid #1964dc; }
            QLineEdit:disabled { background:#f3f7fc; color:#516786; }
            QPushButton { background:#1762dc; color:white; padding:12px; border-radius:8px; }
            QPushButton:hover { background:#124eb2; }
            QPushButton:disabled { background:#829ec6; }
        )");
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(36,32,36,28);
        layout->setSpacing(9);
        auto brand = new QLabel("LabLink");
        brand->setObjectName("brand");
        layout->addWidget(brand);
        layout->addWidget(new QLabel("实验室通讯录  /  分机登录"));
        auto field = [&](const QString& label, QLineEdit& edit) {
            layout->addSpacing(9);
            layout->addWidget(new QLabel(label));
            layout->addWidget(&edit);
            connect(&edit, &QLineEdit::returnPressed, &action, &QPushButton::click);
        };
        field("服务器 IPv4", server);
        field("分机号", extension);
        field("分机密码", password);
        password.setEchoMode(QLineEdit::Password);
        password.setPlaceholderText("请输入 SIP 密码");
        password.setFocus();
        status.setWordWrap(true);
        layout->addSpacing(12);
        layout->addWidget(&action);
        layout->addWidget(&status);
#ifdef LABLINK_INTEGRATED
        phone.installEventFilter(this);
#if PJMEDIA_HAS_VIDEO
        connect(phone.dialVideo,&QPushButton::clicked,this,[this]{ phoneAction(phone.dialVideo); });
        connect(phone.video->mic,&QPushButton::clicked,this,[this]{ phoneAction(&mute); });
        connect(phone.video->camera,&QPushButton::clicked,this,[this]{ phoneAction(phone.video->camera); });
        connect(phone.video->speaker,&QPushButton::clicked,this,[this]{ phoneAction(phone.video->speaker); });
        connect(phone.video,&QDialog::finished,this,[this]{ phoneAction(&stop); });
#else
        phone.dialVideo->setEnabled(false);
        phone.dialVideo->setText("未编译视频支持");
#endif
        connect(phone.logout, &QPushButton::clicked, this, &LoginWindow::submit);
        for (auto* button : {&dial, &accept, &mute, &stop})
            connect(button, &QPushButton::clicked, this, [this,button]{ phoneAction(button); });
        callStatus.setTextFormat(Qt::PlainText);
        callStatus.setWordWrap(true);
#else
        auto controls = new QVBoxLayout(&phone);
        controls->setContentsMargins(0, 4, 0, 0);
        number.setPlaceholderText("对方分机号，例如 1002");
        callStatus.setTextFormat(Qt::PlainText);
        callStatus.setWordWrap(true);
        controls->addWidget(&number);
        controls->addWidget(&callStatus);
        for (auto* button : {&dial, &accept, &mute, &stop}) {
            controls->addWidget(button);
            connect(button, &QPushButton::clicked, this, [this,button]{ phoneAction(button); });
            button->setVisible(button == &dial);
        }
        stop.setStyleSheet("background:#bb3444");
        accept.setStyleSheet("background:#11766a");
        connect(&number, &QLineEdit::returnPressed, &dial, &QPushButton::click);
        layout->addWidget(&phone);
        phone.hide();
#endif
        connect(&action, &QPushButton::clicked, this, &LoginWindow::submit);
        connect(&timer, &QTimer::timeout, this, &LoginWindow::tick);
    }
};

#ifdef LABLINK_INTEGRATED
int runLogin(QApplication& app) {
#else
int main(int argc, char** argv) {
    QApplication app(argc, argv);
#endif
    try {
        LoginWindow window;
        window.show();
        return app.exec();
    } catch (const pj::Error& e) {
        QMessageBox::critical(nullptr, "LabLink", "通信引擎启动失败，请检查 UDP 5063 是否被占用。\n"
                              + QString::fromStdString(e.info()));
        return 1;
    }
}
