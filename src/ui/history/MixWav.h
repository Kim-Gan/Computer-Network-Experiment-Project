#pragma once
#include <QtCore>
#include <QtEndian>

namespace lablink {
// Both PJSIP recorders produce PCM16 mono 16 kHz with a canonical WAV header.
inline bool mixWav(const QDir& dir) {
    QFile a(dir.filePath("local.wav")), b(dir.filePath("remote.wav"));
    if (!a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly)) return false;
    const auto format=QByteArray::fromHex("57415645666d74201000000001000100803e0000007d00000200100064617461");
    const auto ha=a.read(44), hb=b.read(44);
    auto valid=[&](QFile& f,const QByteArray& h){
        return h.size()==44 && h.startsWith("RIFF") && h.mid(8,32)==format &&
               f.size()>44 && f.size()%2==0 && qFromLittleEndian<quint32>(h.data()+40)==f.size()-44;
    };
    if (!valid(a,ha) || !valid(b,hb)) return false;
    QSaveFile out(dir.filePath("mixed.wav"));
    if (!out.open(QIODevice::WriteOnly) || out.write(a.size()>=b.size()?ha:hb)!=44) return false;
    while (!a.atEnd() || !b.atEnd()) {
        auto x=a.read(65536), y=b.read(65536);
        if (a.error() || b.error() || x.size()%2 || y.size()%2) return false;
        int len=int(qMax(x.size(),y.size()));
        if (!len) return false;
        QByteArray data(len,Qt::Uninitialized);
        for (int i=0;i<len;i+=2) {
            int l=i<x.size()?qFromLittleEndian<qint16>(x.constData()+i):0;
            int r=i<y.size()?qFromLittleEndian<qint16>(y.constData()+i):0;
            qToLittleEndian<qint16>(qint16((l+r)>>1),data.data()+i);
        }
        if (out.write(data)!=len) return false;
    }
    return out.commit();
}
}
