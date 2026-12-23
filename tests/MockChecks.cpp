#include "ui/main/MainWindow.h"
#include "ui/video/VideoWindow.h"
#include <QtWidgets>
bool checkContactPersistence() {
    using namespace lablink;
    QTemporaryDir dir;
    if (!dir.isValid()) return false;
    const auto path = dir.filePath("contacts.sqlite3");
    const AccountKey key{"mock","1001"};
    QString error;
    {
        DatabaseManager db;
        ContactRepository repo;
        if (!db.open(error,path)) return false;
        repo.load(key,error);
        if (!error.isEmpty() || !repo.setFavorite("1002",true,error)) return false;
    }
    DatabaseManager db;
    ContactRepository repo;
    if (!db.open(error,path)) return false;
    const auto rows = repo.load(key,error);
    return error.isEmpty() && !rows.isEmpty() && rows.first().number=="1002"
        && rows.first().favorite;
}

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
    auto group = w.findChild<QComboBox*>("groupFilter");
    auto only = w.findChild<QCheckBox*>("favoritesOnly");
    auto star = w.findChild<QPushButton*>("favoriteButton");
    if (!group || !only || !star || group->count()!=4) return 21;
    group->setCurrentIndex(1);
    if (!list->item(1)->isHidden() || list->item(2)->isHidden()) return 22;
    search->setText(" 林 ");
    if (list->item(0)->isHidden() || !list->item(2)->isHidden()) return 23;
    star->click();
    search->clear();
    only->setChecked(true);
    if (list->item(0)->isHidden() || !list->item(2)->isHidden()) return 24;
    w.setIdentity("1003","mock");
    only->setChecked(true);
    if (!list->item(0)->isHidden()) return 25;
    w.setIdentity("1001","other");
    only->setChecked(true);
    if (!list->item(0)->isHidden()) return 26;
    w.setIdentity("1001","mock");
    only->setChecked(true);
    if (list->item(0)->isHidden()) return 27;
    list->itemClicked(list->item(0));
    star->click();
    if (!list->item(0)->isHidden()) return 28;
    only->setChecked(false);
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
    for (auto id : {"micButton","camera","hangButton"}) {
        auto control = w.video->findChild<QPushButton *>(id);
        if (!control || control->icon().isNull()) return 12;
    }
    w.video->mic->click();
    if (!w.video->mic->isChecked()) return 13;
    auto full = w.video->findChild<QPushButton*>("fullButton");
    auto shortcut = w.video->findChild<QShortcut*>();
    if (!full || !shortcut || shortcut->key()!=QKeySequence(Qt::Key_F11)) return 30;
    full->click();
    if (!w.video->isFullScreen()) return 31;
    shortcut->activated();
    if (w.video->isFullScreen()) return 32;
    w.video->camera->click();
    if (w.video->camera->isChecked()) return 5;
    w.video->findChild<QPushButton*>("hangButton")->click();
    if (!w.audio->isEnabled()) return 6;
    {
        VideoWindow live(&w,true);
        live.remote->setText("等待对方画面…");
        live.preview->setText("等待本地画面…");
        live.camera->setChecked(true);
        live.findChild<QLabel*>("duration")->setText("通话中 00:00");
        live.show();
        QApplication::processEvents();
        live.grab().save("video-live-preview.png");
        live.resize(560,400);
        QApplication::processEvents();
        const QRect inset(live.preview->mapTo(live.remote->parentWidget(),QPoint()),live.preview->size());
        if (!live.remote->geometry().contains(inset) || live.mic->geometry().intersects(live.camera->geometry()))
            return 33;
        live.findChild<QPushButton*>("fullButton")->click();
        if (!live.isFullScreen()) return 34;
        live.close();
    }
    w.result->setCurrentIndex(1);
    w.audio->click();
    wait(2250);
    if (!w.status->text().contains("拒接")) return 7;
    w.result->setCurrentIndex(2);
    w.dialVideo->click();
    wait(5600);
    if (!w.status->text().contains("无人接听") || !w.audio->isEnabled()) return 8;
    QString error;
    auto rows = w.history.records(error);
    if (!error.isEmpty() || rows.size()!=5 || rows[0].result!="timeout" ||
        rows[1].result!="rejected" || rows[2].result!="answered" || rows[2].type!="video" ||
        rows[3].result!="answered" || rows[4].result!="cancelled") return 40;
    w.history.begin("1003",true,false);
    w.history.finish(603,false,true);
    w.history.begin("1004",true,true);
    w.history.finish(487);
    w.history.finish(487);
    w.findChild<QToolButton*>("recentNav")->click();
    auto dialog = w.findChild<QDialog*>("historyDialog");
    auto table = dialog->findChild<QTableWidget*>("historyTable");
    auto redial = dialog->findChild<QPushButton*>("redial");
    auto filter = dialog->findChild<QComboBox*>("historyFilter");
    auto query = dialog->findChild<QLineEdit*>("historySearch");
    if (!dialog->isVisible() || table->rowCount()!=7) return 41;
    dialog->grab().save("history-preview.png");
    filter->setCurrentIndex(1);
    int missed = -1;
    for (int i=0;i<table->rowCount();++i) {
        if (table->isRowHidden(i)) continue;
        if (missed!=-1 || !table->item(i,0)->text().contains("1004")) return 42;
        missed = i;
    }
    if (missed<0) return 43;
    table->selectRow(missed);
    query->setText("1002");
    if (redial->isEnabled()) return 44;
    query->setText("周宁");
    table->selectRow(missed);
    redial->click();
    if (dialog->isVisible() || w.call.state!=MockCall::Dialing || !w.call.video ||
        w.call.number!="1004") return 45;
    w.cancel->click();
    w.setIdentity("1003","mock");
    w.findChild<QToolButton*>("recentNav")->click();
    if (table->rowCount()!=0 || redial->isEnabled()) return 46;
    w.hide();
    if (dialog->isVisible()) return 47;
    w.show();
    w.history.begin("1005",false,false);
    w.history.finish(486);
    w.history.begin("1006",false,true);
    w.history.finish(503);
    w.findChild<QToolButton*>("recentNav")->click();
    filter->setCurrentIndex(3);
    query->setText("1005");
    for (int i=0;i<table->rowCount();++i) {
        const auto outcome = table->item(i,3)->data(Qt::UserRole).toString();
        if (table->isRowHidden(i)) {
            if (outcome!="failed") return 48;
        } else {
            if (outcome!="busy" || table->item(i,3)->text()!="对方忙线") return 49;
            table->selectRow(i);
        }
    }
    redial->click();
    if (w.call.state!=MockCall::Dialing || w.call.video || w.call.number!="1005") return 50;
    w.cancel->click();
    return 0;
}
