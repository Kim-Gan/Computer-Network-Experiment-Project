#include "ui/history/LanAI.h"
#include "ui/history/MixWav.h"
#include <iostream>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    std::string code;
    std::getline(std::cin,code);
    lanai::Endpoint host;
    if (!host.parse(QString::fromStdString(code))) return 1;
    auto post=[&](lanai::Endpoint ep,QByteArray path,QByteArray body){
        QEventLoop loop;
        QByteArray result;
        lanai::request(&loop,ep,path,body,[&](QString err,QByteArray value){
            if (!err.isEmpty()) std::cerr<<err.toUtf8().constData()<<std::endl;
            result=value;
            loop.quit();
        });
        loop.exec();
        return result;
    };
    if(post(host,"health",{})!="LabLink") return 2;
    auto bad=host;
    bad.fingerprint.fill('0');
    if(!post(bad,"health",{}).isEmpty()) return 3;
    bad=host;
    bad.token.fill('0');
    if(!post(bad,"health",{}).isEmpty()) return 4;
    QDir dir(argv[1]);
    if (!lablink::mixWav(dir)) return 5;
    QFile a(dir.filePath("local.wav")),b(dir.filePath("remote.wav"));
    if(!a.open(QIODevice::ReadOnly)||!b.open(QIODevice::ReadOnly))return 6;
    QByteArray body(4,0);
    qToBigEndian<quint32>(quint32(a.size()),body.data());
    body.append(a.readAll()).append(b.readAll());
    auto text=post(host,"transcribe",body);
    if (!text.contains("我：")||!text.contains("对方："))return 7;
    if (argc>2) {
        auto notes=QJsonDocument::fromJson(post(host,"summarize",text)).object();
        if(notes["transcriptHash"].toString()!=QString::fromLatin1(QCryptographicHash::hash(text,QCryptographicHash::Sha256).toHex()))return 8;
    }
    return 0;
}
