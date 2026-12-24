#include "ui/history/HistoryPage.h"
#include "ui/settings/DevicePage.h"
#include "ui_MainWindow.h"
#include "MainWindow.h"
#include "ui/video/VideoWindow.h"
#include <QtWidgets>

namespace {
enum ContactRole { Number = Qt::UserRole, Name, Group, Favorite, Availability };
using lablink::Presence;
struct Badge { QString label; QColor color; };
Badge badge(Presence state) {
    switch (state) {
    case Presence::Online: return {"在线",QColor("#08745d")};
    case Presence::Offline: return {"离线",QColor("#63758a")};
    case Presence::Busy: return {"忙碌",QColor("#bd3a48")};
    default: return {"未知",QColor("#66768e")};
    }
}
class MemberDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
        auto content = option;
        content.rect.adjust(0,0,-58,0);
        QStyledItemDelegate::paint(painter,content,index);
        auto state = static_cast<Presence>(index.data(Availability).toInt());
        auto b = badge(state);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        auto center = QPoint(option.rect.right()-45,option.rect.center().y());
        painter->setPen(b.color);
        if (state!=Presence::Unknown) painter->setBrush(b.color);
        painter->drawEllipse(center,3,3);
        auto font = option.font;
        font.setPixelSize(13);
        painter->setFont(font);
        painter->drawText(QRect(center.x()+8,center.y()-12,36,24),Qt::AlignVCenter,b.label);
        painter->restore();
    }
};
static QPixmap portrait(QString initial, QColor color){
    QPixmap pix(192,192);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(pix.rect());
    p.setPen(Qt::white);
    QFont f("Microsoft YaHei UI");
    f.setPixelSize(78);
    p.setFont(f);
    p.drawText(pix.rect(),Qt::AlignCenter,initial);
    return pix;
}

void displayContact(QListWidgetItem* item) {
    const auto star = item->data(Favorite).toBool() ? "  ★" : "";
    item->setText(QString("  %1    %2%3\n  %4").arg(item->data(Name).toString(),
        item->data(Number).toString(), star, item->data(Group).toString()));
}
}

MainWindow::MainWindow(bool live) {
    Ui::MainWindow ui;
    ui.setupUi(this);
    QString styles;
    for (auto path : {":/styles/common.qss", ":/styles/main.qss", ":/styles/video.qss"}) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) styles += QString::fromUtf8(file.readAll());
    }
    setStyleSheet(styles);
    number = ui.dial;
    audio = ui.voice;
    dialVideo = ui.videoCallButton;
    cancel = ui.cancelButton;
    cancel->hide();
    result = ui.response;
    status = ui.status;
    auto side = ui.side;
    auto clear = ui.clearButton;
    auto list = ui.members;
    list->setItemDelegate(new MemberDelegate(list));
    auto search = ui.searchEdit;
    auto avatar = ui.avatar;
    auto name = ui.contactName;

    auto group = new QComboBox(side);
    group->setObjectName("groupFilter");
    auto favorites = new QCheckBox("仅收藏",side);
    favorites->setObjectName("favoritesOnly");
    auto filters = new QHBoxLayout;
    filters->addWidget(group,1);
    filters->addWidget(favorites);
    ui.membersLayout->insertLayout(2,filters);
    auto star = new QPushButton("☆ 收藏联系人",side);
    star->setObjectName("favoriteButton");
    star->setEnabled(false);
    ui.membersLayout->insertWidget(ui.membersLayout->indexOf(ui.accountLabel),star);
    connect(group,&QComboBox::currentIndexChanged,this,&MainWindow::filterContacts);
    connect(favorites,&QCheckBox::toggled,this,&MainWindow::filterContacts);
    connect(search,&QLineEdit::textChanged,this,&MainWindow::filterContacts);
    connect(list,&QListWidget::currentRowChanged,this,[this]{ filterContacts(); });
    connect(star,&QPushButton::clicked,this,[this,list]{
        auto item = list->currentItem();
        if (!item || item->isHidden()) return;
        const bool enabled = !item->data(Favorite).toBool();
        QString error;
        if (!repository.setFavorite(item->data(Number).toString(),enabled,error)) {
            QMessageBox::warning(this,"无法更改收藏",error);
            return;
        }
        item->setData(Favorite,enabled);
        displayContact(item);
        filterContacts();
    });
    if (!live) loadContacts({"mock","1001"});
    connect(list,&QListWidget::itemClicked,this,[this](QListWidgetItem *item){
        if (inCall) return;
        number->setText(item->data(Qt::UserRole).toString());
    });
    connect(clear,&QPushButton::clicked,this,[this]{number->clear(); number->setFocus();});
    auto refresh = [=](QString target){
        int match = -1;
        for(int i=0;i<list->count();++i)
            if(list->item(i)->data(Qt::UserRole).toString()==target.trimmed()) match=i;
        list->setCurrentRow(match);
        filterContacts();
        name->setText(match<0 ? "手动拨号" : list->item(match)->data(Name).toString());
        auto pix = match<0 ? portrait("#",QColor("#647995")) : list->item(match)->icon().pixmap(192);
        avatar->setPixmap(pix.scaled(88,88,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        status->setText("等待拨号");
    };
    connect(number,&QLineEdit::textChanged,this,refresh);
    refresh("");
    for (auto button : {ui.contactsNav, ui.dialNav, ui.recentNav}) {
        button->setIcon(QIcon(":/icons/" + button->objectName() + ".svg"));
    }
    if (!live) {
    ui.profileButton->setToolTip("个人信息 · 分机 1001");
    connect(ui.profileButton,&QPushButton::clicked,this,[this]{
        QMessageBox::information(this,"个人信息","我的账号   1001\n计算机网络实验室\n本地模拟 · 未注册 SIP");
    });
    }
    auto contacts = ui.contactsNav;
    auto content = new QVBoxLayout;
    content->setSpacing(0);
    ui.rootLayout->removeWidget(ui.contactsPage);
    ui.rootLayout->addLayout(content,1);
    pages = new QStackedWidget(this);
    pages->addWidget(ui.contactsPage);
    content->addWidget(pages,1);
    dialNav = ui.dialNav;
    dialLayout = ui.dialLayout;
    callBar = new QFrame(this);
    callBar->setObjectName("callBar");
    auto bar = new QHBoxLayout(callBar);
    bar->setContentsMargins(20,10,20,10);
    bar->addWidget(cancel);
    statusIndex = dialLayout->indexOf(status);
    callBar->hide();
    content->addWidget(callBar);
    auto navigation = new QButtonGroup(this);
    for (auto button : {contacts,dialNav,ui.recentNav}) {
        navigation->addButton(button);
        button->setCheckable(true);
    }
    contacts->setChecked(true);
    connect(contacts,&QToolButton::clicked,this,[=]{
        pages->setCurrentIndex(0);
        group->setCurrentIndex(0);
        favorites->setChecked(false);
        search->clear();
        search->setFocus();
    });
    connect(ui.dialNav,&QToolButton::clicked,this,[this]{
        showDialer();
        if (!inCall) number->clear();
    });
    historyPage = new HistoryPage(this);
    settings = new DevicePage(this);
    auto devices = new QToolButton(ui.navigation);
    devices->setObjectName("settingsNav");
    devices->setText("设置");
    devices->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    devices->setFixedSize(52,60);
    devices->setIconSize({22,22});
    devices->setIcon(QIcon(":/icons/settingsNav.svg"));
    ui.navLayout->insertWidget(ui.navLayout->count()-1,devices);
    navigation->addButton(devices);
    devices->setCheckable(true);
    pages->addWidget(historyPage);
    pages->addWidget(settings);
    connect(devices,&QToolButton::clicked,this,[this]{
        if (pages->currentWidget()!=settings) settings->display();
        pages->setCurrentWidget(settings);
    });
    if (!live) settings->configure({"mock","1001"},-1);
    connect(ui.recentNav,&QToolButton::clicked,this,[this]{
        historyPage->display();
        pages->setCurrentWidget(historyPage);
    });
    if (live) {
        ui.responseCaption->hide();
        result->hide();
        ui.profileButton->setEnabled(false);
        video = new VideoWindow(this, true);
        dialVideo->setText("视频呼叫");
        ui.badge->setText("SIP 已连接");
        logout = new QPushButton("退出登录");
        ui.footer->addWidget(logout);
        answer = new QPushButton("接听");
        mute = new QPushButton("静音");
        bar->insertWidget(0,answer);
        bar->insertWidget(1,mute);
        answer->hide();
        mute->hide();
        connect(number,&QLineEdit::returnPressed,audio,&QPushButton::click);
        return;
    }
    history.setAccount({"mock","1001"});
    connect(&call,&MockCall::changed,this,[this]{
        if (call.state==MockCall::Dialing) {
            history.begin(call.number,false,call.video);
        } else if (call.state==MockCall::Connected) history.answered();
        else if (call.state==MockCall::Idle)
            history.finish(call.response==MockCall::Reject ? 603 : 408,call.cancelled);
    });
    video = new VideoWindow(this);
    auto simulation = new QComboBox(callBar);
    simulation->setObjectName("switchResult");
    simulation->setToolTip("模拟本次模式切换的响应");
    simulation->addItem("模拟：同意切换",int(lablink::SwitchResult::Accepted));
    simulation->addItem("模拟：拒绝切换",int(lablink::SwitchResult::Rejected));
    simulation->addItem("模拟：切换超时",int(lablink::SwitchResult::Timeout));
    simulation->addItem("模拟：无摄像头",int(lablink::SwitchResult::CameraUnavailable));
    auto changeMode = new QPushButton(callBar);
    changeMode->setObjectName("switchMode");
    bar->insertWidget(0,simulation);
    bar->insertWidget(1,changeMode);
    auto request = [this,simulation]{
        auto response = static_cast<lablink::SwitchResult>(simulation->currentData().toInt());
        if (call.video && response==lablink::SwitchResult::CameraUnavailable)
            response = lablink::SwitchResult::Accepted;
        call.requestSwitch(response);
    };
    connect(changeMode,&QPushButton::clicked,this,request);
    connect(video->toAudio,&QPushButton::clicked,this,request);
    auto clock = new QTimer(this);
    clock->setInterval(250);
    auto updateTime = [this]{
        const auto seconds = call.duration.elapsed()/1000;
        const auto time = QString("%1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0'));
        video->duration->setText("通话中 "+time);
        status->setText(call.number+(call.video ? "  ·  视频 " : "  ·  语音 ")+time+
                        (switchMessage.isEmpty() ? QString() : "  ·  "+switchMessage));
    };
    connect(clock,&QTimer::timeout,this,updateTime);
    auto syncMode = [this,simulation,changeMode,updateTime](QString message){
        const bool pending = call.modeSwitch.active();
        simulation->setEnabled(!pending);
        changeMode->setEnabled(!pending);
        changeMode->setText(pending ? "切换中…" : call.video ? "切换语音" : "切换视频");
        switchMessage = message;
        video->toAudio->setEnabled(!pending);
        video->modeLabel->setText(message.isEmpty() ? "视频通话（模拟）" : message);
        updateTime();
        if (call.video) {
            if (!video->isVisible()) video->start(call.number);
        } else {
            video->hide();
            video->remote->clear();
            video->preview->clear();
        }
    };
    connect(&call,&MockCall::modeChanged,this,syncMode);
    connect(simulation,&QComboBox::activated,this,[this,syncMode]{
        if (call.state==MockCall::Connected && !call.modeSwitch.active()) syncMode({});
    });
    auto dial = [this](bool camera){
        auto target = number->text().trimmed();
        if (!QRegularExpression("^[0-9]{1,12}$").match(target).hasMatch()) {
            status->setText("请输入 1 至 12 位数字分机号");
            return;
        }
        if (target == "1001") { status->setText("不能呼叫本机分机"); return; }
        call.dial(target,camera,static_cast<MockCall::Result>(result->currentIndex()));
    };
    connect(audio,&QPushButton::clicked,this,[dial]{dial(false);});
    connect(dialVideo,&QPushButton::clicked,this,[dial]{dial(true);});
    connect(cancel,&QPushButton::clicked,this,[this]{call.end();});
    connect(video,&QDialog::finished,this,[this]{call.end();});
    connect(&call,&MockCall::changed,this,[this,clock,simulation,changeMode,syncMode](QString text){
        bool idle = call.state == MockCall::Idle;
        bool connected = call.state == MockCall::Connected;
        setBusy(!idle);
        number->setEnabled(idle);
        result->setEnabled(idle);
        audio->setEnabled(idle);
        audio->setVisible(idle);
        dialVideo->setEnabled(idle);
        cancel->setVisible(!idle);
        cancel->setText(connected ? "挂断" : "取消呼叫");
        status->setText(call.number + "  ·  " + text);
        simulation->setVisible(connected);
        changeMode->setVisible(connected);
        if (connected) {
            simulation->setCurrentIndex(0);
            video->camera->setChecked(true);
            video->mic->setChecked(false);
            video->speaker->setChecked(false);
            syncMode({});
            clock->start();
        }
        if (idle) {
            clock->stop();
            video->hide();
            video->remote->clear();
            video->preview->clear();
        }
    });
}

void MainWindow::loadContacts(const lablink::AccountKey& account) {
    auto list = findChild<QListWidget*>("members");
    auto group = findChild<QComboBox*>("groupFilter");
    auto favorites = findChild<QCheckBox*>("favoritesOnly");
    QSignalBlocker block(group);
    list->clear();
    group->clear();
    group->addItem("全部课题组");
    favorites->setChecked(false);
    QString error;
    const auto rows = repository.load(account,error);
    const QStringList colors{"#4267bc","#168478","#8655a5","#bc614c","#397991"};
    for (const auto& c : rows) {
        if (c.number==account.extension) continue;
        if (group->findText(c.group)<0) group->addItem(c.group);
        const QColor color(colors[list->count()%colors.size()]);
        auto item = new QListWidgetItem(list);
        item->setIcon(QIcon(portrait(c.name.left(1),color)));
        item->setSizeHint({240,60});
        item->setData(Number,c.number);
        item->setData(Name,c.name);
        item->setData(Group,c.group);
        item->setData(Favorite,c.favorite);
        auto state = Presence::Unknown;
        if (account.server=="mock") {
            if (c.number=="1002" || c.number=="1005") state=Presence::Online;
            if (c.number=="1003") state=Presence::Busy;
            if (c.number=="1004") state=Presence::Offline;
        }
        item->setData(Availability,int(state));
        item->setToolTip(c.name+" · "+c.number+" · "+badge(state).label);
        displayContact(item);
    }
    favoritesAvailable = error.isEmpty();
    favorites->setEnabled(favoritesAvailable);
    favorites->setToolTip(error);
    filterContacts();
}

void MainWindow::filterContacts() {
    auto list = findChild<QListWidget*>("members");
    auto group = findChild<QComboBox*>("groupFilter");
    auto favorites = findChild<QCheckBox*>("favoritesOnly");
    auto query = findChild<QLineEdit*>("searchEdit")->text().trimmed();
    int matches = 0;
    for (int i=0;i<list->count();++i) {
        auto item = list->item(i);
        bool visible = (group->currentIndex()<=0 || item->data(Group).toString()==group->currentText())
            && (!favorites->isChecked() || item->data(Favorite).toBool())
            && (item->data(Name).toString().contains(query,Qt::CaseInsensitive)
                || item->data(Number).toString().contains(query));
        item->setHidden(!visible);
        if (visible) ++matches;
    }
    auto count = findChild<QLabel*>("countLabel");
    count->setText(!favoritesAvailable ? "示例名单 · 收藏不可用" :
        matches ? QString("实验室成员  ·  %1").arg(matches) : "未找到匹配成员");
    auto star = findChild<QPushButton*>("favoriteButton");
    auto item = list->currentItem();
    bool valid = item && !item->isHidden() && favoritesAvailable;
    star->setEnabled(valid);
    star->setText(valid && item->data(Favorite).toBool() ? "★ 取消收藏" : "☆ 收藏联系人");
}

QStringList MainWindow::contactNumbers() const {
    auto list = findChild<QListWidget*>("members");
    QStringList numbers;
    for (int i=0;i<list->count();++i) numbers.append(list->item(i)->data(Number).toString());
    return numbers;
}

void MainWindow::setPresence(const QString& peer,Presence state) {
    auto list = findChild<QListWidget*>("members");
    for (int i=0;i<list->count();++i) {
        auto item = list->item(i);
        if (item->data(Number).toString()!=peer) continue;
        item->setData(Availability,int(state));
        item->setToolTip(item->data(Name).toString()+" · "+peer+" · "+badge(state).label);
        return;
    }
}

QString MainWindow::contactNameFor(const QString& peer) const {
    auto members = findChild<QListWidget*>("members");
    for (int i=0;i<members->count();++i) {
        auto item = members->item(i);
        if (item->data(Number).toString()==peer) return item->data(Name).toString();
    }
    return {};
}

void MainWindow::showDialer() {
    pages->setCurrentIndex(0);
    dialNav->setChecked(true);
    if (!inCall) number->setFocus();
}

void MainWindow::setIdentity(const QString& extension, const QString& server, int accountId) {
    pages->setCurrentIndex(0);
    findChild<QToolButton*>("contactsNav")->setChecked(true);
    setBusy(false);
    settings->configure({server,extension},accountId);
    history.setAccount({server,extension});
    loadContacts({server,extension});
    findChild<QLabel*>("accountLabel")->setText("本机分机   " + extension);
    findChild<QLineEdit*>("searchEdit")->clear();
    number->clear();
    status->setText("等待拨号");
}

void MainWindow::setBusy(bool busy) {
    if (busy==inCall) return;
    inCall = busy;
    settings->setBusy(busy);
    historyPage->setBusy(busy);
    findChild<QPushButton*>("clearButton")->setEnabled(!busy);
    if (busy) {
        static_cast<QHBoxLayout*>(callBar->layout())->insertWidget(0,status,1);
        status->setAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    } else {
        dialLayout->insertWidget(statusIndex,status);
        status->setAlignment(Qt::AlignCenter);
    }
    callBar->setVisible(busy);
    status->show();
    if (logout) logout->setEnabled(!busy);
    dialVideo->setVisible(!busy);
}
