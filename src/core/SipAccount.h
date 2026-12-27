
// Only the thread pumping Endpoint::libHandleEvents accesses this account.
#pragma once
#include "SipCall.h"
#include "ConnectionWatch.h"
#include <memory>

namespace lablink {
class SipAccount final : public pj::Account {
    BusyReplies busyReplies;
public:
    enum class State { Offline, Registering, Online, Unregistering, Failed };
    ~SipAccount() override { call.reset(); if (isValid()) shutdown(); }

    // One instance per login. The caller owns the Endpoint and transport.
    void login(const std::string& server, const std::string& extension,
               const std::string& password) {
        pj::AccountConfig cfg;
        // PJSUA withdraws the publication automatically on setRegistration(false).
        cfg.presConfig.publishEnabled = true;
        cfg.presConfig.publishQueue = true;
#if PJMEDIA_HAS_VIDEO
        cfg.videoConfig.autoTransmitOutgoing = false;
        cfg.videoConfig.autoShowIncoming = false;
#endif
        cfg.idUri = "sip:" + extension + "@" + server;
        cfg.regConfig.registrarUri = "sip:" + server + ":5060";
        target = cfg.regConfig.registrarUri;
        serverHost = server;
        cfg.regConfig.retryIntervalSec = 0;
        cfg.sipConfig.authCreds.emplace_back("digest", "*", extension, 0, password);
        state_ = State::Registering;
        try { create(cfg); }
        catch (...) { state_ = State::Failed; throw; }
    }

    ConnectionWatch watch;
    void checkNetwork() {
        const auto now = ConnectionWatch::Clock::now();
        const auto action = watch.poll(now);
        if (action == ConnectionWatch::Action::Probe) {
            pj::SendRequestParam req;
            req.method = "OPTIONS";
            req.txOption.targetUri = target;
            req.userData = reinterpret_cast<void*>(watch.probeId());
            try { sendRequest(req); }
            catch (const pj::Error&) { /* A missed probe counts at the next tick. */ }
        } else if (action == ConnectionWatch::Action::Register) {
            try { setRegistration(true); }
            catch (const pj::Error&) { watch.failed(now); }
        }
    }

    void logout() {
        state_ = State::Unregistering;
        try { setRegistration(false); }
        catch (...) { state_ = State::Failed; throw; }
    }

    std::unique_ptr<SipCall> call;
    void dial(const std::string& number, const std::string& host, bool video = false) {
        if (call || watch.offline() || state_ != State::Online) return;
        call = std::make_unique<SipCall>(*this);
        call->peer = number;
        call->video = video;
#if PJMEDIA_HAS_VIDEO
        if (video) call->cameraRelay.configure(getId(),number,serverHost);
#endif
        try { call->dial("sip:" + number + "@" + host); }
        catch (...) { call.reset(); throw; }
    }
    void onIncomingCall(pj::OnIncomingCallParam& p) override {
        try {
            if (call || watch.offline() || state_ != State::Online) {
                busyReplies.send(*this,p.callId);
                return;
            }
            auto next = std::make_unique<SipCall>(*this, p.callId);
            auto info = next->getInfo();
            next->peer = info.remoteUri;
#if PJMEDIA_HAS_VIDEO
            next->video = info.remVideoCount > 0;
            if (next->video) next->cameraRelay.configure(getId(),next->peer,serverHost);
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
    std::string target, serverHost;
    void onInstantMessage(pj::OnInstantMessageParam& msg) override {
        if (!call || !call->connected || call->ended || call->stopping) return;
        if (msg.msgBody.rfind("LabLinkRec/1 ",0)==0) {
            if (msg.contentType.substr(0,msg.contentType.find(';'))=="text/plain" &&
                msg.msgBody.size()<80 && call->controlMessages.size()<32)
                call->controlMessages.emplace_back(msg.fromUri,msg.msgBody);
            return;
        }
#if PJMEDIA_HAS_VIDEO
        call->receiveCamera(msg,false);
#endif
    }
    void onSendRequest(pj::OnSendRequestParam& result) override {
        const auto& e = result.e;
        if (e.type == PJSIP_EVENT_TSX_STATE && e.body.tsxState.type == PJSIP_EVENT_RX_MSG)
            watch.response(reinterpret_cast<std::uintptr_t>(result.userData), ConnectionWatch::Clock::now());
    }
    void onRegState(pj::OnRegStateParam& result) override {
        const bool announce = state_ == State::Registering || watch.offline();
        code_ = result.code;
        status_ = result.status;
        const auto now = ConnectionWatch::Clock::now();
        // Only previously authenticated sessions recover automatically.
        if (state_ == State::Online && (status_ != PJ_SUCCESS || code_ == 408 ||
             code_ == 429 || (code_ >= 500 && code_ < 600)) && code_ != 401 && code_ != 403) {
            watch.failed(now);
            return;
        }
        if (status_ != PJ_SUCCESS || code_ >= 300)
            state_ = State::Failed;
        else if (code_ >= 200)
            state_ = result.expiration ? State::Online : State::Offline;
        if (state_ == State::Online && code_ >= 200 && code_ < 300) {
            watch.online(now);
            if (announce) {
                pj::PresenceStatus presence{};
                presence.status = PJSUA_BUDDY_STATUS_ONLINE;
                presence.activity = PJRPID_ACTIVITY_UNKNOWN;
                try { setOnlineStatus(presence); }
                catch (const pj::Error& error) {
                    PJ_LOG(2, ("SipAccount", "Unable to announce presence: %d", error.status));
                }
            }
        }
    }
    State state_ = State::Offline;
    int code_ = 0;
    int status_ = 0;
};
}
