#pragma once
#include <QTimer>
#include <QElapsedTimer>
#include "common/CallMode.h"

class MockCall : public QObject {
    Q_OBJECT
public:
    enum State { Idle, Dialing, Ringing, Connected };
    enum Result { Answer, Reject, Timeout };
    State state = Idle;
    bool video = false, cancelled = false;
    Result response = Answer;
    QString number;
    int id = 0;
    QElapsedTimer duration;
    lablink::ModeSwitch modeSwitch;

    void requestSwitch(lablink::SwitchResult response) {
        using namespace lablink;
        if (state!=Connected || modeSwitch.active()) return;
        auto request = modeSwitch.begin(id,video ? CallMode::Audio : CallMode::Video);
        emit modeChanged("正在切换…");
        auto complete = [this,request](SwitchResult result){
            if (state!=Connected || !modeSwitch.finish(id,request)) return;
            switch (result) {
            case SwitchResult::Accepted:
                video = request.target==CallMode::Video;
                emit modeChanged({});
                break;
            case SwitchResult::Rejected: emit modeChanged("对方拒绝切换"); break;
            case SwitchResult::Timeout: emit modeChanged("切换超时"); break;
            case SwitchResult::CameraUnavailable: emit modeChanged("摄像头不可用"); break;
            }
        };
        QTimer::singleShot(2000,this,[complete]{ complete(SwitchResult::Timeout); });
        if (response!=SwitchResult::Timeout)
            QTimer::singleShot(600,this,[complete,response]{ complete(response); });
    }

    void dial(QString target, bool camera, Result result) {
        if (state != Idle) return;
        number = target;
        response = result;
        video = camera;
        int token = ++id;
        transition(Dialing, "正在拨号");
        QTimer::singleShot(600, this, [this, token] {
            if (token == id && state == Dialing) transition(Ringing, "等待对方接听");
        });
        QTimer::singleShot(result == Timeout ? 5000 : 1800, this, [this, token, result] {
            if (token != id || state != Ringing) return;
            if (result == Answer) {
                duration.start();
                transition(Connected, "已接通");
            }
            else end(result == Reject ? "对方拒接" : "无人接听");
        });
    }
    void end(QString reason = {}) {
        if (state == Idle) return;
        modeSwitch.cancel();
        duration.invalidate();
        cancelled = reason.isEmpty() && state!=Connected;
        transition(Idle, reason.isEmpty() ? (state == Connected ? "通话结束" : "已取消") : reason);
    }
signals:
    void modeChanged(QString message);
    void changed(QString status);
private:
    void transition(State next, QString status) {
        state = next;
        emit changed(status);
    }
};
