#pragma once
#include <chrono>
#include <string>
#include <unordered_set>

namespace lablink {
// One request at a time, owned by a single SipCall. SIP transaction
// responses never authorize recording. Only a matching application reply can.
struct RecordingConsent {
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    enum Phase { Idle, Asking, Prompt, Granted, Recording, Remote };
    Phase phase = Idle;
    std::string id;
    std::unordered_set<std::string> seen;
    Time deadline{}, pulse{};
    bool expired(Time now) const { return phase != Idle && now >= deadline; }
    void clear() { phase = Idle; id.clear(); }
    bool begin(const std::string& token, bool local, Time now) {
        if (phase != Idle || token.size()!=32 ||
            token.find_first_not_of("0123456789abcdef")!=std::string::npos ||
            !seen.insert(token).second) return false;
        id = token;
        phase = local ? Asking : Prompt;
        deadline = now + std::chrono::seconds(15);
        return true;
    }
    bool accept(Time now) {
        if (phase != Prompt || expired(now)) return false;
        phase = Granted;
        deadline = now + std::chrono::seconds(10);
        return true;
    }
    bool receive(const std::string& verb, const std::string& token, Time now) {
        if (phase==Idle || token!=id || expired(now)) return false;
        if (verb=="allow" && phase==Asking) phase=Recording;
        else if (verb=="active" && (phase==Granted || phase==Remote)) phase=Remote;
        else if (verb!="renew" || phase!=Recording) return false;
        deadline = now + std::chrono::seconds(10);
        return true;
    }
};
}
