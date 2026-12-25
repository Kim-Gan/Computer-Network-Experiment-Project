#pragma once
#include <QTimer>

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
            if (result == Answer) transition(Connected, "已接通");
            else end(result == Reject ? "对方拒接" : "无人接听");
        });
    }
    void end(QString reason = {}) {
        if (state == Idle) return;
        cancelled = reason.isEmpty() && state!=Connected;
        transition(Idle, reason.isEmpty() ? (state == Connected ? "通话结束" : "已取消") : reason);
    }
signals:
    void changed(QString status);
private:
    void transition(State next, QString status) {
        state = next;
        emit changed(status);
    }
};
