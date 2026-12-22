#pragma once
#include "SipAccount.h"
#include <memory>

namespace lablink {
// Construct, poll and destroy on the same thread. Destroy accounts first.
class SipEngine final {
    pj::Endpoint endpoint;
    std::unique_ptr<SipAccount> current;
public:
    explicit SipEngine(unsigned port = 5063) {
        endpoint.libCreate();
        pj::EpConfig cfg;
        cfg.uaConfig.threadCnt = 0;
        cfg.uaConfig.mainThreadOnly = true;
        cfg.logConfig.consoleLevel = 2;
        endpoint.libInit(cfg);
        pj::TransportConfig udp;
        udp.port = port;
        endpoint.transportCreate(PJSIP_TRANSPORT_UDP, udp);
        endpoint.libStart();
    }

    void login(const std::string& server, const std::string& extension,
               const std::string& password) {
        current = std::make_unique<SipAccount>();
        current->login(server, extension, password);
    }
    void logout() { if (current) current->logout(); }
    void reset() { current.reset(); }
    void poll() { endpoint.libHandleEvents(0); }
    SipAccount* account() { return current.get(); }
};
}
