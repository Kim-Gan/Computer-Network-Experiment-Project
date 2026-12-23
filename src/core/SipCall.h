#pragma once
#include <pjsua2.hpp>
#include <string>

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
    int code = 0;
    bool video = false, sending = true;
    int remoteSlot = -1, encoderSlot = -1;
    unsigned mediaRevision = 0;

    void dial(const std::string& uri) {
        pj::CallOpParam op(true);
        op.opt.audioCount = 1;
        op.opt.videoCount = video ? 1 : 0;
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
    void stop() {
        if (ended || stopping) return;
        // PJSUA can dispatch callbacks before hangup() returns.
        stopping = true;
        const bool pending = !connected;
        try {
            if (incoming) { reply(PJSIP_SC_BUSY_HERE); return; }
            pj::CallOpParam op;
            hangup(op);
            cancelled = pending;
        } catch (...) {
            stopping = false;
            throw;
        }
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
