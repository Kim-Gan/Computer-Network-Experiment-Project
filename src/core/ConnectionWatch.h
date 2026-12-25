#pragma once
#include <chrono>
#include <cstdint>

namespace lablink {
// Pumped by the same event loop as the account. No timer outlives a login.
class ConnectionWatch {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    enum class Action { None, Probe, Register };
    bool offline() const { return lost; }
    bool registering() const { return pending; }
    bool graceExpired(Time now) const {
        return lost && now >= since + std::chrono::seconds(15);
    }
    void online(Time now) {
        lost = pending = waiting = false;
        misses = 0;
        delay = 5;
        next = now + std::chrono::seconds(5);
    }
    void failed(Time now) {
        lose(now);
        pending = false;
        waiting = false;
        retry = now + std::chrono::seconds(delay);
        delay = delay >= 15 ? 30 : delay*2;
        next = now;
    }
    void response(std::uintptr_t id, Time now) {
        if (!waiting || id != token) return;
        waiting = false;
        misses = 0;
        if (lost && !pending && now >= retry) next = now;
    }
    std::uintptr_t probeId() const { return token; }
    Action poll(Time now) {
        if (pending || now < next) return Action::None;
        if (waiting && ++misses >= 3) lose(now);
        if (lost && now >= retry) {
            waiting = false;
            pending = true;
            return Action::Register;
        }
        next = now + std::chrono::seconds(5);
        waiting = true;
        token = ++sequence;
        return Action::Probe;
    }
private:
    void lose(Time now) {
        if (!lost) { lost = true; since = now; retry = now; }
    }
    inline static std::uintptr_t sequence = 0;
    std::uintptr_t token = 0;
    bool lost = false, pending = false, waiting = false;
    int misses = 0, delay = 5;
    Time since{}, retry{}, next{};
};
}
