
// Only the thread pumping Endpoint::libHandleEvents accesses this account.
#pragma once
#include <pjsua2.hpp>

namespace lablink {
class SipAccount final : public pj::Account {
public:
    enum class State { Offline, Registering, Online, Unregistering, Failed };
    ~SipAccount() override { if (isValid()) shutdown(); }

    // One instance per login. The caller owns the Endpoint and transport.
    void login(const std::string& server, const std::string& extension,
               const std::string& password) {
        pj::AccountConfig cfg;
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
