#pragma once
#include <pjsua2.hpp>
#include "RecordingConsent.h"
#include "CameraRelay.h"
#include <string>
#include "CallProgress.h"
#include "CallRecording.h"
#include <memory>
#include <vector>
#include <algorithm>

namespace lablink {
// Account owns the call until the disconnect callback has returned.
class SipCall final : public pj::Call {
    void routeMic() {
        auto audio = getAudioMedia(-1);
        auto& mic = pj::Endpoint::instance().audDevManager().getCaptureDevMedia();
        if (muted) mic.stopTransmit(audio);
        else mic.startTransmit(audio);
    }
public:
    using pj::Call::Call;
    std::string peer;
    bool connected = false, ended = false, muted = false, audioError = false;
    bool incoming = false, stopping = false, cancelled = false;
    // Retain transient states across callbacks within a single poll.
    bool wasConnected = false, rejectedLocally = false;
    CallProgress progress;
    int code = 0;
    bool video = false, sending = true, speakerMuted = false;
    int remoteSlot = -1, encoderSlot = -1;
    unsigned mediaRevision = 0;

    RecordingConsent consent;
    std::vector<std::pair<std::string,std::string>> controlMessages;
    CallRecording recording;
    bool recordingInterrupted = false;
    int recordedSlot = -1;
    bool startRecording(const std::string& directory) {
        if (consent.phase!=RecordingConsent::Recording || consent.expired(RecordingConsent::Clock::now()) ||
            !connected || ended || stopping || audioError || recording.active()) return false;
        auto audio = getAudioMedia(-1);
        auto& mic = pj::Endpoint::instance().audDevManager().getCaptureDevMedia();
        recording.start(mic,audio,muted,directory);
        recordedSlot = audio.getPortId();
        recordingInterrupted = false;
        return true;
    }
    void interruptRecording() {
        if (!recording.active()) return;
        recording.stop();
        recordingInterrupted = true;
    }
    void dial(const std::string& uri) {
        pj::CallOpParam op(true);
        op.opt.audioCount = 1;
        op.opt.videoCount = video ? 1 : 0;
        progress.startDial(CallProgress::Clock::now());
        makeCall(uri, op);
    }
    void reply(pjsip_status_code status) {
        pj::CallOpParam op(true);
        op.statusCode = status;
        op.opt.audioCount = 1;
        op.opt.videoCount = video ? 1 : 0;
        answer(op);
        if (status >= 200) incoming = false;
        if (status >= 300) stopping = true;
    }
    void stop(bool timeout = false) {
        if (ended || stopping) return;
        using End = CallProgress::LocalEnd;
        // PJSUA can dispatch callbacks before hangup() returns.
        stopping = true;
        const auto reason = progress.established || progress.inbound ? End::Hangup :
                            timeout ? End::Timeout : End::Cancel;
        try {
            if (incoming) {
                reply(PJSIP_SC_DECLINE);
                progress.local = End::Decline;
                rejectedLocally = true;
                return;
            }
            pj::CallOpParam op;
            recording.stop();
            hangup(op);
            progress.local = reason;
            cancelled = reason == End::Cancel;
        } catch (...) {
            stopping = false;
            throw;
        }
    }
#if PJMEDIA_HAS_VIDEO
    CameraState cameraState;
    CameraRelay cameraRelay;
    bool cameraChanged = false;
    bool cameraError = false;
    unsigned startedRevision = 0;
    void receiveCamera(pj::OnInstantMessageParam& msg, bool inDialog) {
        if (!video || ended || stopping || msg.msgBody.size()>180) return;
        auto mime = msg.contentType.substr(0,msg.contentType.find_first_of("; "));
        if (pj_ansi_stricmp(mime.c_str(),"text/plain")) return;
        auto body = msg.msgBody.substr(0,msg.msgBody.find_last_not_of(" \r\n\t")+1);
        if (inDialog) cameraState.receive(body);
        cameraRelay.receive(cameraState,msg.fromUri,body);
    }
    void onInstantMessage(pj::OnInstantMessageParam& msg) override {
        receiveCamera(msg,true);
    }
    // Poll outside SIP callbacks. Never auto-reopen a camera after user opt-out.
    void pollCamera() {
        if (!video || !connected || stopping || ended) return;
        if (encoderSlot >= 0 && startedRevision != mediaRevision) {
            startedRevision = mediaRevision;
            if (sending) {
                try {
                    if (!vidStreamIsRunning(-1,PJMEDIA_DIR_ENCODING))
                        vidSetStream(PJSUA_CALL_VID_STRM_START_TRANSMIT, pj::CallVidSetStreamParam());
                } catch (const pj::Error&) { sending = false; cameraError = true; }
            }
            cameraState.publish(sending);
        }
        if (sending && encoderSlot>=0 && cameraState.keyframeDue()) {
            try { vidSetStream(PJSUA_CALL_VID_STRM_SEND_KEYFRAME, pj::CallVidSetStreamParam()); }
            catch (const pj::Error& e) { PJ_LOG(3,("Camera","Keyframe request: %d",e.status)); }
        }
        pj::SendInstantMessageParam msg;
        msg.content = cameraState.next();
        cameraRelay.poll(msg.content,cameraState.unconfirmed());
        if (msg.content.empty()) return;
        msg.contentType = "text/plain";
        try { sendInstantMessage(msg); }
        catch (const pj::Error&) { /* State retry or duplicate peer request will recover. */ }
    }
    void toggleCamera() {
        vidSetStream(sending ? PJSUA_CALL_VID_STRM_STOP_TRANSMIT :
                     PJSUA_CALL_VID_STRM_START_TRANSMIT, pj::CallVidSetStreamParam());
        sending = !sending;
        cameraChanged = true;
        cameraError = false;
        cameraState.publish(sending);
    }
#endif
    void toggleSpeaker() {
        auto audio = getAudioMedia(-1);
        auto& playback = pj::Endpoint::instance().audDevManager().getPlaybackDevMedia();
        if (speakerMuted) audio.startTransmit(playback);
        else audio.stopTransmit(playback);
        speakerMuted = !speakerMuted;
    }
    void toggleMute() {
        if (!muted) {
            try { recording.mute(true); }
            catch (const pj::Error&) { interruptRecording(); }
        }
        muted = !muted;
        try { routeMic(); }
        catch (...) { muted = !muted; interruptRecording(); throw; }
        if (!muted) {
            try { recording.mute(false); }
            catch (const pj::Error&) { interruptRecording(); }
        }
    }
    void onCallState(pj::OnCallStateParam&) override {
        try {
            auto info = getInfo();
            code = info.lastStatusCode;
            if (code == 180) progress.rang = true;
            connected = info.state == PJSIP_INV_STATE_CONFIRMED;
            if (connected) progress.confirm();
            if (connected) wasConnected = true;
            ended = info.state == PJSIP_INV_STATE_DISCONNECTED;
        } catch (const pj::Error&) { ended = !isActive(); }
        if (ended || stopping) recording.stop();
    }
    void onCallMediaState(pj::OnCallMediaStateParam&) override {
#if PJMEDIA_HAS_VIDEO
        ++mediaRevision;
        remoteSlot = encoderSlot = -1;
        pjsua_call_info info{};
        if (video && pjsua_call_get_info(getId(), &info) == PJ_SUCCESS) {
            for (unsigned i = 0; i < info.media_cnt; ++i) {
                const auto& m = info.media[i];
                if (m.type != PJMEDIA_TYPE_VIDEO || m.status != PJSUA_CALL_MEDIA_ACTIVE) continue;
                remoteSlot = m.stream.vid.dec_slot;
                if (m.dir & PJMEDIA_DIR_ENCODING) encoderSlot = m.stream.vid.enc_slot;
                break;
            }
        }
#endif
        bool sameSource = false;
        try {
            for (const auto& stream : getInfo().media) {
                if (stream.type != PJMEDIA_TYPE_AUDIO ||
                    stream.status != PJSUA_CALL_MEDIA_ACTIVE) continue;
                auto audio = getAudioMedia(stream.index);
                if (!speakerMuted)
                    audio.startTransmit(pj::Endpoint::instance().audDevManager().getPlaybackDevMedia());
                if (!muted) routeMic();
                sameSource = audio.getPortId() == recordedSlot;
                audioError = false;
                break;
            }
        } catch (const pj::Error&) { audioError = true; }
        if (!sameSource) interruptRecording();
    }
};

// Media transport setup may defer the 486 response. Destroying a pending
// pj::Call implicitly hangs it up with 603, so retain it until disconnected.
class BusyReplies {
    std::vector<std::unique_ptr<SipCall>> pending;
public:
    void send(pj::Account& account, int id) {
        pending.erase(std::remove_if(pending.begin(),pending.end(),
            [](const auto& call){ return call->ended; }),pending.end());
        auto call = std::make_unique<SipCall>(account,id);
        call->reply(PJSIP_SC_BUSY_HERE);
        pending.push_back(std::move(call));
    }
};
}
