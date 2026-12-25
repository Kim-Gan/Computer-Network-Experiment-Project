#include "ui/main/MainWindow.h"
#include "ui/video/VideoWindow.h"
#include <QtWidgets>
#include <map>
#include "ui/call/VoiceCallWindow.h"
#include "ui/call/CallMessage.h"

#include "ConnectionWatch.h"

static int checkNetwork() {
    using Watch = lablink::ConnectionWatch;
    using Action = Watch::Action;
    using namespace std::chrono_literals;
    Watch watch;
    auto t = Watch::Clock::now();
    watch.online(t);
    if (watch.poll(t+4s)!=Action::None || watch.poll(t+5s)!=Action::Probe) return 51;
    auto old = watch.probeId();
    watch.poll(t+10s);
    watch.response(old,t+11s); // late reply from the first probe
    if (watch.poll(t+15s)!=Action::Probe || watch.offline()) return 52;
    if (watch.poll(t+20s)!=Action::Register || !watch.offline()) return 53;
    if (watch.poll(t+23s)!=Action::None || watch.graceExpired(t+34s)) return 54;
    watch.failed(t+24s);
    if (watch.poll(t+24s)!=Action::Probe || watch.poll(t+29s)!=Action::Register) return 55;
    if (!watch.graceExpired(t+35s)) return 56;
    watch.online(t+36s);
    if (watch.offline() || watch.graceExpired(t+70s)) return 57;
    for (int i=1; i<=6; ++i) {
        auto now = t + 36s + i*5s;
        if (watch.poll(now)!=Action::Probe || watch.offline()) return 58;
        watch.response(watch.probeId(), now);
    }
    return 0;
}

static int checkCallOutcomes() {
    using Progress = lablink::CallProgress;
    using End = Progress::LocalEnd;
    using namespace std::chrono_literals;
    Progress p;
    const auto start = Progress::Clock::now();
    if (p.expired(start+60s)) return 40;
    p.startDial(start);
    if (p.expired(start+29999ms) || !p.expired(start+30s)) return 41;
    p.local = End::Timeout;
    if (p.expired(start+31s) || !callMessage(p,487).contains("30 秒")) return 42;
    p.local = End::Cancel;
    if (callMessage(p,487) != "已取消呼叫") return 43;
    p = {};
    p.inbound = true;
    if (p.expired(start+60s) || callMessage(p,487) != "对方已取消呼叫") return 44;
    p.local = End::Decline;
    if (callMessage(p,603) != "已拒接来电") return 45;
    p = {};
    for (const auto& test : std::map<int,QString>{{404,"分机"},{408,"超时"},{480,"暂时不可用"},
            {486,"忙线或已拒接"},{488,"协商失败"},{600,"忙线"},{603,"已拒绝"},{599,"599"}}) {
        if (!callMessage(p,test.first).contains(test.second)) return 46;
    }
    p.startDial(start);
    p.confirm();
    if (p.expired(start+31s) || callMessage(p,200) != "通话已结束") return 47;
    return 0;
}

int runChecks(MainWindow &w) {
    if (int error = checkNetwork()) return error;
    if (int error = checkCallOutcomes()) return error;
    auto wait = [&](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms,&loop,&QEventLoop::quit);
        loop.exec();
    };
    VoiceCallWindow popup(&w);
    int stops = 0;
    QObject::connect(popup.hangup(),&QPushButton::clicked,[&]{ ++stops; });
    popup.present("1002",true,true);
    if (popup.displayName() != "林晓" || popup.primary()->text() != "接听视频") return 31;
    popup.close();
    popup.hide();
    popup.present("9999",false,true);
    if (popup.displayName() != "9999" || popup.primary()->text() != "接听语音") return 32;
    popup.primary()->click();
    popup.sync(false,true,false,false,"通话中","00:10");
    if (!popup.isVisible() || popup.primary()->text() != "静音" || popup.isModal()) return 33;
    popup.sync(false,true,false,true,"已静音","00:11");
    if (popup.primary()->text() != "恢复麦克风") return 34;
    popup.close();
    popup.finishCall("通话已结束","00:12");
    popup.present("1002",false,false);
    wait(1750);
    if (!popup.isVisible() || popup.hangup()->text() != "取消呼叫" || stops != 2) return 35;
    popup.showFailure("对方已拒绝",false);
    if (popup.findChild<QLabel*>("invite")->text() != "对方已拒绝" ||
        popup.primary()->text() != "重新拨号" || popup.hangup()->text() != "关闭") return 37;
    wait(2250);
    if (!popup.isVisible() || stops != 2 || popup.lastTarget() != "1002") return 36;
    popup.close();
    popup.present("1999",true,false);
    popup.showFailure("未找到分机，请检查号码",true);
    if (!popup.wasVideo() || popup.primary()->text() != "修改号码") return 38;
    popup.close();
    if (popup.isVisible() || stops != 2) return 39;
    w.audio->click();
    if (w.call.state != MockCall::Idle) return 1;
    auto list = w.findChild<QListWidget *>("members"); if (!list || list->count()<2) return 14;
    auto search = w.findChild<QFrame *>("side")->findChild<QLineEdit *>();
    search->setText("1002");
    if (list->item(0)->isHidden() || !list->item(1)->isHidden()) return 9;
    list->itemClicked(list->item(0));
    if (w.number->text() != "1002") return 10;
    search->clear();
    w.grab().save("preview.png");
    w.number->setText("1001");
    w.audio->click();
    if (w.call.state != MockCall::Idle) return 11;
    w.number->setText("1002");
    w.dialVideo->click();
    w.cancel->click();
    w.audio->click();
    wait(950);
    if (w.call.state != MockCall::Ringing) return 2;
    wait(1300);
    if (w.call.state != MockCall::Connected || w.video->isVisible()) return 3;
    w.cancel->click();
    w.dialVideo->click();
    wait(2250);
    if (!w.video->isVisible()) return 4;
    w.video->grab().save("video-preview.png");
    for (auto id : {"micButton","speakerButton"}) {
        auto control = w.video->findChild<QPushButton *>(id);
        if (!control || control->icon().isNull()) return 12;
        control->click();
        if (!control->isChecked()) return 13;
    }
    w.video->camera->click();
    if (w.video->camera->isChecked()) return 5;
    w.video->close();
    if (!w.audio->isEnabled()) return 6;
    w.result->setCurrentIndex(1);
    w.audio->click();
    wait(2250);
    if (!w.status->text().contains("拒接")) return 7;
    w.result->setCurrentIndex(2);
    w.dialVideo->click();
    wait(5600);
    return w.status->text().contains("无人接听") && w.audio->isEnabled() ? 0 : 8;
}
