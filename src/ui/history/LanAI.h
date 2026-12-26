#pragma once
#include <QtNetwork/QSslSocket>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QSslCertificate>
#include <QtCore>
#include <functional>

namespace lanai {
struct Endpoint {
    QString ip;
    QByteArray fingerprint, token;
    bool parse(const QString& code) {
        auto parts=code.trimmed().split(':');
        static const QRegularExpression hex("^[a-f0-9]{64}:[a-f0-9]{40}$");
        if (parts.size()!=4 || parts[1]!="18443" || !hex.match(parts[2]+":"+parts[3]).hasMatch()) return false;
        QHostAddress a(parts[0]);
        if (a.protocol()!=QAbstractSocket::IPv4Protocol ||
            !(a.isInSubnet(QHostAddress("10.0.0.0"),8) || a.isInSubnet(QHostAddress("172.16.0.0"),12)
            || a.isInSubnet(QHostAddress("192.168.0.0"),16) || a==QHostAddress::LocalHost)) return false;
        ip=a.toString();
        fingerprint=parts[2].toLatin1();
        token=parts[3].toLatin1();
        return true;
    }
};

// The pairing code pins an ephemeral certificate before sending any HTTP data.
inline QSslSocket* request(QObject* owner, Endpoint ep, QByteArray action, QByteArray body,
                          std::function<void(QString,QByteArray)> callback) {
    auto s=new QSslSocket(owner);
    s->setProxy(QNetworkProxy::NoProxy);
    s->setPeerVerifyMode(QSslSocket::VerifyNone);
    s->setProtocol(QSsl::TlsV1_2OrLater);
    auto done=std::make_shared<bool>(false);
    auto finish=[s,done,callback](QString error,QByteArray result={}){
        if (*done) return;
        *done=true;
        s->abort();
        s->deleteLater();
        callback(error,result);
    };
    QObject::connect(s,&QSslSocket::encrypted,s,[=]{
        auto cert=s->peerCertificate();
        if (cert.isNull() || cert.digest(QCryptographicHash::Sha256).toHex()!=ep.fingerprint ||
            cert.expiryDate()<QDateTime::currentDateTimeUtc())
            return finish("服务证书已变化或过期，请重新配对。");
        s->write("POST /"+action+" HTTP/1.0\r\nHost: "+ep.ip.toLatin1()+":18443\r\nAuthorization: Bearer "+
                 ep.token+"\r\nContent-Type: application/octet-stream\r\nContent-Length: "+
                 QByteArray::number(body.size())+"\r\n\r\n");
        s->write(body);
    });
    auto buf=std::make_shared<QByteArray>();
    QObject::connect(s,&QSslSocket::readyRead,s,[=]{
        buf->append(s->readAll());
        if (buf->size()>4*1024*1024) return finish("服务响应过大。");
        auto end=buf->indexOf("\r\n\r\n");
        if (end<0) return;
        auto header=buf->left(end);
        int status=header.split(' ').value(1).toInt();
        if (status!=200) return finish(status==403 ? "连接码失效，请重新配对。" :
            status==429 ? "服务正在处理其他任务，请稍后重试。" :
            status==413 ? "片段过长，请使用更短的录音。" : "处理失败，请检查主机模型、Ollama 和片段长度。");
        auto m=QRegularExpression("(?i)Content-Length: (\\d+)").match(QString::fromLatin1(header));
        if (!m.hasMatch()) return finish("响应格式错误。");
        auto size=m.captured(1).toLongLong();
        if (buf->size()-end-4==size) finish({},buf->mid(end+4));
    });
    QObject::connect(s,&QSslSocket::disconnected,s,[=]{ finish("连接已中断，未收到完整结果。"); });
    QObject::connect(s,&QSslSocket::errorOccurred,s,[=](auto){
        finish("无法连接局域网 AI，请检查主机服务、地址、防火墙及 Qt TLS 支持。");
    });
    QTimer::singleShot(10000,s,[=]{ if(!s->isEncrypted()) finish("连接超时，请检查主机和网络。"); });
    QTimer::singleShot(600000,s,[=]{ finish("处理超时。"); });
    QTimer::singleShot(0,s,[=]{ s->connectToHostEncrypted(ep.ip,18443); });
    return s;
}
}
