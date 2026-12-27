#include "ui/history/HistoryPage.h"
#include "ui/history/CallDetails.h"
#include "ui/settings/DevicePage.h"
#include "ui_MainWindow.h"
#include "MainWindow.h"
#include "ui/video/VideoWindow.h"
#include <QtWidgets>
#include <QSqlQuery>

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
    auto star = new QPushButton("☆",side);
    star->setFixedSize(36,36);
    star->setCursor(Qt::PointingHandCursor);
    star->setCheckable(true);
    star->setStyleSheet(R"(
        QPushButton { background:transparent; color:#607491; border:1px solid transparent;
                      padding:0; border-radius:10px; font:24px "Segoe UI Symbol"; }
        QPushButton:checked { color:#bf7606; }
        QPushButton:hover { background:#fff4d8; color:#b86b00; }
        QPushButton:focus { border-color:#3973cf; }
        QPushButton:disabled { color:#bdc9d8; }
    )");
    star->setObjectName("favoriteButton");
    star->setEnabled(false);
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
            filterContacts();
            QMessageBox::warning(this,"无法更改收藏",error);
            return;
        }
        item->setData(Favorite,enabled);
        displayContact(item);
        filterContacts();
    });
    connect(clear,&QPushButton::clicked,this,[this]{number->clear(); number->setFocus();});
    auto refresh = [=](QString target){
        int match = -1;
        for(int i=0;i<list->count();++i)
            if(list->item(i)->data(Qt::UserRole).toString()==target.trimmed()) match=i;

        name->setText(match<0 ? "手动拨号" : list->item(match)->data(Name).toString());
        auto pix = match<0 ? portrait("#",QColor("#647995")) : list->item(match)->icon().pixmap(192);
        avatar->setPixmap(pix.scaled(88,88,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        if (!inCall) status->setText("等待拨号");
    };
    connect(number,&QLineEdit::textChanged,this,refresh);
    connect(number,&QLineEdit::returnPressed,audio,&QPushButton::click);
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
    dialPage = ui.dialPanel;
    ui.contactsLayout->removeWidget(dialPage);
    pages->addWidget(dialPage);
    auto panel = new QVBoxLayout;
    panel->setContentsMargins(40,30,40,30);
    ui.contactsLayout->addLayout(panel,1);
    auto header = new QHBoxLayout;
    auto title = new QLabel("联系人详情");
    title->setObjectName("detailHeading");
    header->addWidget(title);
    header->addStretch();
    auto connection = new QLabel(live ? "SIP 已连接" : ui.badge->text());
    connection->setObjectName("contactBadge");
    header->addWidget(connection);
    panel->addLayout(header);
    emptyProfile = new QWidget;
    auto empty = new QVBoxLayout(emptyProfile);
    auto icon = new QLabel;
    icon->setPixmap(QIcon(":/icons/contactsNav.svg").pixmap(48,48));
    icon->setFixedSize(88,88);
    icon->setAlignment(Qt::AlignCenter);
    icon->setStyleSheet("background:#c5d2e2;border-radius:44px");
    auto hint = new QLabel("请选择一位联系人");
    hint->setObjectName("contactHint");
    empty->addStretch();
    empty->addWidget(icon,0,Qt::AlignCenter);
    empty->addSpacing(12);
    empty->addWidget(hint,0,Qt::AlignCenter);
    empty->addStretch();
    panel->addWidget(emptyProfile,1);
    profile = new QWidget;
    auto info = new QVBoxLayout(profile);
    info->setContentsMargins(0,0,0,0);
    info->setSpacing(12);
    info->addStretch();
    detailAvatar = new QLabel;
    detailName = new QLabel;
    detailName->setObjectName("detailName");
    detailPresence = new QLabel;
    detailPresence->setObjectName("detailPresence");
    info->addWidget(detailAvatar,0,Qt::AlignCenter);
    auto nameRow=new QHBoxLayout;
    nameRow->addStretch();
    nameRow->addSpacing(star->width());
    nameRow->addWidget(detailName);
    nameRow->addWidget(star);
    nameRow->addStretch();
    info->addLayout(nameRow);
    info->addWidget(detailPresence,0,Qt::AlignCenter);
    auto fields = new QGridLayout;
    fields->setContentsMargins(0,16,0,16);
    fields->setHorizontalSpacing(24);
    fields->setColumnStretch(0,1);
    fields->setColumnStretch(3,1);
    detailNumber = new QLabel;
    detailNumber->setObjectName("detailNumber");
    detailNumber->setTextInteractionFlags(Qt::TextSelectableByMouse);
    detailGroup = new QLabel;
    detailGroup->setObjectName("detailGroup");
    fields->addWidget(new QLabel("分机号码"),0,1);
    fields->addWidget(detailNumber,0,2);
    fields->addWidget(new QLabel("所属课题组"),1,1);
    fields->addWidget(detailGroup,1,2);
    info->addLayout(fields);
    auto actions = new QHBoxLayout;
    contactVoice = new QPushButton("语音呼叫");
    contactVoice->setObjectName("contactVoice");
    contactVideo = new QPushButton("视频呼叫");
    contactVideo->setObjectName("contactVideo");
    for (auto button : {contactVoice,contactVideo}) {
        actions->addWidget(button,1);
        connect(button,&QPushButton::clicked,this,[this,button]{
            if (inCall || !profile->isVisible()) return;
            QScopedValueRollback<QString> target(selectedTarget,detailNumber->text());
            (button==contactVoice ? audio : dialVideo)->click();
        });
    }
    info->addLayout(actions);
    info->addStretch();
    panel->addWidget(profile,1);
    if (!live) loadContacts({"mock","1001"});
    else updateProfile();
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
        search->setFocus();
    });
    connect(ui.dialNav,&QToolButton::clicked,this,&MainWindow::showDialer);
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
        auto me=ui.profileButton;
        me->setCursor(Qt::PointingHandCursor);
        me->setToolTip("我的账号");
        me->setAccessibleName("我的账号");
        auto menu=new QMenu(me);
        menu->setStyleSheet(R"(
            QMenu { background:white; border:1px solid #dbe4f1; padding:5px; color:#19345b; }
            QMenu::item { padding:10px 16px; border-radius:6px; font:14px "Microsoft YaHei UI"; }
            QMenu::item:selected { background:#eaf2ff; color:#185dc4; }
            QMenu::separator { height:1px; background:#e5ebf4; margin:4px 8px; }
            QMenu::item:disabled { color:#96a7bd; }
        )");
        auto edit=menu->addAction("个人资料与修改密码");
        connect(edit,&QAction::triggered,this,[this]{ if (manageAccount) manageAccount(true); });
        menu->addSeparator();
        logout=menu->addAction("退出登录");
        connect(me,&QPushButton::clicked,this,[me,menu]{
            menu->popup(me->mapToGlobal(QPoint(me->width()+8,0)));
        });
        auto sync=new QPushButton("同步成员",side);
        sync->setObjectName("syncMembers");
        sync->setCursor(Qt::PointingHandCursor);
        sync->setStyleSheet("QPushButton{background:transparent;color:#175dc3;font-size:14px;padding:4px;}");
        auto row=new QHBoxLayout;
        const int index=ui.membersLayout->indexOf(ui.countLabel);
        ui.membersLayout->removeWidget(ui.countLabel);
        row->addWidget(ui.countLabel,1);
        row->addWidget(sync);
        ui.membersLayout->insertLayout(index,row);
        connect(sync,&QPushButton::clicked,this,[this]{ if (manageAccount) manageAccount(false); });
        returnToCall = new QPushButton(this);
        returnToCall->setStyleSheet("QPushButton{background:#16385e;color:white;padding:10px;border-radius:9px} QPushButton:hover{background:#21507d}");
        returnToCall->setText("返回通话窗口");
        record = new QPushButton("开始录音",callBar);
        record->setEnabled(false);
        bar->addWidget(record);
        bar->addWidget(returnToCall);
        video = new VideoWindow(this, true);
        dialVideo->setText("视频呼叫");
        ui.badge->setText("SIP 已连接");
        answer = new QPushButton("接听");
        mute = new QPushButton("静音");
        bar->insertWidget(0,answer);
        bar->insertWidget(1,mute);
        answer->hide();
        mute->hide();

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
    auto dial = [this](bool camera){
        auto target = dialTarget();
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
    connect(&call,&MockCall::changed,this,[this](QString text){
        bool idle = call.state == MockCall::Idle;
        bool connected = call.state == MockCall::Connected;
        setBusy(!idle);
        number->setEnabled(idle);
        result->setEnabled(idle);
        audio->setEnabled(idle);
        dialVideo->setEnabled(idle);
        syncContactActions();
        cancel->setVisible(!idle);
        cancel->setText(connected ? "挂断" : "取消呼叫");
        auto peerName = contactNameFor(call.number);
        status->setText((peerName.isEmpty() ? call.number : peerName+" "+call.number) + "  ·  " + text);
        if (connected && call.video) video->start(call.number);
        if (idle) video->hide();
    });
}

static QPixmap memberPhoto(const QByteArray& pixels) {
    if (pixels.size()!=64*64*3) return {};
    QPixmap out(64,64);
    out.fill(Qt::transparent);
    QPainter p(&out);
    QPainterPath circle;
    circle.addEllipse(0,0,64,64);
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipPath(circle);
    p.drawImage(0,0,QImage(reinterpret_cast<const uchar*>(pixels.constData()),64,64,QImage::Format_RGB888));
    return out;
}

void MainWindow::reloadDirectory(const lablink::AccountKey& account) {
    auto list=findChild<QListWidget*>("members");
    const auto selected=list->currentItem()?list->currentItem()->data(Number).toString():QString();
    const auto filter=findChild<QComboBox*>("groupFilter")->currentText();
    const bool starred=findChild<QCheckBox*>("favoritesOnly")->isChecked();
    loadContacts(account);
    findChild<QComboBox*>("groupFilter")->setCurrentText(filter);
    findChild<QCheckBox*>("favoritesOnly")->setChecked(starred);
    filterContacts();
    for(int i=0;i<list->count();++i)
        if (!list->item(i)->isHidden() && list->item(i)->data(Number).toString()==selected)
            list->setCurrentRow(i);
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
    QHash<QString,QPixmap> photos;
    if (account.server!="mock" && error.isEmpty()) {
        QSqlQuery q(lablink::DatabaseManager::connection());
        if (q.prepare("SELECT number,pixels FROM member_photos WHERE server=?")) {
            q.addBindValue(account.server);
            if (q.exec()) while (q.next()) photos.insert(q.value(0).toString(),memberPhoto(q.value(1).toByteArray()));
        }
    }
    auto me=findChild<QPushButton*>("profileButton");
    auto photo=photos.value(account.extension);
    me->setText(photo.isNull()?"我":"");
    me->setIcon(photo.isNull()?QIcon():QIcon(photo));
    me->setIconSize({44,44});
    const QStringList colors{"#4267bc","#168478","#8655a5","#bc614c","#397991"};
    for (const auto& c : rows) {
        if (c.number==account.extension) continue;
        if (group->findText(c.group)<0) group->addItem(c.group);
        const QColor color(colors[list->count()%colors.size()]);
        auto item = new QListWidgetItem(list);
        auto picture=photos.value(c.number);
        item->setIcon(QIcon(picture.isNull()?portrait(c.name.left(1),color):picture));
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
    updateProfile();
    bool valid = item && !item->isHidden() && favoritesAvailable;
    star->setEnabled(valid);
    const bool saved=valid && item->data(Favorite).toBool();
    star->setChecked(saved);
    star->setText(saved?"★":"☆");
    star->setToolTip(saved?"取消收藏":"收藏联系人");
    star->setAccessibleName(star->toolTip());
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
        if (item==list->currentItem()) updateProfile();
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

QString MainWindow::dialTarget() const {
    return selectedTarget.isEmpty() ? number->text().trimmed() : selectedTarget;
}

void MainWindow::syncContactActions() {
    contactVoice->setEnabled(!inCall && audio->isEnabled());
    contactVideo->setEnabled(!inCall && dialVideo->isEnabled());
}

void MainWindow::updateProfile() {
    auto item = findChild<QListWidget*>("members")->currentItem();
    bool show = item && !item->isHidden();
    emptyProfile->setVisible(!show);
    findChild<QLabel*>("detailHeading")->setVisible(show);
    if (!show) { profile->hide(); return; }
    detailAvatar->setPixmap(item->icon().pixmap(88,88));
    detailName->setText(item->data(Name).toString());
    detailNumber->setText(item->data(Number).toString());
    detailGroup->setText(item->data(Group).toString());
    auto state = badge(static_cast<Presence>(item->data(Availability).toInt()));
    detailPresence->setText("●  "+state.label);
    detailPresence->setStyleSheet("color:"+state.color.name());
    profile->show();
    profile->layout()->activate();
    syncContactActions();
}

void MainWindow::showDialer() {
    pages->setCurrentWidget(dialPage);
    dialNav->setChecked(true);
    if (!inCall) number->setFocus();
}

void MainWindow::setIdentity(const QString& extension, const QString& server, int accountId) {
    pages->setCurrentIndex(0);
    findChild<QToolButton*>("contactsNav")->setChecked(true);
    setBusy(false);
    settings->configure({server,extension},accountId);
    CallDetails::closeAll(this);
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
    syncContactActions();
    if (auto sync=findChild<QPushButton*>("syncMembers")) {
        sync->setEnabled(!busy && !sync->property("syncing").toBool());
        findChild<QPushButton*>("profileButton")->setEnabled(!busy);
    }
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
