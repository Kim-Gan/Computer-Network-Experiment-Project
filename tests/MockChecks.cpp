#include "ui/main/MainWindow.h"
#include "ui/login/AccountDialog.h"
#include "ui/history/CallDetails.h"
#include "ui/history/TranscriptView.h"
#include "core/CameraState.h"
#include "ui/video/VideoWindow.h"
#include "media/DeviceManager.h"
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
    if (p.unanswered(480) || p.unanswered(408)) return 90;
    p.rang = true;
    if (callMessage(p,480)!="无人接听" || p.unanswered(486) || p.unanswered(603)) return 91;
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
        const QByteArray pixels(64*64*3,'x');
        QJsonObject profile{{"number","1002"},{"name","林同学"},{"group","多媒体组"},
                            {"avatar",QString::fromLatin1(pixels.toBase64())}};
        if (!saveMembers(key.server,QJsonArray{profile})) return false;
        const auto updated=repo.load(key,error);
        if (updated.isEmpty() || updated.first().name!="林同学" || !updated.first().favorite ||
            updated.first().group!="多媒体组") return false;
        QSqlQuery photo(DatabaseManager::connection());
        if (!photo.exec("SELECT pixels FROM member_photos WHERE server='mock' AND number='1002'") ||
            !photo.next() || photo.value(0).toByteArray()!=pixels) return false;
        photo.finish();
        DevicePreferences prefs{"mic","speaker","camera"};
        if (!prefs.save(key,error)) return false;
    }
    DatabaseManager db;
    ContactRepository repo;
    if (!db.open(error,path)) return false;
    const auto rows = repo.load(key,error);
    DevicePreferences prefs;
    if (!error.isEmpty() || !prefs.load(key,error) || prefs.mic!="mic" ||
        prefs.speaker!="speaker" || prefs.camera!="camera") return false;
    if (!prefs.load({"other","1001"},error) || prefs.mic!=automaticDevice) return false;
    if (!prefs.load({"mock","1002"},error) || prefs.camera!=automaticDevice) return false;
    prefs.mic = QStringLiteral("");
    if (!prefs.save(key,error) || !prefs.load(key,error) || !prefs.mic.isEmpty() ||
        prefs.camera!=automaticDevice) return false;
    return error.isEmpty() && !rows.isEmpty() && rows.first().number=="1002"
        && rows.first().favorite;
}

static bool checkSegments(MainWindow& phone) {
    using namespace lablink;
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto root = QDir::temp().filePath("LabLink-" + id);
    if (!QDir().mkdir(root)) return false;
    struct Cleanup {
        QString root;
        QStringList folders;
        ~Cleanup() {
            for (auto& folder : folders) {
                QFile::remove(folder+"/transcript.txt");
                QFile::remove(folder+"/speech-spans.json");
                QDir().rmdir(folder);
            }
            QDir().rmdir(root);
        }
    } cleanup{root,{}};
    for (int i=0;i<2;++i) {
        auto folder = root + "/" + segmentName(id);
        if (!QDir().mkdir(folder)) return false;
        cleanup.folders.append(folder);
        QFile text(folder+"/transcript.txt");
        if (!text.open(QIODevice::WriteOnly) || text.write(folder.toUtf8())<0) return false;
    }
    auto paths = segments(root,id);
    if (paths.size()!=2 || !segments(root,QUuid::createUuid().toString(QUuid::WithoutBraces)).isEmpty()
        || recordingRoot({"test","1001"})==recordingRoot({"test","1002"})
        || recordingRoot({"test","1001"})==recordingRoot({"other","1001"})) return false;
    auto view = new CallDetails(&phone,"1002","test",paths,"1002");
    view->show();
    auto selector = view->findChild<QComboBox*>("recordingSegments");
    auto transcript = view->findChild<QTextBrowser*>("segmentText");
    if (!selector || !transcript || transcript->toPlainText()!=paths.first()) return false;
    selector->setCurrentIndex(1);
    if (transcript->toPlainText()!=paths.last()) return false;
    auto copy=view->findChild<QPushButton*>("copyTranscript");
    auto save=view->findChild<QPushButton*>("exportTranscript");
    auto notes=view->findChild<QPushButton*>("exportNotes");
    if (!copy || !save || !notes || notes->isEnabled()) return false;
    QFile text(paths.last()+"/transcript.txt");
    if (!text.open(QIODevice::WriteOnly)) return false;
    text.write("[00:07.270] 对方：测试 <文字>\n[00:08.019] 我：收到\n");
    text.close();
    if (!CallDetails::refreshOpen(&phone,paths.last())) return false;
    const auto body=transcript->toPlainText();
    const auto name=phone.contactNameFor("1002");
    if (!body.contains(name.isEmpty() ? QString("分机 1002") : name) ||
        !body.contains("00:07") || body.contains(".270") || !body.contains("我") ||
        !copy->isEnabled() || !save->isEnabled()) return false;
    auto cursor=transcript->document()->find("测试 <文字>");
    if (cursor.isNull() || cursor.charFormat().anchorHref()!="seek:7270" ||
        QUrl(cursor.charFormat().anchorHref()).path()!="7270") return false;
    auto timed=dynamic_cast<TranscriptView*>(transcript);
    if (!timed) return false;
    auto highlighted=[timed](qint64 ms){
        timed->highlightAt(ms);
        const auto ranges=timed->extraSelections();
        return ranges.isEmpty() ? QString() : ranges.first().cursor.selectedText();
    };
    if (!highlighted(7269).isEmpty() || !highlighted(7270).contains("测试 <文字>") ||
        !highlighted(8019).contains("收到") || !highlighted(8018).contains("00:07") ||
        !highlighted(-1).isEmpty() || timed->toPlainText()!=body) return false;
    QFile spans(paths.last()+"/speech-spans.json");
    if (!text.open(QIODevice::ReadOnly) || !spans.open(QIODevice::WriteOnly)) return false;
    const auto hash=QCryptographicHash::hash(text.readAll(),QCryptographicHash::Sha256).toHex();
    text.close();
    spans.write(QByteArray(R"({"transcriptHash":")")+hash+
        R"(","spans":{"我":[[8019,8500]],"对方":[[7270,7500],[7900,9000],[10500,11000]]}})");
    spans.close();
    if (!CallDetails::refreshOpen(&phone,paths.last())) return false;
    if (!highlighted(7600).contains("测试 <文字>") || !highlighted(9700).isEmpty() ||
        !highlighted(10500).contains("测试 <文字>")) return false;
    highlighted(8019);
    if (timed->extraSelections().size()!=2 || !highlighted(8500).contains("测试 <文字>") ||
        timed->extraSelections().size()!=1 || !highlighted(9000).isEmpty()) return false;
    timed->highlightAt(8200);
    if (timed->extraSelections().size()!=2) return false;
    if (!text.open(QIODevice::WriteOnly|QIODevice::Truncate)) return false;
    text.close();
    CallDetails::refreshOpen(&phone,paths.last());
    if (copy->isEnabled() || save->isEnabled() || !timed->extraSelections().isEmpty()) return false;
    selector->setCurrentIndex(0);
    const bool ok = transcript->toPlainText()==paths.first() && save->isEnabled();
    view->close();
    const QDir first(paths.first());
    for (const auto& file:QStringList{"summary.json","mixed.wav","keep.txt"}) {
        QFile extra(first.filePath(file));
        if (!extra.open(QIODevice::WriteOnly)) return false;
    }
    if (removeRecordingFiles(root+"/other",first,true) ||
        !removeRecordingFiles(root,first,false) || first.exists("transcript.txt") ||
        first.exists("summary.json") || !first.exists("mixed.wav") ||
        !removeRecordingFiles(root,first,true) || first.exists("mixed.wav") ||
        !first.exists("keep.txt") || !QFile::exists(paths.last()+"/transcript.txt")) return false;
    QFile::remove(first.filePath("keep.txt"));
    return ok;
}

static bool checkCameraMessages() {
    lablink::CameraState sender, receiver;
    const auto now = std::chrono::steady_clock::now();
    sender.publish(false);
    const auto off = sender.next(now);
    if (off.empty() || !sender.next(now).empty()) return false;
    receiver.receive(sender.next(now + std::chrono::seconds(1)));
    const auto lostAck = receiver.next();
    if (!receiver.peerOff || lostAck.empty() || !sender.unconfirmed()) return false;
    receiver.receive(off);
    sender.receive(receiver.next());
    if (!sender.confirmed()) return false;
    sender.publish(true);
    sender.receive(lostAck);
    if (sender.confirmed()) return false;
    receiver.receive(sender.next());
    receiver.receive(off);
    receiver.receive("LabLink-Camera/1 2 off");
    receiver.receive("LabLink-Camera/1 4294967296 off");
    receiver.receive("LabLink-Camera/1 3 off extra");
    sender.receive(receiver.next());
    return sender.confirmed() && !receiver.peerOff;
}

int runChecks(MainWindow &w) {
    if (!checkCameraMessages()) return 101;
    for (auto* button : w.findChildren<QPushButton*>())
        if (button->text()=="我的录音" || button->text()=="离线转写") return 87;
    if (!checkSegments(w)) return 86;
    if (int error = checkNetwork()) return error;
    if (int error = checkCallOutcomes()) return error;

    using namespace lablink;
    if (recommendDevice(DeviceKind::Camera,{{2,"ASUS IR camera",{}},{7,"ASUS FHD webcam",{}}}).id!=7 ||
        recommendDevice(DeviceKind::Camera,{{4,"Integrated IR Camera",{}},{3,"Integrated Camera",{}},
            {1,"OBS Virtual Camera",{}}}).id!=3 ||
        recommendDevice(DeviceKind::Camera,{{3,"红外摄像头",{}},{6,"USB 摄像头",{}}}).id!=6 ||
        recommendDevice(DeviceKind::Microphone,{{1,"立体声混音 (Realtek)",{}},{9,"麦克风阵列 (Realtek)",{}}}).id!=9 ||
        recommendDevice(DeviceKind::Microphone,{{3,"Stereo Mix",{}},{8,"Microphone Array (Intel SST)",{}}}).id!=8 ||
        recommendDevice(DeviceKind::Speaker,{{2,"Speakers",{}}}).id!=-2 ||
        recommendDevice(DeviceKind::Camera,{}).id!=-1 ||
        recommendDevice(DeviceKind::Camera,{{4,"IR Camera",{}}}).id!=-1) return 66;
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
    auto nav = w.findChild<QToolButton*>("settingsNav");
    {
        MainWindow live(true);
        live.setIdentity("1001","mock");
        live.show();
        live.grab().save("live-empty.png");
        live.findChild<QListWidget*>("members")->setCurrentRow(0);
        wait(30);
        auto value = live.findChild<QLabel*>("detailNumber");
        if (value->width()<value->sizeHint().width()) return 108;
        live.grab().save("live-contact.png");
        live.showDialer();
        live.grab().save("live-dial.png");
        live.findChild<QToolButton*>("recentNav")->click();
        live.setBusy(true);
        live.answer->show();
        live.cancel->show();
        if (!live.answer->isVisible() || !live.cancel->isVisible() || !live.status->isVisible()) return 74;
        live.findChild<QToolButton*>("settingsNav")->click();
        live.mute->show();
        if (!live.mute->isVisible() || !live.cancel->isVisible() ||
            live.findChild<QPushButton*>("micTest")->isEnabled()) return 75;
        if (!live.returnToCall->isVisible()) return 81;
        live.setBusy(false);
        if (live.returnToCall->isVisible()) return 82;
    }
    nav->click();
    auto settings = w.findChild<QWidget*>("devicePage");
    auto mic = settings->findChild<QComboBox*>("micDevice");
    auto preview = settings->findChild<QPushButton*>("cameraTest");
    auto meter = settings->findChild<QProgressBar*>();
    if (mic->currentData()!=automaticDevice || mic->currentData(Qt::UserRole+1).toInt()!=0) return 67;
    w.grab().save("devices-preview.png");
    mic->setCurrentIndex(2);
    settings->findChild<QPushButton*>("micTest")->click();
    wait(180);
    if (meter->value()<=0) return 60;
    preview->click();
    if (meter->value()!=0 || preview->text()!="停止预览") return 61;
    settings->findChild<QPushButton*>("saveDevices")->click();
    if (!settings->isVisible() || settings->isWindow() || !nav->isChecked()) return 62;
    nav->click();
    if (mic->currentData()!="mock-mic" || preview->text()!="开启预览") return 63;
    mic->setCurrentIndex(0);
    settings->findChild<QPushButton*>("cancelDevice")->click();
    nav->click();
    if (mic->currentData()!="mock-mic") return 64;
    preview->click();
    w.setBusy(true);
    if (!settings->isVisible() || preview->isEnabled() || mic->isEnabled()) return 65;
    w.setBusy(false);
    DevicePreferences missing;
    missing.mic="absent/mic";
    QString deviceError;
    if (!missing.save({"mock","1001"},deviceError)) return 68;
    w.setIdentity("1001","mock");
    nav->click();
    if (mic->currentData()!=missing.mic || mic->currentData(Qt::UserRole+1).toInt()!=0) return 69;
    settings->findChild<QComboBox*>("speakerDevice")->setCurrentIndex(1);
    settings->findChild<QPushButton*>("saveDevices")->click();
    if (!missing.load({"mock","1001"},deviceError) || missing.mic!="absent/mic" ||
        !missing.speaker.isEmpty()) return 70;
    auto contacts = w.findChild<QToolButton*>("contactsNav");
    auto recent = w.findChild<QToolButton*>("recentNav");
    contacts->click();
    w.audio->click();
    if (w.call.state != MockCall::Idle) return 1;
    auto list = w.findChild<QListWidget *>("members"); if (!list || list->count()<2) return 14;
    auto search = w.findChild<QFrame *>("side")->findChild<QLineEdit *>();
    auto detail = w.findChild<QLabel*>("detailNumber");
    auto voiceCall = w.findChild<QPushButton*>("contactVoice");
    auto videoCall = w.findChild<QPushButton*>("contactVideo");
    auto manual = w.findChild<QToolButton*>("dialNav");
    if (!w.findChild<QLabel*>("contactHint")->isVisible() || w.number->isVisible()) return 101;
    w.grab().save("contacts-empty.png");
    search->setText("1002");
    w.setPresence("1002",Presence::Busy);
    if (!list->item(0)->toolTip().contains("忙碌")) return 80;
    w.setPresence("1002",Presence::Unknown);
    if (!list->item(0)->toolTip().contains("未知")) return 81;
    w.setPresence("1002",Presence::Online);
    if (list->item(0)->isHidden() || !list->item(1)->isHidden()) return 9;
    list->setCurrentRow(0);
    if (!detail->isVisible() || detail->text()!="1002" || !w.number->text().isEmpty() ||
        !w.findChild<QLabel*>("detailPresence")->text().contains("在线")) return 10;
    w.grab().save("contact-detail.png");
    manual->click();
    if (list->isVisible() || !w.number->isVisible()) return 102;
    w.number->setText("1004");
    if (w.findChild<QLabel*>("contactName")->text()!=w.contactNameFor("1004")) return 103;
    w.findChild<QPushButton*>("clearButton")->click();
    if (!w.number->text().isEmpty()) return 104;
    w.grab().save("dialer.png");
    contacts->click();
    if (detail->text()!="1002" || !detail->isVisible()) return 105;
    search->clear();
    auto group = w.findChild<QComboBox*>("groupFilter");
    auto only = w.findChild<QCheckBox*>("favoritesOnly");
    auto star = w.findChild<QPushButton*>("favoriteButton");
    if (!group || !only || !star || group->count()!=4) return 21;
    group->setCurrentIndex(1);
    if (!list->item(1)->isHidden() || list->item(2)->isHidden()) return 22;
    search->setText(" 林 ");
    if (list->item(0)->isHidden() || !list->item(2)->isHidden()) return 23;
    if (star->text()!="☆" || star->isChecked()) return 106;
    star->click();
    if (star->text()!="★" || !star->isChecked()) return 107;
    search->clear();
    only->setChecked(true);
    if (list->item(0)->isHidden() || !list->item(2)->isHidden()) return 24;
    w.setIdentity("1003","mock");
    if (!w.contactNumbers().contains("1001") || w.contactNumbers().contains("1003")) return 82;
    only->setChecked(true);
    if (!list->item(0)->isHidden()) return 25;
    w.setIdentity("1001","other");
    only->setChecked(true);
    if (!list->item(0)->isHidden()) return 26;
    w.setIdentity("1001","mock");
    only->setChecked(true);
    if (list->item(0)->isHidden()) return 27;
    list->setCurrentRow(0);
    star->click();
    if (!list->item(0)->isHidden()) return 28;
    only->setChecked(false);
    w.grab().save("preview.png");
    manual->click();
    w.number->setText("1001");
    w.audio->click();
    if (w.call.state != MockCall::Idle) return 11;
    w.number->setText("1002");
    w.dialVideo->click();
    w.cancel->click();
    w.number->setText("1006");
    contacts->click();
    list->setCurrentRow(0);
    voiceCall->click();
    if (w.call.number!="1002" || w.call.state!=MockCall::Dialing) return 106;
    wait(950);
    if (w.call.state != MockCall::Ringing) return 2;
    wait(1300);
    if (w.call.state != MockCall::Connected || w.video->isVisible()) return 3;
    auto browse = [&]{
        recent->click();
        auto table = w.findChild<QTableWidget*>("historyTable");
        if (!table->isVisible() || !recent->isChecked() || !w.cancel->isVisible()) return false;
        table->selectRow(0);
        if (w.findChild<QPushButton*>("redial")->isEnabled()) return false;
        nav->click();
        if (!settings->isVisible() || !nav->isChecked() || preview->isEnabled() || !w.cancel->isVisible()) return false;
        w.grab().save("in-call-settings.png");
        contacts->click();
        search->setText("1004");
        list->setCurrentRow(2);
        if (!detail->isVisible() || detail->text()!="1004" || voiceCall->isEnabled() ||
            videoCall->isEnabled() || !star->isEnabled() || !w.status->text().contains("1002")) return false;
        w.grab().save("contact-in-call.png");
        search->clear();
        manual->click();
        if (list->isVisible() || w.number->text()!="1006" || w.audio->isEnabled()) return false;
        contacts->click();
        return list->isVisible() && w.call.number=="1002" && w.call.state==MockCall::Connected;
    };
    if (!browse()) return 71;
    recent->click();
    w.cancel->click();
    if (w.findChild<QTableWidget*>("historyTable")->rowCount()!=2) return 72;
    QString historyError;
    const auto calls = w.history.records(historyError);
    if (!historyError.isEmpty() || calls.size()!=2 || calls.front().peer!="1002") return 107;
    contacts->click();
    list->setCurrentRow(0);
    videoCall->click();
    wait(2250);
    if (!w.video->isVisible()) return 4;
    if (!w.video->isWindow() || w.video->isModal() || !browse() || !w.video->isVisible()) return 73;
    w.video->grab().save("video-preview.png");
    for (auto id : {"micButton","camera","hangButton","speakerButton"}) {
        auto control = w.video->findChild<QPushButton *>(id);
        if (!control || control->icon().isNull()) return 12;
    }
    w.video->mic->click();
    if (!w.video->mic->isChecked()) return 13;
    w.video->speaker->click();
    if (!w.video->speaker->isChecked() || !w.video->mic->isChecked()) return 76;
    w.video->speaker->click();
    if (w.video->speaker->isChecked() || !w.video->mic->isChecked()) return 77;
    auto full = w.video->findChild<QPushButton*>("fullButton");
    auto shortcut = w.video->findChild<QShortcut*>();
    if (!full || !shortcut || shortcut->key()!=QKeySequence(Qt::Key_F11)) return 30;
    full->click();
    if (!w.video->isFullScreen()) return 31;
    shortcut->activated();
    if (w.video->isFullScreen()) return 32;
    w.video->camera->click();
    if (w.video->camera->isChecked() || w.video->camera->text()!="打开摄像头") return 5;
    w.video->camera->click();
    if (w.video->camera->text()!="关闭摄像头") return 78;
    w.video->findChild<QPushButton*>("hangButton")->click();
    if (!w.audio->isEnabled() || !voiceCall->isEnabled()) return 6;
    manual->click();
    w.number->setText("1002");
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
        auto hang = live.findChild<QPushButton*>("hangButton");
        if (live.camera->y()>=live.mic->y() || live.mic->x()>=hang->x() ||
            hang->x()>=live.speaker->x()) return 79;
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
    const auto firstPath = w.history.nextSegment(), secondPath = w.history.nextSegment();
    w.history.finish(603,false,true);
    const auto saved = w.history.records(error);
    if (saved.isEmpty() || firstPath==secondPath || !firstPath.endsWith(saved.front().callId) ||
        !secondPath.endsWith(saved.front().callId) || !w.history.nextSegment().isEmpty()) return 87;
    w.history.begin("1004",true,true);
    w.history.finish(487);
    w.history.finish(487);
    w.findChild<QToolButton*>("recentNav")->click();
    auto dialog = w.findChild<QWidget*>("historyPage");
    auto table = dialog->findChild<QTableWidget*>("historyTable");
    auto redial = dialog->findChild<QPushButton*>("redial");
    auto filter = dialog->findChild<QComboBox*>("historyFilter");
    auto query = dialog->findChild<QLineEdit*>("historySearch");
    if (!dialog->isVisible() || table->rowCount()!=7) return 41;
    w.grab().save("history-preview.png");
    filter->setCurrentIndex(1);
    int missed = -1;
    for (int i=0;i<table->rowCount();++i) {
        if (table->isRowHidden(i)) continue;
        if (missed!=-1 || !table->item(i,0)->text().contains("1004")) return 42;
        missed = i;
    }
    if (missed<0) return 43;
    auto details = dialog->findChild<QPushButton*>("callDetails");
    if (!details || details->isEnabled()) return 83;
    table->selectRow(missed);
    details->click();
    auto view = w.findChild<QDialog*>("callDetailsView");
    if (!view || !view->isVisible() || view->findChild<QTextBrowser*>("segmentText")) return 84;
    view->close();
    if (!redial->isEnabled() || !details->isEnabled()) return 85;
    table->selectRow(missed);
    query->setText("1002");
    if (redial->isEnabled() || details->isEnabled()) return 44;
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
