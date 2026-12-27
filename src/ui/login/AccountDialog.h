#pragma once
#include "contacts/ContactRepository.h"
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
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
#include <QSettings>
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
    for (auto v:members) {
        auto m=v.toObject();
        auto number=m["number"].toString();
        if (!QRegularExpression("^10(0[789]|1[0-9])$").match(number).hasMatch()) continue;
        q.bindValue(0,host);
        q.bindValue(1,number);
        q.bindValue(2,m["name"].toString());
        q.bindValue(3,m["group"].toString());
        if (!q.exec()) { db.rollback(); return false; }
    }
    if (db.commit()) return true;
    db.rollback();
    return false;
}

inline QString accountDialog(QWidget* parent, QString host, QString number, QString op, QString title) {
    if (QHostAddress(host).protocol()!=QAbstractSocket::IPv4Protocol || !QSslSocket::supportsSsl()) {
        QMessageBox::warning(parent,title,"请检查服务器 IPv4 地址和 Qt TLS 插件。");
        return {};
    }
    host=QHostAddress(host).toString();
    QDialog dlg(parent);
    dlg.setWindowTitle("LabLink · "+title);
    dlg.setMinimumWidth(420);
    QFormLayout form(&dlg);
    QLineEdit id(number), name, old, pass, confirm;
    QComboBox group;
    group.addItems({"网络通信组","智能计算组","多媒体组"});
    QLabel info;
    info.setWordWrap(true);
    info.setTextFormat(Qt::PlainText);
    QPushButton submit(title);
    form.addRow("服务器",new QLabel(host));
    if (op=="register") {
        name.setMaxLength(20);
        form.addRow("姓名",&name);
        form.addRow("课题组",&group);
    } else if (op=="change") {
        form.addRow("分机号",&id);
        form.addRow("原密码",&old);
    }
    if (op!="members") {
        for (auto edit:{&old,&pass,&confirm}) edit->setEchoMode(QLineEdit::Password);
        form.addRow("新密码",&pass);
        form.addRow("再次输入",&confirm);
        form.addRow(new QLabel("10–64 位，包含字母和数字，可用 ! @ # . _ -"));
    }
    form.addRow(&info);
    form.addRow(&submit);
    QSslSocket socket;
    socket.setProxy(QNetworkProxy::NoProxy);
    socket.setPeerVerifyMode(QSslSocket::VerifyNone); // verify pinned certificate before writing
    socket.setReadBufferSize(16384);
    QTimer timer;
    timer.setSingleShot(true);
    QString result;
    bool sent=false, finished=true;
    auto fail=[&](QString msg){
        if (finished) return;
        finished=true;
        timer.stop();
        socket.abort();
        info.setText(msg);
        submit.setEnabled(true);
        for (auto w:dlg.findChildren<QLineEdit*>()) w->setEnabled(true);
        group.setEnabled(true);
    };
    auto lost=[&]{
        fail(sent ? "未收到结果，请先同步成员或用新密码登录核实。" : "连接失败，请检查账号服务和 TCP 18444。");
    };
    QObject::connect(&timer,&QTimer::timeout,&dlg,lost);
    QObject::connect(&socket,&QSslSocket::errorOccurred,&dlg,lost);
    QObject::connect(&submit,&QPushButton::clicked,&dlg,[&]{
        if (op=="register" && name.text().trimmed().isEmpty()) return info.setText("请填写姓名。");
        if (op=="change" && (old.text().isEmpty() || id.text().trimmed().isEmpty())) return info.setText("请填写分机号和原密码。");
        if (op!="members") {
            if (pass.text()!=confirm.text()) return info.setText("两次密码不一致。");
            if (!QRegularExpression("^(?=.*[A-Za-z])(?=.*[0-9])[A-Za-z0-9!@#._-]{10,64}$").match(pass.text()).hasMatch())
                return info.setText("请检查新密码长度和字符。");
        }
        finished=sent=false;
        submit.setEnabled(false);
        for (auto w:dlg.findChildren<QLineEdit*>()) w->setEnabled(false);
        group.setEnabled(false);
        info.setText("正在连接…");
        timer.start(6000);
        socket.connectToHostEncrypted(host,18444);
    });
    QObject::connect(&socket,&QSslSocket::encrypted,&dlg,[&]{
        timer.stop();
        auto cert=socket.peerCertificate();
        if (cert.isNull()) return fail("服务器没有提供证书。");
        QSettings settings("LabLink","Accounts");
        auto key="pins/"+host;
        auto digest=QString::fromLatin1(cert.digest(QCryptographicHash::Sha256).toHex());
        auto known=settings.value(key).toString();
        if (known!=digest) {
            auto prompt=(known.isEmpty()?QString("首次连接"):QString("服务器证书已变更"))+
                "，请与 Debian 窗口核对指纹前 24 位\n\n"+digest.left(24)+"\n\n完全一致才可继续。确认一致吗？";
            if (QMessageBox::question(&dlg,"核对服务器",prompt,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)
                return fail("已取消，未发送信息。");
            if (finished) return;
            settings.setValue(key,digest);
        }
        QJsonObject request{{"op",op}};
        if (op=="register") {
            request["name"]=name.text().trimmed();
            request["group"]=group.currentText();
        } else if (op=="change") {
            request["number"]=id.text().trimmed();
            request["old"]=old.text();
        }
        if (op!="members") request["password"]=pass.text();
        sent=true;
        timer.start(25000);
        info.setText("正在处理，请勿关闭…");
        socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n');
    });
    QObject::connect(&socket,&QSslSocket::readyRead,&dlg,[&]{
        if (!sent || finished || !socket.canReadLine()) return;
        auto reply=QJsonDocument::fromJson(socket.readLine()).object();
        if (!reply["ok"].toBool()) return fail(reply["error"].toString("响应异常，请核实结果。"));
        finished=true;
        timer.stop();
        result=reply["number"].toString();
        QString message=op=="members"?QString("已同步实验室成员。"):
            QString("%1成功，分机号 %2。请使用新密码登录。").arg(title,result);
        if (!saveMembers(host,reply["members"].toArray())) message+="\n本地通讯录写入失败，请稍后重新同步。";
        QMessageBox::information(&dlg,title,message);
        dlg.accept();
    });
    if (dlg.exec()!=QDialog::Accepted) result.clear();
    QObject::disconnect(&socket,nullptr,&dlg,nullptr);
    socket.abort();
    return result;
}
}
