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
