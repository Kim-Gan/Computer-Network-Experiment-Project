#pragma once
#include <chrono>
#include <optional>

namespace lablink {
struct CallProgress {
    using Clock = std::chrono::steady_clock;
    enum class LocalEnd { None, Cancel, Decline, Timeout, Hangup, Network };
    LocalEnd local = LocalEnd::None;
    bool inbound = false;
    bool established = false;
    bool rang = false;
    bool unanswered(int code) const {
        if (inbound || established) return false;
        return local == LocalEnd::Timeout ||
               (local == LocalEnd::None && rang && (code == 408 || code == 480));
    }
    std::optional<Clock::time_point> deadline;

    void startDial(Clock::time_point now) {
        deadline = now + std::chrono::seconds(30);
    }
    void confirm() {
        established = true;
        deadline.reset();
    }
    bool expired(Clock::time_point now) const {
        return deadline && !inbound && !established && local == LocalEnd::None && now >= *deadline;
    }
};
}
