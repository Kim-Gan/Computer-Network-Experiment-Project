#include "RecordingConsent.h"
#include "CallRecording.h"
#include <QCoreApplication>
#include <QDir>
#include <QUuid>
#include <algorithm>
#include <QFile>
#include <QtEndian>
#include <cmath>
#include <cstdio>

static bool checkConsent() {
    using C=lablink::RecordingConsent;
    using namespace std::chrono_literals;
    const C::Time t{};
    const std::string id(32,'a'), other(32,'b');
    C caller,peer;
    if (caller.receive("allow",id,t) || caller.begin("invalid",true,t)) return false;
    if (!caller.begin(id,true,t) || caller.begin(other,true,t) ||
        caller.receive("202",id,t) || caller.receive("allow",other,t) ||
        caller.receive("renew",id,t) || caller.phase!=C::Asking) return false;
    if (!peer.begin(id,false,t) || peer.receive("active",id,t) ||
        !peer.accept(t+1s) || !caller.receive("allow",id,t+1s) ||
        caller.receive("allow",id,t+2s) || !peer.receive("active",id,t+2s) ||
        !caller.receive("renew",id,t+3s) || caller.phase!=C::Recording ||
        peer.phase!=C::Remote || caller.expired(t+12s) || !caller.expired(t+13s) ||
        caller.receive("renew",id,t+14s)) return false;
    caller.clear();
    peer.clear();
    if (peer.begin(id,false,t) || caller.receive("allow",id,t) ||
        !caller.begin(other,true,t) || caller.receive("allow",id,t) ||
        caller.receive("allow",other,t+15s)) return false;
    return peer.begin(other,false,t) && !peer.accept(t+15s);
}


// Two independent sources, no physical microphone or FreeSWITCH required.
int main(int argc, char** argv) try {
    if (!checkConsent()) return 20;
    QCoreApplication app(argc,argv);
    QDir dir(QDir::temp().filePath("lablink-" + QUuid::createUuid().toString(QUuid::WithoutBraces)));
    if (!QDir().mkdir(dir.path())) return 1;
    struct Cleanup {
        QDir dir;
        ~Cleanup() {
            dir.remove("local.wav");
            dir.remove("remote.wav");
            QDir().rmdir(dir.path());
        }
    } cleanup{dir};
    pj::Endpoint ep;
    ep.libCreate();
    pj::EpConfig cfg;
    cfg.uaConfig.threadCnt = 0;
    cfg.logConfig.consoleLevel = 1;
    ep.libInit(cfg);
    ep.libStart();
    ep.audDevManager().setNullDev();
    pj::ToneGenerator mic, peer;
    mic.createToneGenerator();
    peer.createToneGenerator();
    pj::ToneDesc t;
    t.on_msec = 5000;
    t.freq1 = 400;
    mic.play({t},true);
    t.freq1 = 900;
    peer.play({t},true);
    lablink::CallRecording rec;
    rec.start(mic,peer,false,dir.path().toLocal8Bit().toStdString());
    pj_thread_sleep(600);
    rec.mute(true);
    pj_thread_sleep(600);
    rec.mute(false);
    pj_thread_sleep(600);
    rec.stop();
    rec.stop();
    pj_thread_sleep(200);
    int lengths[2]{};
    for (int i=0;i<2;++i) {
        QFile file(dir.filePath(i ? "remote.wav" : "local.wav"));
        if (!file.open(QIODevice::ReadOnly)) return 2;
        auto wav = file.readAll();
        int data = wav.indexOf("data");
        if (data<36 || data+8>=wav.size() || !wav.startsWith("RIFF") ||
            wav.mid(8,4)!="WAVE" || qFromLittleEndian<quint16>(wav.data()+20)!=1 ||
            qFromLittleEndian<quint16>(wav.data()+22)!=1 ||
            qFromLittleEndian<quint16>(wav.data()+34)!=16 ||
            qFromLittleEndian<quint32>(wav.data()+data+4)!=wav.size()-data-8) return 3;
        int rate = qFromLittleEndian<quint32>(wav.data()+24);
        int count = (wav.size()-data-8)/2;
        if (rate<8000 || count<rate*1.5) return 4;
        lengths[i] = count*1000/rate;
        for (int k=0;k<3;k++) {
            int crossings=0, peak=0, last=0;
            for (int j=0;j<rate/5;j++) {
                int pos = count*(2*k+1)/6-rate/10+j;
                int v=qFromLittleEndian<qint16>(wav.data()+data+8+2*pos);
                if (last<=0 && v>0) ++crossings;
                peak=std::max(peak,std::abs(v));
                last=v;
            }
            std::printf("track=%d rate=%d ms=%d Hz=%d peak=%d\n",i,rate,lengths[i],crossings*5,peak);
            if (i==0 && k==1) { if (peak) return 5; }
            else if (std::abs(crossings*5-(i?900:400))>15) return 6;
        }
    }
    return std::abs(lengths[0]-lengths[1])>40 ? 7 : 0;
} catch (const pj::Error& e) {
    std::fprintf(stderr,"%s\n",e.info().c_str());
    return 8;
}
