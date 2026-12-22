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

    void dial(const std::string& uri) {
        pj::CallOpParam op(true);
        op.opt.audioCount = 1;
        op.opt.videoCount = 0;
        makeCall(uri, op);
    }
    void reply(pjsip_status_code status) {
        pj::CallOpParam op(true);
        op.statusCode = status;
        op.opt.audioCount = 1;
        op.opt.videoCount = 0;
        answer(op);
        if (status >= 200) incoming = false;
        if (status >= 300) stopping = true;
    }
    void stop() {
        if (ended || stopping) return;
        if (incoming) { reply(PJSIP_SC_BUSY_HERE); return; }
        pj::CallOpParam op;
        hangup(op);
        cancelled = !connected;
        stopping = true;
    }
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
