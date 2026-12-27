#include "SipCall.h"
#include "media/DeviceManager.h"
#include "contacts/PresenceMonitor.h"
#include "ui/video/RemoteVideo.h"
#include <QApplication>
#include <QElapsedTimer>
#include <memory>
#include <cstdio>

#if PJMEDIA_HAS_VIDEO
namespace {
struct RelayAccount final : pj::Account {
    lablink::CameraRelay relay;
    lablink::CameraState state;
    void onInstantMessage(pj::OnInstantMessageParam& msg) override {
        relay.receive(state,msg.fromUri,msg.msgBody);
    }
    void poll() {
        auto packet = state.next();
        relay.poll(packet,state.unconfirmed());
    }
    ~RelayAccount() override { if (isValid()) shutdown(); }
};

// Drop all in-dialog packets. Only standalone SIP MESSAGE can reach the peer.
bool checkRelay(pj::Endpoint& ep,const std::string& host) {
    RelayAccount a,b;
    pj::AccountConfig cfg;
    cfg.idUri = "sip:1001@"+host;
    a.create(cfg);
    cfg.idUri = "sip:1002@"+host;
    b.create(cfg);
    a.relay.configure(a.getId(),"1002",host);
    b.relay.configure(b.getId(),"\"Caller\" <sip:1001@"+host+">",host);
    for (bool on : {false,true}) {
        a.state.publish(on);
        QElapsedTimer clock;
        clock.start();
        while (!a.state.confirmed() && clock.elapsed()<5000) {
            a.poll();
            b.poll();
            ep.libHandleEvents(10);
        }
        if (!a.state.confirmed() || b.state.peerOff==on) return false;
    }
    return true;
}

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
    if (!checkRelay(ep,ep.transportGetInfo(transport).localName)) return 37;
    pj::AccountConfig ac;
    ac.idUri = "sip:loop@127.0.0.1";
    ac.mediaConfig.transportConfig.boundAddress = "127.0.0.1";
    ac.videoConfig.autoTransmitOutgoing = false;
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
    if (!camera) {
        using namespace lablink;
        PresenceMonitor monitor;
        if (!PresenceMonitor::activeDialog("confirmed") || !PresenceMonitor::activeDialog("early") ||
            PresenceMonitor::activeDialog("terminated")) return 31;
        auto before = pjsua_get_buddy_count();
        monitor.start(account,QString::fromStdString(ep.transportGetInfo(transport).localName),
                      "1001",{"1001","1002","1002","invalid"});
        if (pjsua_get_buddy_count()!=before+2) return 32;
        Presence observed = Presence::Unknown;
        for (auto expected : {Presence::Online,Presence::Busy,Presence::Offline,Presence::Online}) {
            pj::PresenceStatus state;
            state.status = expected==Presence::Offline ? PJSUA_BUDDY_STATUS_OFFLINE : PJSUA_BUDDY_STATUS_ONLINE;
            state.activity = expected==Presence::Busy ? PJRPID_ACTIVITY_BUSY : PJRPID_ACTIVITY_UNKNOWN;
            state.note = expected==Presence::Busy ? "Busy" : "";
            account.setOnlineStatus(state);
            QElapsedTimer timeout;
            timeout.start();
            while (timeout.elapsed()<3000 && observed!=expected) {
                ep.libHandleEvents(10);
                monitor.refresh([&](const QString& id,Presence p){ if (id=="1002") observed=p; });
            }
            std::printf("Presence expected=%d observed=%d\n",int(expected),int(observed));
            if (observed!=expected) return 33;
        }
        monitor.clear();
        if (pjsua_get_buddy_count()!=before) return 34;
        lablink::DeviceManager devices;
        // Apply the same preference path as the client, using synthetic media.
        for (int id : {int(PJMEDIA_VID_DEFAULT_CAPTURE_DEV),int(ac.videoConfig.defaultCaptureDevice)}) {
            if (!devices.apply(account.getId(),PJSUA_SND_NULL_DEV,PJSUA_SND_NULL_DEV,id).isEmpty())
                return 22;
        }
        QLabel display;
        for (int attempt=0;attempt<2;++attempt) {
            display.clear();
            if (!devices.startCamera(ac.videoConfig.defaultCaptureDevice).isEmpty()) return 20;
            QElapsedTimer timeout;
            timeout.start();
            while (!hasColor(display) && timeout.elapsed()<3000) {
                ep.libHandleEvents(10);
                devices.paint(&display);
            }
            devices.stop();
            if (!hasColor(display)) return 21;
        }
        std::printf("Device preview: two start/stop cycles passed\n");
    }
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
                outgoing.pollCamera();
                if (peer) peer->pollCamera();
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
        RemoteVideo rx, tx;
        VideoSink local;
        QLabel a,b,c;
        auto render = [&]{
            tx.update(outgoing.remoteSlot,outgoing.cameraState,&b);
            return rx.update(peer->remoteSlot,peer->cameraState,&a);
        };
        bool ok = wait([&]{
            pjsua_vid_conf_port_info info{};
            if (pjsua_vid_conf_get_port_info(outgoing.encoderSlot,&info) == PJ_SUCCESS &&
                info.transmitter_cnt) local.attach(info.transmitters[0],320,240);
            render();
            local.paint(&c);
            if (camera) return !a.pixmap().isNull() && !b.pixmap().isNull() && !c.pixmap().isNull();
            return hasColor(a) && hasColor(b) && hasColor(c);
        });
        std::printf("Qt color frames: incoming=%d outgoing=%d preview=%d\n",
                    hasColor(a),hasColor(b),hasColor(c));
        const int audio = outgoing.getAudioMedia(-1).getPortId();
        auto routed = [](int from, int to) {
            pjsua_conf_port_info info{};
            if (pjsua_conf_get_port_info(from,&info)!=PJ_SUCCESS) return false;
            for (unsigned i=0;i<info.listener_cnt;++i)
                if (info.listeners[i]==to) return true;
            return false;
        };
        if (!wait([&]{return routed(audio,0) && routed(0,audio);})) return 23;
        outgoing.toggleSpeaker();
        if (!wait([&]{return !routed(audio,0) && routed(0,audio);})) return 24;
        outgoing.toggleMute();
        if (!wait([&]{return !routed(audio,0) && !routed(0,audio);})) return 25;
        outgoing.toggleSpeaker();
        if (!wait([&]{return routed(audio,0) && !routed(0,audio);})) return 26;
        outgoing.toggleMute();
        if (!wait([&]{return routed(audio,0) && routed(0,audio);})) return 27;
        std::puts("Speaker and microphone routes independent");
        local.reset();
        outgoing.toggleCamera();
        bool paused = !outgoing.vidStreamIsRunning(-1,PJMEDIA_DIR_ENCODING);
        if (!wait([&]{
            pjsua_vid_conf_port_info info{};
            return pjsua_vid_conf_get_port_info(outgoing.encoderSlot,&info)==PJ_SUCCESS &&
                   !info.transmitter_cnt && outgoing.vidStreamIsRunning(-1,PJMEDIA_DIR_DECODING);
        })) return 28;
        b.clear();
        if (!wait([&]{
            render();
            return peer->cameraState.peerOff && a.pixmap().isNull() && outgoing.cameraState.confirmed() &&
                !b.pixmap().isNull() && routed(audio,0) && routed(0,audio);
        })) return 35;
        // Both loopback endpoints share a device. Release the last owner as well.
        peer->toggleCamera();
        if (!wait([&]{return !pjsua_vid_dev_is_active(ac.videoConfig.defaultCaptureDevice);})) return 29;
        if (!wait([&]{render(); return outgoing.cameraState.peerOff && b.pixmap().isNull();})) return 38;
        outgoing.toggleCamera();
        peer->toggleCamera();
        c.clear();
        if (!wait([&]{
            pjsua_vid_conf_port_info info{};
            if (pjsua_vid_conf_get_port_info(outgoing.encoderSlot,&info)==PJ_SUCCESS &&
                info.transmitter_cnt && local.attach(info.transmitters[0],320,240)) local.paint(&c);
            return camera ? !c.pixmap().isNull() : hasColor(c);
        })) return 30;
        a.clear();
        if (!wait([&]{
            render();
            return !peer->cameraState.peerOff && outgoing.cameraState.confirmed() &&
                !outgoing.cameraState.peerOff && peer->cameraState.confirmed() && !a.pixmap().isNull()
                && outgoing.cameraState.frameConfirmed() && peer->cameraState.frameConfirmed();
        })) return 36;
        std::puts("Camera released and fresh preview received");
        local.reset();
        if (!camera) {
            for (int hold : {250, 500, 9000}) {
                outgoing.toggleCamera();
                if (!wait([&]{render(); return peer->cameraState.peerOff && a.pixmap().isNull();})) return 39;
                QElapsedTimer off;
                off.start();
                while (off.elapsed()<hold) {
                    ep.libHandleEvents(10);
                    outgoing.pollCamera();
                    peer->pollCamera();
                    if (render() || !a.pixmap().isNull()) return 40;
                }
                outgoing.toggleCamera();
                if (!wait([&]{
                    render();
                    return hasColor(a) && outgoing.cameraState.frameConfirmed() &&
                        routed(audio,0) && routed(0,audio);
                })) return 41;
            }
            // Simulate a media outage without a camera-off signal.
            outgoing.vidSetStream(PJSUA_CALL_VID_STRM_STOP_TRANSMIT,pj::CallVidSetStreamParam());
            QElapsedTimer outage;
            outage.start();
            while (!render() && outage.elapsed()<11000) {
                ep.libHandleEvents(10);
                peer->pollCamera();
                outgoing.pollCamera();
            }
            if (outage.elapsed()<8000 || outage.elapsed()>=11000 || peer->cameraState.peerOff) return 42;
            rx.retry();
            peer->cameraState.requestFrame();
            outgoing.vidSetStream(PJSUA_CALL_VID_STRM_START_TRANSMIT,pj::CallVidSetStreamParam());
            if (!wait([&]{return !render() && hasColor(a);})) return 43;
        }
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
