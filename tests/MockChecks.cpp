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
