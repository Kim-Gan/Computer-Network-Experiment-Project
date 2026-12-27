#include "SipEngine.h"
#include "../call/CallMessage.h"
#ifdef LABLINK_INTEGRATED
#include "AccountDialog.h"
#include <QToolTip>
#include <QAction>
#include "ui/main/MainWindow.h"
#include "ui/history/CallDetails.h"
#include <QDir>
#include <QPointer>
#include <utility>
#include <QProcess>
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QStandardPaths>
#include <QUuid>
#include "ui/call/VoiceCallWindow.h"
#include "contacts/PresenceMonitor.h"
#include "ui/video/VideoWindow.h"
#include "ui/video/RemoteVideo.h"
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
    bool passwordChanged = false;
    int accountSession = 0;
    bool offline = false;
    bool networkStopAttempted = false;
    void networkState(bool lost) {
        offline = lost;
        networkStopAttempted = false;
        dial.setEnabled(!lost);
#ifdef LABLINK_INTEGRATED
#if PJMEDIA_HAS_VIDEO
        phone.dialVideo->setEnabled(!lost);
#endif
        phone.syncContactActions();
        for (auto key : {"badge","contactBadge"}) {
            auto badge = phone.findChild<QLabel*>(key);
            badge->setText(lost ? "连接中断 · 正在重连" : "SIP 已连接");
            badge->setStyleSheet(lost ? "background:#ffe3df;color:#a52525;padding:7px;border-radius:8px" : "");
        }
#endif
        if (lost) callStatus.setText("无法联系服务器，正在自动重连…");
        else if (phase == State::Online) callStatus.setText("服务器连接已恢复");
    }
#ifdef LABLINK_INTEGRATED
    MainWindow phone{true};
    QString recordingDir;
    QProcess transcription;
    QString transcriptPath;

    void startTranscription(const QString& folder) {
        if (phase != State::Online || engine.account()->call || transcription.state()!=QProcess::NotRunning) return;
        const auto root = recordingRoot();
        if (folder.isEmpty() || QFileInfo(folder).canonicalPath() != QDir(root).canonicalPath()) {
            QMessageBox::warning(&phone,"离线转写","请选择当前账号下的一次录音。");
            return;
        }
        const auto launcher = QStandardPaths::findExecutable("py");
        const auto python = launcher.isEmpty() ? QStandardPaths::findExecutable("python") : launcher;
        const auto script = QDir(QString::fromUtf8(LABLINK_SCRIPT_DIR)).filePath("transcribe.py");
        if (python.isEmpty() || !QFileInfo::exists(script)) {
            QMessageBox::warning(&phone,"离线转写","请检查 Python 和 scripts/transcribe.py。");
            return;
        }
        transcriptPath = folder + "/transcript.txt";
        phone.transcribing = true;
        QStringList args{"-I",script,folder};
        if (!launcher.isEmpty()) args.prepend("-3");
        transcription.start(python,args);
    }

    void endTranscription(bool success) {
        phone.transcribing = false;
        if (transcriptPath.isEmpty() || phase != State::Online) return;
        QFile result(transcriptPath);
        transcriptPath.clear();
        if (!success || !result.open(QIODevice::ReadOnly)) {
            auto message = QString::fromUtf8(transcription.readAllStandardError()).trimmed();
            QMessageBox::warning(&phone,"转写失败",message.isEmpty() ? "请检查 Python、中文模型和录音文件。" : message.right(400));
            return;
        }
        CallDetails::refreshOpen(&phone,QFileInfo(result).absolutePath());
    }
    QString recordingRoot() const {
        return phone.history.recordingRoot();
    }
    using Consent = lablink::RecordingConsent;
    QPointer<QMessageBox> requestBox;
    void dismissRequest() {
        if (auto *box=requestBox.data()) {
            requestBox.clear();
            box->close();
        }
    }
    QString recordingPeer(const lablink::SipCall& call) const {
        const auto peer=QString::fromStdString(call.peer);
        if (!call.progress.inbound) return peer;
        return QRegularExpression("(?:^|<)sips?:([0-9]+)@").match(peer).captured(1);
    }
    bool signalRecording(lablink::SipCall& call, const QString& verb) {
        const auto number=recordingPeer(call);
        if (offline || !QRegularExpression("^[0-9]+$").match(number).hasMatch()) return false;
        try {
            pj::BuddyConfig cfg;
            cfg.uri=("sip:"+number+"@"+server.text().trimmed()).toStdString();
            cfg.subscribe=false;
            pj::Buddy peer;
            peer.create(*engine.account(),cfg);
            pj::SendInstantMessageParam msg;
            msg.contentType="text/plain";
            msg.content="LabLinkRec/1 "+verb.toStdString()+" "+call.consent.id;
            peer.sendInstantMessage(msg);
            return true;
        } catch (const pj::Error&) { return false; }
    }
    void endConsent(lablink::SipCall& call, QString notice={}, QString verb="stop") {
        call.recording.stop();
        if (!verb.isEmpty() && !call.consent.id.empty() && !call.ended)
            signalRecording(call,verb);
        call.consent.clear();
        dismissRequest();
        if (!notice.isEmpty()) {
            auto* box=new QMessageBox(QMessageBox::Information,"通话录音",notice,QMessageBox::Ok,&phone);
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->show();
            QTimer::singleShot(3500,box,&QWidget::close);
        }
    }
    void toggleRecording() {
        auto* account=engine.account();
        if (!account || !account->call) return;
        auto& call=*account->call;
        auto& c=call.consent;
        if (c.phase!=Consent::Idle) {
            endConsent(call,{},c.phase==Consent::Prompt ? "deny" : "stop");
            return;
        }
        if (!call.connected || call.ended || call.stopping || offline || call.audioError) return;
        if (c.begin(QUuid::createUuid().toString(QUuid::Id128).toStdString(),true,Consent::Clock::now())
            && !signalRecording(call,"ask"))
            endConsent(call,"录音申请发送失败，未开始录音。",{});
    }
    void askConsent(lablink::SipCall& call) {
        auto* box=new QMessageBox(QMessageBox::Question,"通话录音申请",
            "分机 "+recordingPeer(call)+" 申请在对方电脑上录制双方声音（不录视频画面），可能用于转写和生成纪要。"
            "\n15 秒内未同意将取消申请。可在底部通话栏撤销授权。",
            QMessageBox::Yes|QMessageBox::No,&phone);
        requestBox=box;
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->button(QMessageBox::Yes)->setText("同意录音");
        box->button(QMessageBox::No)->setText("拒绝");
        box->setDefaultButton(QMessageBox::No);
        connect(box,&QDialog::finished,this,[this,box,id=call.consent.id](int result){
            if (requestBox!=box) return;
            requestBox.clear();
            auto* acc=engine.account();
            if (!acc || !acc->call) return;
            auto& current=*acc->call;
            auto& c=current.consent;
            if (c.id!=id || c.phase!=Consent::Prompt) return;
            if (result!=QMessageBox::Yes || offline || !current.connected || current.stopping ||
                current.ended || !c.accept(Consent::Clock::now()))
                endConsent(current,{},"deny");
            else if (!signalRecording(current,"allow"))
                endConsent(current,"授权发送失败。",{});
        });
        box->show();
        box->raise();
        box->activateWindow();
    }
    void pollConsent(lablink::SipCall& call) {
        auto& c=call.consent;
        const auto now=Consent::Clock::now();
        auto messages=std::exchange(call.controlMessages,{});
        if (offline || call.ended || call.stopping || !call.connected || call.audioError) {
            if (c.phase!=Consent::Idle) endConsent(call);
            return;
        }
        if (c.expired(now)) {
            const bool asking=c.phase==Consent::Asking;
            endConsent(call,asking ? "对方未在 15 秒内同意，未开始录音。" : "录音授权已超时失效。");
        }
        const auto expected="sip:"+recordingPeer(call)+"@"+server.text().trimmed();
        for (const auto& message:messages) {
            const auto from=QString::fromStdString(message.first).trimmed();
            const auto uri=from.contains('<') ? from.section('<',-1).section('>',0,0) : from;
            const auto address=uri.section(';',0,0);
            if (address!=expected && address!=expected+":5060") continue;
            const auto parts=QString::fromStdString(message.second).trimmed().split(' ');
            if (parts.size()!=3 || parts[0]!="LabLinkRec/1") continue;
            const auto verb=parts[1].toStdString(), id=parts[2].toStdString();
            if (verb=="ask") {
                if (c.begin(id,false,now)) askConsent(call);
                continue;
            }
            if (id!=c.id || c.phase==Consent::Idle) continue;
            if (verb=="stop" || (verb=="deny" && c.phase==Consent::Asking)) {
                endConsent(call,verb=="deny" ? "对方拒绝了录音申请。" : "对方已结束录音授权。",{});
                continue;
            }
            if (c.receive(verb,id,now) && verb=="allow") {
                const auto dir=phone.history.nextSegment();
                try {
                    if (!dir.isEmpty() && !QDir(dir).exists() && QDir().mkpath(dir) &&
                        call.startRecording(dir.toLocal8Bit().toStdString())) {
                        recordingDir=dir;
                        continue;
                    }
                } catch (const pj::Error&) {}
                endConsent(call,"无法录音，请检查音频设备和保存目录权限。");
            }
        }
        if (c.phase==Consent::Recording && !call.recording.active()) endConsent(call);
        if ((c.phase==Consent::Recording || c.phase==Consent::Remote) && now>=c.pulse) {
            c.pulse=now+std::chrono::seconds(3);
            if (!signalRecording(call,c.phase==Consent::Recording ? "active" : "renew"))
                endConsent(call,"录音授权通信中断。",{});
        }
    }

    VoiceCallWindow voice{&phone};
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
    VideoSink localView;
    RemoteVideo remoteView;
    unsigned revision = 0;
    QElapsedTimer frameClock;
    void clearVideo() {
        localView.reset();
        remoteView.reset();
        frameClock.invalidate();
        phone.video->hide();
        phone.video->retryVideo->hide();
        phone.video->remote->clear();
        phone.video->preview->clear();
    }
    void updateVideo(lablink::SipCall& call, const QString& time) {
        call.pollCamera();
        auto* v = phone.video;
        v->findChild<QLabel*>("modeLabel")->setText((call.cameraChanged || call.cameraError) && call.cameraState.unconfirmed() ? "摄像头状态同步中…" : "视频通话");
        if (!frameClock.isValid() || revision != call.mediaRevision) {
            localView.reset();
            remoteView.reset();
            revision = call.mediaRevision;
            v->remote->setText(call.remoteSlot < 0 ? "未协商远端视频，当前可语音通话" : "正在连接视频…");
            v->preview->setText("等待本地画面…");
            v->setWindowTitle("视频通话 · " + voice.displayName() + "  (F11 全屏)");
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
        v->retryVideo->setVisible(remoteView.update(call.remoteSlot,call.cameraState,v->remote));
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

    QString callTime() const {
        if (!duration.isValid()) return {};
        const auto t = duration.elapsed()/1000;
        return QString("%1:%2").arg(t/60,2,10,QChar('0')).arg(t%60,2,10,QChar('0'));
    }

    void refreshPhone() {
        auto& watch = engine.account()->watch;
        if (watch.offline() != offline) networkState(watch.offline());
        auto& call = engine.account()->call;
        if (call && !call->ended && !call->stopping && !networkStopAttempted &&
            watch.graceExpired(lablink::ConnectionWatch::Clock::now())) {
            networkStopAttempted = true;
            try {
                call->stop();
                call->progress.local = lablink::CallProgress::LocalEnd::Network;
            } catch (const pj::Error&) {
                callStatus.setText("无法自动结束，请手动挂断");
            }
        }
        if (call && !call->ended && !call->stopping &&
            call->progress.expired(lablink::CallProgress::Clock::now())) {
            // One attempt per call. A failed hangup must not tear down registration.
            call->progress.deadline.reset();
            try { call->stop(true); }
            catch (const pj::Error& e) {
                callStatus.setText(QString("超时取消失败，请手动挂断（PJ %1）").arg(e.status));
            }
        }
#ifdef LABLINK_INTEGRATED
        if (call) pollConsent(*call); else dismissRequest();
        if (call && call->progress.inbound && !notified) {
            auto match = QRegularExpression("sips?:([0-9]+)@").match(QString::fromStdString(call->peer));
            phone.history.begin(match.captured(1),true,call->video);
        }
        if (call && call->wasConnected) phone.history.answered();
#endif
        if (call && call->ended) {
#if defined(LABLINK_INTEGRATED) && PJMEDIA_HAS_VIDEO
            clearVideo();
#endif
            const QString reason = lablink::callMessage(call->progress,call->code);
            callStatus.setText(reason);
#ifdef LABLINK_INTEGRATED
            const auto& progress = call->progress;
            using End = lablink::CallProgress::LocalEnd;
            // A local timeout can receive 487, just like a manual cancellation.
            phone.history.finish(progress.local == End::Timeout ? 408 : call->code,
                                 call->cancelled,call->rejectedLocally,progress.local == End::Network,
                                 progress.unanswered(call->code));
            if (!progress.inbound && !progress.established &&
                progress.local != lablink::CallProgress::LocalEnd::Cancel && !closing) {
                if (!notified) voice.present(QString::fromStdString(call->peer),call->video,false);
                voice.showFailure(reason,call->code == 404 || call->code == 410);
            } else if (notified && !(call->video && progress.established))
                voice.finishCall(reason,callTime());
            else voice.hide();
#endif
            call.reset();
            if (closing) { submit(); return; }
        }
#ifdef LABLINK_INTEGRATED
        phone.setBusy(bool(call));
        const bool recording = call && call->recording.active();
        phone.record->setEnabled(recording || (call && call->connected && !call->stopping &&
                                              !offline && !call->audioError));
        const auto consent=call ? call->consent.phase : Consent::Idle;
        phone.record->setText(recording ? "● 停止录音" :
            consent==Consent::Asking ? "取消申请" :
            consent==Consent::Prompt ? "拒绝录音" :
            consent==Consent::Granted || consent==Consent::Remote ? "撤销授权" : "开始录音");
        phone.record->setToolTip(consent==Consent::Idle ? "对方同意后开始录制双方声音" : phone.record->text());
        if (call && !notified) {
            notified = true;
            QString peer = QString::fromStdString(call->peer);
            if (call->incoming) {
                auto match = QRegularExpression("sips?:([0-9]+)@").match(peer);
                peer = match.captured(1);
                if (phone.isMinimized()) phone.showNormal();
            }
            callStatus.clear();
            voice.present(peer,call->video,call->incoming);
        }
#endif
        number.setEnabled(!call);
        dial.setVisible(!call);
        accept.setVisible(call && call->incoming);
        stop.setVisible(bool(call));
        mute.setVisible(call && call->connected && !call->stopping);
#ifndef LABLINK_INTEGRATED
        if (call && call->incoming && !notified) {
            notified = true;
            showNormal();
            raise();
            QApplication::alert(this);
        }
#endif
        action.setEnabled(!call);
        if (!call) {
            notified = false;
            duration.invalidate();
            return;
        }
        stop.setEnabled(!call->stopping);
        stop.setText(call->incoming ? "拒接" : call->connected ? "挂断" : "取消呼叫");
        mute.setText(call->muted ? "恢复麦克风" : "静音");
        QString text = call->incoming ? (call->video ? "邀请你进行视频通话" : "邀请你进行语音通话") :
                       call->code == 180 ? "对方正在响铃…" :
                       call->code == 183 ? "呼叫处理中…" :
                       call->code == 200 ? "正在接通…" : "等待对方接听…";
        if (call->connected) {
            if (!duration.isValid()) duration.start();
            text = call->muted ? "通话中 · 已静音" : "通话中";
            if (call->audioError) text += " · 音频设备连接失败";
        }
        if (offline) text = "连接中断 · 正在重连";
        if (call->recording.active()) text += " · 录音中";
#ifdef LABLINK_INTEGRATED
        else if (consent==Consent::Asking) text += " · 等待录音授权";
        else if (consent==Consent::Remote) text += " · 对方录音中";
        else if (consent==Consent::Granted) text += " · 已允许对方录音";
#endif
        else if (call->recordingInterrupted) text += " · 录音已中断";
        if (call->stopping) text = "正在结束";
#ifdef LABLINK_INTEGRATED
        callStatus.setText(voice.displayName()+" · "+text+" "+callTime());
#if PJMEDIA_HAS_VIDEO
        if (call->video && call->connected) {
            voice.hide();
            if (!call->stopping) updateVideo(*call, text + " " + callTime());
            return;
        }
#endif
        voice.sync(call->incoming,call->connected,call->stopping,call->muted,text,callTime());
#else
        callStatus.setText(text+"  "+callTime());
#endif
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
            if (offline && (button == &dial || video)) {
                callStatus.setText("等待服务器重新连接后再拨号");
                return;
            }
            if ((button == &dial || video) && call) {
                callStatus.setText("当前已有通话，请先结束后再拨号");
                return;
            }
            if (button == &dial || video) {
#ifdef LABLINK_INTEGRATED
                auto id = phone.dialTarget();
#else
                auto id = number.text().trimmed();
#endif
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
            const auto message = QString("通话操作失败（PJ %1），请检查音视频设备").arg(e.status);
            callStatus.setText(message);
#ifdef LABLINK_INTEGRATED
            if (!call) phone.history.finish(0,false,false,true);
            if (!call && (button == &dial || button == phone.dialVideo)) {
                voice.present(phone.dialTarget(),button == phone.dialVideo,false);
                voice.showFailure(message,false);
            }
#endif
        }
    }

    void showState(State state, const QString& text, bool error = false) {
        phase = state;
#ifdef LABLINK_INTEGRATED
        if (state != State::Online) {
            CallDetails::closeAll(&phone);
            transcriptPath.clear();
            if (transcription.state() != QProcess::NotRunning) transcription.kill();
            voice.hide();
            notified = false;
        }
#endif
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
        ++accountSession;
        if (auto button=phone.findChild<QPushButton*>("syncMembers")) {
            button->setText("同步成员");
            button->setProperty("syncing",false);
            button->setEnabled(true);
        }
        phone.hide();
        phone.history.finish(0,false,false,true);
#endif
        timer.stop();
        if (offline) networkState(false);
#if defined(LABLINK_INTEGRATED) && PJMEDIA_HAS_VIDEO
        clearVideo();
#endif
        engine.reset();
#ifdef LABLINK_INTEGRATED
        if (passwordChanged) {
            passwordChanged=false;
            password.clear();
            showState(State::Offline,"密码已修改，请使用新密码重新登录。",false);
        } else
#endif
        showState(State::Offline, message, error);
        password.setFocus();
        if (closing) close();
    }

    void submit() {
        try {
            if (phase == State::Online) {
                if (offline) {
                    finish("已在本机退出，服务器注册记录可能暂时保留。",false);
                    return;
                }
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
            auto* acc = engine.account();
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
                acc->checkNetwork();
                refreshPhone();
#ifdef LABLINK_INTEGRATED
                if (passwordChanged && !acc->call) {
                    submit();
                    return;
                }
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
        auto signup=new QPushButton("注册账号");
        signup->setStyleSheet("QPushButton{background:transparent;color:#1959bf;padding:4px;font-size:14px;}"
                              "QPushButton:hover{text-decoration:underline;}");
        signup->setCursor(Qt::PointingHandCursor);
        layout->addWidget(signup,0,Qt::AlignCenter);
        connect(signup,&QPushButton::clicked,this,[this]{
            if (phase!=State::Offline) return;
            const auto host=server.text().trimmed();
            if (QHostAddress(host).protocol()!=QAbstractSocket::IPv4Protocol)
                return showState(State::Offline,"请先填写服务器 IPv4 地址。",true);
            auto result=lablink::accountDialog(this,host,{},false);
            if (!result.number.isEmpty()) {
                extension.setText(result.number);
                password.clear();
                password.setFocus();
                showState(State::Offline,"注册成功 · 分机 "+result.number+"，请输入密码登录。");
            }
        });
        phone.manageAccount=[this](bool profile){
            if (phase!=State::Online || !engine.account() || engine.account()->call) return;
            auto button=phone.findChild<QPushButton*>("syncMembers");
            if (!button || button->property("syncing").toBool()) return;
            const auto host=server.text().trimmed(), self=extension.text().trimmed();
            const int session=accountSession;
            auto complete=[this,host,self,button,session](QString error,bool profileSaved){
                if (session!=accountSession || phase!=State::Online || !engine.account()) return;
                button->setProperty("syncing",false);
                button->setEnabled(!engine.account()->call);
                if (error.isEmpty()) {
                    phone.reloadDirectory({host,self});
                    presence.start(*engine.account(),host,self,phone.contactNumbers());
                }
                button->setText(error.isEmpty()?(profileSaved?"资料已保存":"已同步"):"同步失败");
                button->setToolTip(error);
                if (!error.isEmpty()) QToolTip::showText(button->mapToGlobal(button->rect().bottomLeft()),error,button);
                const int revision=button->property("revision").toInt()+1;
                button->setProperty("revision",revision);
                QTimer::singleShot(2500,button,[button,revision]{
                    if (button->property("revision").toInt()==revision && !button->property("syncing").toBool()) {
                        button->setText("同步成员");
                        button->setToolTip({});
                    }
                });
            };
            if (!profile) {
                button->setText("同步中…");
                button->setProperty("syncing",true);
                button->setEnabled(false);
                lablink::requestAccount(&phone,host,{{"op","members"}},
                    [this,session,host,complete](QJsonObject reply,QString error){
                        if (session!=accountSession || phase!=State::Online) return;
                        if (error.isEmpty() && !lablink::saveMembers(host,reply["members"].toArray()))
                            error="无法更新本地通讯录，请检查数据库。";
                        complete(error,false);
                    });
                return;
            }
            auto result=lablink::accountDialog(&phone,host,self,true);
            if (result.number!=self || session!=accountSession || phase!=State::Online || !engine.account()) return;
            if (result.changedPassword) {
                passwordChanged=true;
                if (!engine.account()->call) submit();
                return;
            }
            complete(result.cached?QString():QString("资料已保存，请重新同步本地通讯录。"),true);
        };
        phone.installEventFilter(this);
        connect(voice.primary(), &QPushButton::clicked, this, [this] {
            if (phase != State::Online) return;
            auto& call = engine.account()->call;
            if (offline && voice.isFinished()) {
                callStatus.setText("等待服务器重新连接后再拨号");
                return;
            }
            if (voice.isFinished()) {
                if (call) return;
                voice.hide();
                number.setText(voice.lastTarget());
                if (voice.primary()->property("editNumber").toBool()) {
                    phone.showDialer();
                    phone.showNormal();
                    phone.raise();
                    phone.activateWindow();
                    number.setFocus();
                    number.selectAll();
                } else {
                    phoneAction(voice.wasVideo() ? phone.dialVideo : &dial);
                }
                return;
            }
            if (call && !call->stopping && !call->ended)
                phoneAction(call->incoming ? &accept : &mute);
        });
        connect(voice.hangup(), &QPushButton::clicked, this, [this]{
            if (voice.isFinished()) voice.hide();
            else phoneAction(&stop);
        });
        connect(phone.returnToCall,&QPushButton::clicked,this,[this]{
            QWidget* target = &voice;
            if (phone.video->isVisible()) target = phone.video;
            if (target->isMinimized()) target->showNormal();
            target->raise();
            target->activateWindow();
        });
#if PJMEDIA_HAS_VIDEO
        connect(phone.dialVideo,&QPushButton::clicked,this,[this]{ phoneAction(phone.dialVideo); });
        connect(phone.video->mic,&QPushButton::clicked,this,[this]{ phoneAction(&mute); });
        connect(phone.video->retryVideo,&QPushButton::clicked,this,[this]{
            auto* acc = engine.account();
            if (!acc || !acc->call || !acc->call->connected || acc->call->stopping ||
                acc->call->cameraState.peerOff) return;
            remoteView.retry();
            acc->call->cameraState.requestFrame();
            phone.video->retryVideo->hide();
            phone.video->remote->setText("正在恢复视频…");
        });
        connect(phone.video->camera,&QPushButton::clicked,this,[this]{ phoneAction(phone.video->camera); });
        connect(phone.video->speaker,&QPushButton::clicked,this,[this]{ phoneAction(phone.video->speaker); });
        connect(phone.video,&QDialog::finished,this,[this]{ phoneAction(&stop); });
#else
        phone.dialVideo->setEnabled(false);
        phone.dialVideo->setText("未编译视频支持");
#endif
        phone.transcribeFolder = [this](const QString& folder){ startTranscription(folder); };
        connect(&transcription,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status){
            endTranscription(code == 0 && status == QProcess::NormalExit);
        });
        connect(&transcription,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
            if (error == QProcess::FailedToStart) endTranscription(false);
        });
        connect(phone.record,&QPushButton::clicked,this,&LoginWindow::toggleRecording);
        connect(phone.logout,&QAction::triggered,this,[this]{
            if (phase==State::Online && engine.account() && !engine.account()->call) submit();
        });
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
