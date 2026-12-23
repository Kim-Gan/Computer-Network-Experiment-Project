#include "SipCall.h"
#include "ui/video/VideoSink.h"
#include <QApplication>
#include <QElapsedTimer>
#include <memory>
#include <cstdio>

#if PJMEDIA_HAS_VIDEO
namespace {
struct LoopAccount final : pj::Account {
    lablink::BusyReplies busyReplies;
    std::unique_ptr<lablink::SipCall> incoming;
    void onIncomingCall(pj::OnIncomingCallParam& p) override {
        if (incoming) {
            busyReplies.send(*this,p.callId);
            return;
        }
        incoming = std::make_unique<lablink::SipCall>(*this,p.callId);
        incoming->incoming = true;
        incoming->video = incoming->getInfo().remVideoCount > 0;
        incoming->reply(PJSIP_SC_RINGING);
    }
};

bool hasColor(QLabel& label) {
    auto image = label.pixmap().toImage();
    for (int x = 0; x < image.width(); x += 8)
        if (image.pixelColor(x,image.height()/2).saturation() > 100) return true;
    return false;
}
}

int main(int argc, char** argv) try {
    QApplication app(argc,argv);
    const bool camera = app.arguments().contains("--camera");
    const bool remoteHangup = app.arguments().contains("--remote-hangup");
    pj::Endpoint ep;
    ep.libCreate();
    pj::EpConfig cfg;
    cfg.uaConfig.threadCnt = 0;
    cfg.uaConfig.mainThreadOnly = true;
    ep.libInit(cfg);
    pj::TransportConfig udp;
    udp.boundAddress = "127.0.0.1";
    udp.port = 0;
    auto transport = ep.transportCreate(PJSIP_TRANSPORT_UDP,udp);
    ep.libStart();
    ep.audDevManager().setNullDev();
    pj::AccountConfig ac;
    ac.idUri = "sip:loop@127.0.0.1";
    ac.mediaConfig.transportConfig.boundAddress = "127.0.0.1";
    ac.videoConfig.autoTransmitOutgoing = true;
    for (unsigned i = 0; i < pjsua_vid_dev_count(); ++i) {
        pjmedia_vid_dev_info dev{};
        if (pjsua_vid_dev_get_info(i,&dev) == PJ_SUCCESS &&
            (camera ? (std::string(dev.driver) == "dshow" && (dev.dir & PJMEDIA_DIR_CAPTURE)) :
                      std::string(dev.name) == "Colorbar generator")) {
            ac.videoConfig.defaultCaptureDevice = i;
            break;
        }
    }
    if (ac.videoConfig.defaultCaptureDevice < 0) return 2;
    LoopAccount account;
    account.create(ac,true);
    auto runCall = [&](bool hangupFromPeer, bool checkResponses, bool video) -> int {
        lablink::SipCall outgoing(account);
        outgoing.video = video;
        auto& peer = account.incoming;
        auto wait = [&](auto done) {
            QElapsedTimer time;
            time.start();
            while (time.elapsed() < 8000) {
                ep.libHandleEvents(10);
                app.processEvents();
                if (done()) return true;
            }
            return false;
        };
        const auto uri = "sip:loop@" + ep.transportGetInfo(transport).localName;
        outgoing.dial(uri);
        if (!wait([&]{ return peer && peer->video==video; })) return 3;
        if (checkResponses) {
            lablink::SipCall second(account);
            second.video = video;
            second.dial(uri);
            if (!wait([&]{ return second.ended; })) return 10;
            if (outgoing.ended || !peer->incoming) return 11;
            peer->stop();
            if (!wait([&]{ return peer->ended && outgoing.ended; })) return 12;
            std::printf("SIP %s: busy=%d decline=%d localReject=%d\n",
                        video ? "video" : "audio",second.code,outgoing.code,peer->rejectedLocally);
            return second.code==486 && outgoing.code==603 && peer->rejectedLocally ? 0 : 13;
        }
        peer->reply(PJSIP_SC_OK);
        if (!wait([&]{ return peer->connected && outgoing.connected &&
            peer->remoteSlot >= 0 && outgoing.remoteSlot >= 0; })) return 4;
        VideoSink rx, tx, local;
        QLabel a,b,c;
        if (!rx.attach(peer->remoteSlot,640,480) || !tx.attach(outgoing.remoteSlot,640,480))
            return 5;
        bool ok = wait([&]{
            pjsua_vid_conf_port_info info{};
            if (pjsua_vid_conf_get_port_info(outgoing.encoderSlot,&info) == PJ_SUCCESS &&
                info.transmitter_cnt) local.attach(info.transmitters[0],320,240);
            rx.paint(&a);
            tx.paint(&b);
            local.paint(&c);
            if (camera) return !a.pixmap().isNull() && !b.pixmap().isNull() && !c.pixmap().isNull();
            return hasColor(a) && hasColor(b) && hasColor(c);
        });
        std::printf("Qt color frames: incoming=%d outgoing=%d preview=%d\n",
                    hasColor(a),hasColor(b),hasColor(c));
        outgoing.toggleVideoSending();
        bool paused = !outgoing.vidStreamIsRunning(-1,PJMEDIA_DIR_ENCODING);
        outgoing.toggleVideoSending();
        bool resumed = outgoing.vidStreamIsRunning(-1,PJMEDIA_DIR_ENCODING);
        auto& caller = hangupFromPeer ? *peer : outgoing;
        if (!hangupFromPeer) {
            tx.reset();
            local.reset();
        }
        caller.stop();
        caller.stop();
        if (!wait([&]{return outgoing.ended && peer->ended;})) return 6;
        rx.reset();
        tx.reset();
        local.reset();
        if (!paused || !resumed) return 9;
        return ok ? 0 : 7;
    };
    if (!camera) {
        for (bool video : {false,true}) {
            int result = runCall(false,true,video);
            if (result) return result;
            account.incoming.reset();
        }
    }
    const int calls = app.arguments().contains("--repeat") ? 6 : 1;
    for (int i = 0; i < calls; ++i) {
        int result = runCall(remoteHangup != (i % 2 != 0),false,true);
        if (result) return result;
        account.incoming.reset();
        std::printf("Hangup %d complete\n", i + 1);
    }
    return 0;
} catch (const pj::Error& error) {
    std::fprintf(stderr,"%s\n",error.info().c_str());
    return 8;
}
#endif
