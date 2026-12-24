#pragma once
#include <pjsua2.hpp>
#include <string>
#include "CallProgress.h"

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
    bool incoming = false, stopping = false;
    CallProgress progress;
    int code = 0;
    bool video = false, sending = true;
    int remoteSlot = -1, encoderSlot = -1;
    unsigned mediaRevision = 0;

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
        if (incoming) {
            reply(PJSIP_SC_DECLINE);
            progress.local = End::Decline;
            return;
        }
        // hangup() may synchronously change connected and code.
        const auto reason = progress.established || progress.inbound ? End::Hangup :
                            timeout ? End::Timeout : End::Cancel;
        pj::CallOpParam op;
        hangup(op);
        progress.local = reason;
        stopping = true;
    }
#if PJMEDIA_HAS_VIDEO
    void toggleVideoSending() {
        vidSetStream(sending ? PJSUA_CALL_VID_STRM_STOP_TRANSMIT :
                     PJSUA_CALL_VID_STRM_START_TRANSMIT, pj::CallVidSetStreamParam());
        sending = !sending;
    }
#endif
    void toggleMute() {
        muted = !muted;
        try { routeMic(); }
        catch (...) { muted = !muted; throw; }
    }
    void onCallState(pj::OnCallStateParam&) override {
        try {
            auto info = getInfo();
            code = info.lastStatusCode;
            connected = info.state == PJSIP_INV_STATE_CONFIRMED;
            if (connected) progress.confirm();
            ended = info.state == PJSIP_INV_STATE_DISCONNECTED;
        } catch (const pj::Error&) { ended = !isActive(); }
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
                encoderSlot = m.stream.vid.enc_slot;
                break;
            }
        }
#endif
        try {
            for (const auto& stream : getInfo().media) {
                if (stream.type != PJMEDIA_TYPE_AUDIO ||
                    stream.status != PJSUA_CALL_MEDIA_ACTIVE) continue;
                auto audio = getAudioMedia(stream.index);
                audio.startTransmit(pj::Endpoint::instance().audDevManager().getPlaybackDevMedia());
                if (!muted) routeMic();
                audioError = false;
                break;
            }
        } catch (const pj::Error&) { audioError = true; }
    }
};
}
