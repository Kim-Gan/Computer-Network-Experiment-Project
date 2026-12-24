
// Only the thread pumping Endpoint::libHandleEvents accesses this account.
#pragma once
#include "SipCall.h"
#include <memory>

namespace lablink {
class SipAccount final : public pj::Account {
public:
    enum class State { Offline, Registering, Online, Unregistering, Failed };
    ~SipAccount() override { call.reset(); if (isValid()) shutdown(); }

    // One instance per login. The caller owns the Endpoint and transport.
    void login(const std::string& server, const std::string& extension,
               const std::string& password) {
        pj::AccountConfig cfg;
#if PJMEDIA_HAS_VIDEO
        cfg.videoConfig.autoTransmitOutgoing = true;
        cfg.videoConfig.autoShowIncoming = false;
#endif
        cfg.idUri = "sip:" + extension + "@" + server;
        cfg.regConfig.registrarUri = "sip:" + server + ":5060";
        cfg.regConfig.retryIntervalSec = 0;
        cfg.sipConfig.authCreds.emplace_back("digest", "*", extension, 0, password);
        state_ = State::Registering;
        try { create(cfg); }
        catch (...) { state_ = State::Failed; throw; }
    }

    void logout() {
        state_ = State::Unregistering;
        try { setRegistration(false); }
        catch (...) { state_ = State::Failed; throw; }
    }

    std::unique_ptr<SipCall> call;
    void dial(const std::string& number, const std::string& host, bool video = false) {
        if (call || state_ != State::Online) return;
        call = std::make_unique<SipCall>(*this);
        call->peer = number;
        call->video = video;
        try { call->dial("sip:" + number + "@" + host); }
        catch (...) { call.reset(); throw; }
    }
    void onIncomingCall(pj::OnIncomingCallParam& p) override {
        try {
            auto next = std::make_unique<SipCall>(*this, p.callId);
            if (call || state_ != State::Online) {
                next->reply(PJSIP_SC_BUSY_HERE);
                return;
            }
            auto info = next->getInfo();
            next->peer = info.remoteUri;
#if PJMEDIA_HAS_VIDEO
            next->video = info.remVideoCount > 0;
#endif
            next->progress.inbound = true;
            next->incoming = true;
            next->reply(PJSIP_SC_RINGING);
            call = std::move(next);
        } catch (const pj::Error&) {
            pjsua_call_answer(p.callId, 500, nullptr, nullptr);
        }
    }
    State state() const { return state_; }
    int sipCode() const { return code_; }
    int status() const { return status_; }

private:
    void onRegState(pj::OnRegStateParam& result) override {
        code_ = result.code;
        status_ = result.status;
        if (status_ != PJ_SUCCESS || code_ >= 300)
            state_ = State::Failed;
        else if (code_ >= 200)
            state_ = result.expiration ? State::Online : State::Offline;
    }
    State state_ = State::Offline;
    int code_ = 0;
    int status_ = 0;
};
}
