#pragma once
#include "contacts/ContactRepository.h"
#include <QComboBox>
#include <QDialog>
#include <QVBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QTabBar>
#include <functional>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkProxy>
#include <QPushButton>
#include <QRegularExpression>
#include <QImageReader>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QCryptographicHash>
#include <QSslSocket>
#include <QSslCertificate>
#include <QSqlQuery>
#include <QTimer>

namespace lablink {
inline bool saveMembers(const QString& host, const QJsonArray& members) {
    QString error;
    ContactRepository repo;
    repo.load({host,"1001"},error); // initialize the existing directory and favorites tables
    auto db=DatabaseManager::connection();
    if (!error.isEmpty() || !db.transaction()) return false;
    QSqlQuery q(db);
    q.prepare("INSERT INTO contacts(server,number,name,research_group) VALUES(?,?,?,?) "
              "ON CONFLICT(server,number) DO UPDATE SET name=excluded.name,research_group=excluded.research_group");
    QSqlQuery photo(db);
    if (!photo.exec("CREATE TABLE IF NOT EXISTS member_photos(server TEXT,number TEXT,pixels BLOB,PRIMARY KEY(server,number))") ||
        !photo.prepare("INSERT OR REPLACE INTO member_photos VALUES(?,?,?)")) {
        db.rollback();
        return false;
    }
    for (auto v:members) {
        auto m=v.toObject();
        auto number=m["number"].toString();
        if (!QRegularExpression("^10(0[12789]|1[0-9])$").match(number).hasMatch()) continue;
        q.bindValue(0,host);
        q.bindValue(1,number);
        q.bindValue(2,m["name"].toString());
        q.bindValue(3,m["group"].toString());
        photo.bindValue(0,host);
        photo.bindValue(1,number);
        photo.bindValue(2,QByteArray::fromBase64(m["avatar"].toString().toLatin1()));
        if (!q.exec() || !photo.exec()) { db.rollback(); return false; }
    }
    if (db.commit()) return true;
    db.rollback();
    return false;
}

using AccountReply=std::function<void(QJsonObject,QString)>;

// The caller owns the request lifetime. No modal window is needed for refresh.
inline void requestAccount(QObject* owner, const QString& host, QJsonObject request, AccountReply reply) {
    if (QHostAddress(host).protocol()!=QAbstractSocket::IPv4Protocol || !QSslSocket::supportsSsl())
        return reply({},"请检查服务器 IPv4 和 Qt TLS 插件。");
    auto socket=new QSslSocket(owner);
    socket->setProxy(QNetworkProxy::NoProxy);
    socket->setPeerVerifyMode(QSslSocket::VerifyNone); // explicit pin before sending any data
    socket->setReadBufferSize(512*1024);
    auto timer=new QTimer(socket);
    timer->setSingleShot(true);
    auto finish=[socket,timer,reply](QJsonObject data,QString error){
        if (!socket->property("pending").toBool()) return;
        socket->setProperty("pending",false);
        timer->stop();
        socket->abort();
        socket->deleteLater();
        reply(data,error);
    };
    socket->setProperty("pending",true);
    auto lost=[socket,finish]{
        finish({},socket->property("submitted").toBool() ? "未收到结果，请先核实更改是否生效。" :
               "未能连接账号服务，请检查服务器和 TCP 18444。");
    };
    QObject::connect(timer,&QTimer::timeout,socket,lost);
    QObject::connect(socket,&QSslSocket::errorOccurred,socket,lost);
    QObject::connect(socket,&QSslSocket::encrypted,socket,[socket,timer,request,finish]{
        // The lab server keeps its certificate when the hotspot IP changes.
        const auto pin=QByteArray::fromHex("e0ceec4c45c025be0ef4ef7533118e6cc39b456b15f83bf08f8f0cff66ae3678");
        if (socket->peerCertificate().digest(QCryptographicHash::Sha256)!=pin)
            return finish({},"服务器证书不匹配，未发送资料。");
        socket->setProperty("submitted",request["op"].toString()!="members");
        timer->start(25000);
        socket->write(QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n');
    });
    QObject::connect(socket,&QSslSocket::readyRead,socket,[socket,finish]{
        if (!socket->canReadLine()) return;
        auto data=QJsonDocument::fromJson(socket->readLine()).object();
        if (!data["ok"].toBool() || !data["members"].isArray())
            return finish({},data["error"].toString("账号服务响应异常。"));
        finish(data,{});
    });
    timer->start(6000);
    socket->connectToHostEncrypted(host,18444);
}

struct AccountResult {
    QString number;
    bool changedPassword=false;
    bool cached=false;
};

inline AccountResult accountDialog(QWidget* parent, QString host, QString number, bool editing) {
    QDialog dlg(parent);
    dlg.setWindowTitle(editing?"LabLink · 个人资料":"LabLink · 注册账号");
    dlg.setFixedWidth(432);
    dlg.setStyleSheet(R"(
        QDialog { background:white; }
        QLabel { background:transparent; color:#243853; font:14px "Microsoft YaHei UI"; }
        QLabel#heading { font-size:22px; font-weight:600; color:#142e51; }
        QLabel#hint { color:#63768f; font-size:13px; }
        QLineEdit,QComboBox { color:#152f52; background:#fbfcff; padding:8px 11px;
          font:14px "Microsoft YaHei UI"; border:1px solid #cbd9ec; border-radius:7px; min-height:21px; }
        QLineEdit:focus,QComboBox:focus { border-color:#2462d8; background:white; }
        QPushButton { font:14px "Microsoft YaHei UI"; color:#1959bf; background:#eef4ff; border:none;
          border-radius:7px; padding:9px 14px; }
        QPushButton:hover { background:#e0ebff; }
        QPushButton#plain { background:transparent; color:#62758e; }
        QPushButton#plain:hover { color:#1859bc; background:#f1f5fb; }
        QPushButton#primary { background:#195fd7; color:white; font-weight:600; }
        QPushButton#primary:hover { background:#124cb6; }
        QPushButton:disabled { background:#edf2f8; color:#93a4b9; }
        QTabBar::tab { background:white; padding:9px 16px; color:#586e89;
          border-bottom:2px solid #e2eaf6; font:14px "Microsoft YaHei UI"; }
        QTabBar::tab:selected { color:#185ed2; border-bottom-color:#185ed2; font-weight:600; }
    )");
    QVBoxLayout form(&dlg);
    form.setContentsMargins(28,22,28,22);
    form.setSpacing(8);
    auto title=new QLabel(editing?"我的账号":"注册账号");
    title->setObjectName("heading");
    form.addWidget(title);
    auto caption=new QLabel(editing?"分机 "+number+"   ·   "+host:"注册成功后将自动分配分机号");
    caption->setObjectName("hint");
    form.addWidget(caption);
    QTabBar tabs;
    tabs.addTab("个人资料");
    tabs.addTab("修改密码");
    tabs.setDrawBase(false);
    tabs.setExpanding(true);
    if (editing) form.addWidget(&tabs);
    QLineEdit name,old,pass,confirm;
    QComboBox group;
    group.addItems({"网络通信组","智能计算组","多媒体组"});
    name.setMaxLength(20);
    name.setPlaceholderText("请输入姓名");
    old.setPlaceholderText("输入当前分机密码确认身份");
    pass.setPlaceholderText("10–64 位，包含字母和数字");
    confirm.setPlaceholderText("再次输入新密码");
    for (auto e:{&old,&pass,&confirm}) e->setEchoMode(QLineEdit::Password);
    QWidget photo; // Construct the parent before its stack-allocated children.
    QLabel preview, info;
    info.setWordWrap(true);
    info.setTextFormat(Qt::PlainText);
    info.setMinimumHeight(20);
    QByteArray pixels;
    QPushButton choose("更换头像"),reset("恢复默认"),cancel("取消"),submit;
    reset.setObjectName("plain");
    cancel.setObjectName("plain");
    submit.setObjectName("primary");
    for (auto button:{&choose,&reset,&cancel,&submit}) button->setAutoDefault(false);
    submit.setDefault(true);
    auto showPhoto=[&]{
        QPixmap pix(128,128);
        pix.fill(Qt::transparent);
        QPainter painter(&pix);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath circle;
        circle.addEllipse(0,0,128,128);
        painter.setClipPath(circle);
        if (pixels.size()==64*64*3) {
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(pix.rect(),QImage(reinterpret_cast<const uchar*>(pixels.constData()),64,64,QImage::Format_RGB888));
        } else {
            painter.fillRect(pix.rect(),QColor("#3866bc"));
            painter.setPen(Qt::white);
            QFont font=dlg.font();
            font.setPixelSize(52);
            painter.setFont(font);
            painter.drawText(pix.rect(),Qt::AlignCenter,name.text().isEmpty()?"我":name.text().left(1));
        }
        painter.end();
        pix.setDevicePixelRatio(2);
        preview.setPixmap(pix);
    };
    if (editing) {
        auto row=new QHBoxLayout(&photo);
        row->setContentsMargins(0,6,0,2);
        row->addWidget(&preview);
        row->addSpacing(12);
        row->addWidget(&choose);
        row->addWidget(&reset);
        row->addStretch();
        form.addWidget(&photo);
        showPhoto();
        QObject::connect(&name,&QLineEdit::textChanged,&dlg,showPhoto);
        QObject::connect(&choose,&QPushButton::clicked,&dlg,[&]{
            auto path=QFileDialog::getOpenFileName(&dlg,"选择头像",{},"图片 (*.png *.jpg *.jpeg *.bmp)");
            if (path.isEmpty()) return;
            QImageReader reader(path);
            reader.setAutoTransform(true);
            auto size=reader.size();
            if (!size.isValid() || qint64(size.width())*size.height()>32000000)
                return info.setText("图片无效或超过 3200 万像素。");
            auto image=reader.read();
            if (image.isNull()) return info.setText("无法读取图片。");
            int side=qMin(image.width(),image.height());
            image=image.copy((image.width()-side)/2,(image.height()-side)/2,side,side)
                       .scaled(64,64,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
            pixels=QByteArray(reinterpret_cast<const char*>(image.constBits()),64*64*3);
            showPhoto();
        });
        QObject::connect(&reset,&QPushButton::clicked,&dlg,[&]{ pixels.clear(); showPhoto(); });
    }
    auto field=[&](QString text,QWidget* edit){
        auto label=new QLabel(text);
        form.addWidget(label);
        form.addWidget(edit);
        return label;
    };
    auto nameLabel=field("姓名",&name);
    auto groupLabel=field("课题组",&group);
    if (editing) field("当前密码",&old);
    auto passLabel=field(editing?"新密码":"分机密码",&pass);
    auto confirmLabel=field("确认密码",&confirm);
    QLabel hint;
    hint.setObjectName("hint");
    hint.setWordWrap(true);
    form.addWidget(&hint);
    form.addWidget(&info);
    auto actions=new QHBoxLayout;
    actions->addStretch();
    actions->addWidget(&cancel);
    actions->addWidget(&submit);
    form.addLayout(actions);
    QObject::connect(&cancel,&QPushButton::clicked,&dlg,&QDialog::reject);
    bool loading=editing, busy=false;
    AccountResult result;
    auto render=[&]{
        const bool password=editing && tabs.currentIndex()==1;
        if (editing) photo.setVisible(!password);
        nameLabel->setVisible(!password);
        name.setVisible(!password);
        groupLabel->setVisible(!password);
        group.setVisible(!password);
        passLabel->setVisible(!editing || password);
        confirmLabel->setVisible(!editing || password);
        pass.setVisible(!editing || password);
        confirm.setVisible(!editing || password);
        hint.setText(password?"保存后需要使用新密码重新登录。可用符号 ! @ # . _ -":
                     editing?"头像、姓名和课题组在其他成员同步通讯录后可见。":"密码可使用字母、数字和符号 ! @ # . _ -");
        submit.setText(busy?(loading?"加载中…":"提交中…"):loading?"重新加载":
                       password?"确认修改":editing?"保存资料":"注册账号");
        submit.setEnabled(!busy);
        cancel.setEnabled(!busy || loading);
        tabs.setEnabled(!busy && !loading);
        for (auto w:dlg.findChildren<QLineEdit*>()) w->setEnabled(!busy && !loading);
        group.setEnabled(!busy && !loading);
        photo.setEnabled(!busy && !loading);
        dlg.adjustSize();
    };
    QObject::connect(&tabs,&QTabBar::currentChanged,&dlg,[&]{
        info.clear();
        old.clear();
        pass.clear();
        confirm.clear();
        render();
        old.setFocus();
    });
    info.setStyleSheet("color:#b33738;font-size:13px;");
    QObject::connect(&submit,&QPushButton::clicked,&dlg,[&]{
        if (busy) return;
        const bool password=editing && tabs.currentIndex()==1;
        const QString op=loading?"members":password?"change":editing?"profile":"register";
        QJsonObject request{{"op",op}};
        if (!loading) {
            if (!password) {
                if (name.text().trimmed().isEmpty()) return info.setText("请填写姓名。");
                request["name"]=name.text().trimmed();
                request["group"]=group.currentText();
                if (editing) request["avatar"]=QString::fromLatin1(pixels.toBase64());
            }
            if (editing) {
                if (old.text().isEmpty()) return info.setText("请输入当前密码。");
                request["number"]=number;
                request["old"]=old.text();
            }
            if (!editing || password) {
                if (pass.text()!=confirm.text()) return info.setText("两次输入的密码不一致。");
                if (!QRegularExpression("^(?=.*[A-Za-z])(?=.*[0-9])[A-Za-z0-9!@#._-]{10,64}$").match(pass.text()).hasMatch())
                    return info.setText("请检查密码长度和字符。");
                request["password"]=pass.text();
            }
        }
        info.clear();
        busy=true;
        render();
        requestAccount(&dlg,host,request,[&,password](QJsonObject reply,QString error){
            busy=false;
            if (!error.isEmpty()) {
                info.setText(error);
                render();
                return;
            }
            auto rows=reply["members"].toArray();
            if (loading) {
                loading=false;
                for (auto member:rows) {
                    auto row=member.toObject();
                    if (row["number"].toString()!=number) continue;
                    name.setText(row["name"].toString());
                    group.setCurrentText(row["group"].toString());
                    pixels=QByteArray::fromBase64(row["avatar"].toString().toLatin1());
                }
                if (name.text().isEmpty() && number=="1002") name.setText("林晓");
                showPhoto();
                render();
                return;
            }
            result={reply["number"].toString(),password,saveMembers(host,rows)};
            dlg.accept();
        });
    });
    render();
    if (editing) QTimer::singleShot(0,&submit,&QPushButton::click);
    if (dlg.exec()!=QDialog::Accepted) return {};
    return result;
}
}
