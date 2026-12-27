#pragma once
#include <chrono>
#include <string>
#include <cstdint>

namespace lablink {
// One instance per SIP dialog. Only the peer application's ACK confirms delivery.
class CameraState {
    using Clock = std::chrono::steady_clock;
    unsigned local = 0, remote = 0;
    bool enabled = true, pending = false, ackDue = false;
    Clock::time_point retry{};
    int delay = 1;
    static std::string packet(unsigned seq, bool on) {
        return "LabLink-Camera/1 " + std::to_string(seq) + (on ? " on" : " off");
    }
public:
    bool peerOff = false;
    bool unconfirmed() const { return pending && delay >= 4; }
    void retryNow() { retry = {}; }
    bool confirmed() const { return local && !pending; }
    void publish(bool on) {
        enabled = on;
        ++local;
        pending = true;
        retry = {};
        delay = 1;
    }
    void receive(const std::string& body) {
        if (body.size() > 40) return;
        if (pending && body == "ACK " + packet(local, enabled)) {
            pending = false;
            return;
        }
        const std::string prefix = "LabLink-Camera/1 ";
        if (body.compare(0,prefix.size(),prefix)) return;
        std::uint64_t seq = 0;
        for (auto i = prefix.size(); i < body.size() && body[i]>='0' && body[i]<='9'; ++i) {
            seq = seq*10 + (body[i]-'0');
            if (seq > UINT32_MAX) return;
        }
        if (!seq || seq < remote) return;
        const bool on = body == packet(unsigned(seq),true);
        if (!on && body != packet(unsigned(seq),false)) return;
        if (seq == remote && on == peerOff) return;
        remote = unsigned(seq);
        peerOff = !on;
        ackDue = true; // A duplicate means our previous ACK may have been lost.
    }
    std::string next(Clock::time_point now = Clock::now()) {
        if (ackDue) {
            ackDue = false;
            return "ACK " + packet(remote,!peerOff);
        }
        if (!pending || now < retry) return {};
        retry = now + std::chrono::seconds(delay);
        if (delay < 16) delay *= 2;
        return packet(local,enabled);
    }
};
}
