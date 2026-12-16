#include "ui/main/MainWindow.h"
#include "ui/video/VideoWindow.h"
#include <QtWidgets>
int runChecks(MainWindow &w) {
    auto wait = [&](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms,&loop,&QEventLoop::quit);
        loop.exec();
    };
    w.audio->click();
    if (w.call.state != MockCall::Idle) return 1;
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
