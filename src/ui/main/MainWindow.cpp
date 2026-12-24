#include "ui_MainWindow.h"
#include "MainWindow.h"
#include "ui/video/VideoWindow.h"
#include <QtWidgets>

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
    auto search = ui.searchEdit;
    auto count = ui.countLabel;
    auto avatar = ui.avatar;
    auto name = ui.contactName;

    auto portrait = [](QString initial, QColor color){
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
    };
    QStringList names{"林晓","陈宇航","周宁","苏雨桐","何川"};
    QStringList colors{"#4267bc","#168478","#8655a5","#bc614c","#397991"};
    for (int i=0;i<names.size();++i) {
        auto ext = QString::number(1002+i);
        auto item = new QListWidgetItem(QIcon(portrait(names[i].left(1),QColor(colors[i]))),
                                        "  "+names[i]+"    "+ext,list);
        item->setData(Qt::UserRole,ext);
        item->setData(Qt::UserRole+1,names[i]);
        item->setSizeHint({240,60});
    }
    connect(search,&QLineEdit::textChanged,this,[=](QString query){
        int matches = 0;
        for(int i=0;i<list->count();++i){
            auto item = list->item(i);
            item->setHidden(!item->text().contains(query.trimmed()));
            if (!item->isHidden()) ++matches;
        }
        count->setText(matches ? QString("实验室成员  ·  %1").arg(matches) : "未找到匹配成员");
    });
    connect(list,&QListWidget::itemClicked,this,[this](QListWidgetItem *item){
        number->setText(item->data(Qt::UserRole).toString());
    });
    connect(clear,&QPushButton::clicked,this,[this]{number->clear(); number->setFocus();});
    auto refresh = [=](QString target){
        int match = -1;
        for(int i=0;i<list->count();++i)
            if(list->item(i)->data(Qt::UserRole).toString()==target.trimmed()) match=i;
        list->setCurrentRow(match);
        name->setText(match<0 ? "手动拨号" : names[match]);
        auto pix = match<0 ? portrait("#",QColor("#647995")) : list->item(match)->icon().pixmap(192);
        avatar->setPixmap(pix.scaled(88,88,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        status->setText("等待拨号");
    };
    connect(number,&QLineEdit::textChanged,this,refresh);
    refresh("");
    connect(&call,&MockCall::changed,this,[this,side,clear](QString){
        side->setEnabled(call.state==MockCall::Idle);
        clear->setEnabled(call.state==MockCall::Idle);
    });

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
    contacts->setCheckable(true);
    contacts->setChecked(true);
    connect(contacts,&QToolButton::clicked,this,[=]{
        contacts->setChecked(true);
        search->clear();
        search->setFocus();
    });
    connect(ui.dialNav,&QToolButton::clicked,this,[this]{
        number->clear();
        number->setFocus();
    });
    if (live) {
        ui.responseCaption->hide();
        result->hide();
        ui.recentNav->hide();
        ui.profileButton->setEnabled(false);
        callBar = new QPushButton(this);
        callBar->setStyleSheet("QPushButton{background:#16385e;color:white;padding:10px;border-radius:9px} QPushButton:hover{background:#21507d}");
        callBar->hide();
        ui.dialLayout->insertWidget(1,callBar);
        video = new VideoWindow(this, true);
        dialVideo->setText("视频呼叫");
        ui.badge->setText("SIP 已连接");
        logout = new QPushButton("退出登录");
        ui.footer->addWidget(logout);
        answer = new QPushButton("接听");
        mute = new QPushButton("静音");
        ui.actions->insertWidget(0,answer);
        ui.actions->insertWidget(1,mute);
        answer->hide();
        mute->hide();
        connect(number,&QLineEdit::returnPressed,audio,&QPushButton::click);
        return;
    }
    auto history = new QListWidget(this);
    history->setWindowFlag(Qt::Window);
    history->setWindowTitle("模拟通话记录 · 本次运行");
    history->resize(410,340);
    connect(ui.recentNav,&QToolButton::clicked,this,[this,history]{
        if (!history->count()) {
            QMessageBox::information(this,"通话记录","本次运行暂无模拟通话");
            return;
        }
        history->show();
        history->raise();
    });
    connect(&call,&MockCall::changed,this,[this,history,nav=ui.navigation](QString state){
        nav->setEnabled(call.state==MockCall::Idle);
        if (call.state==MockCall::Idle)
            history->insertItem(0,QTime::currentTime().toString("HH:mm:ss  ") + call.number
                + (call.video ? "   视频   " : "   语音   ") + state);
    });
    video = new VideoWindow(this);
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
    connect(&call,&MockCall::changed,this,[this](QString text){
        bool idle = call.state == MockCall::Idle;
        bool connected = call.state == MockCall::Connected;
        number->setEnabled(idle);
        result->setEnabled(idle);
        audio->setEnabled(idle);
        dialVideo->setEnabled(idle);
        cancel->setVisible(!idle);
        cancel->setText(connected ? "挂断" : "取消呼叫");
        status->setText(call.number + "  ·  " + text);
        if (connected && call.video) video->start(call.number);
        if (idle) video->hide();
    });
}

void MainWindow::setIdentity(const QString& extension) {
    findChild<QLabel*>("accountLabel")->setText("本机分机   " + extension);
    findChild<QLineEdit*>("searchEdit")->clear();
    number->clear();
    status->setText("等待拨号");
}

void MainWindow::setBusy(bool busy) {
    callBar->setVisible(busy);
    logout->setEnabled(!busy);
}
