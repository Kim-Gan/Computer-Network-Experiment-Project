#pragma once
#include <pjsua2.hpp>
#include <functional>
#include <cstdint>

namespace lablink {
class MessageAccount : public pj::Account {
public:
    std::function<void(const std::string&,const std::string&)> received;
    std::function<void(std::uintptr_t,int)> result;
    void sendText(const std::string& uri,const std::string& text,std::uintptr_t id) {
        pj::BuddyConfig cfg;
        cfg.uri=uri;
        cfg.subscribe=false;
        pj::Buddy peer;
        peer.create(*this,cfg);
        pj::SendInstantMessageParam msg;
        msg.contentType="text/plain";
        msg.content=text;
        msg.userData=reinterpret_cast<void*>(id);
        peer.sendInstantMessage(msg);
    }
private:
    void onInstantMessage(pj::OnInstantMessageParam& p) override {
        if (received && p.contentType.substr(0,p.contentType.find(';'))=="text/plain")
            received(p.fromUri,p.msgBody);
    }
    void onInstantMessageStatus(pj::OnInstantMessageStatusParam& p) override {
        if (result) result(reinterpret_cast<std::uintptr_t>(p.userData),p.code);
    }
};
}
