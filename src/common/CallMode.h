#pragma once
#include <QtGlobal>

namespace lablink {
enum class CallMode { Audio, Video };
enum class SwitchResult { Accepted, Rejected, Timeout, CameraUnavailable };
struct ModeRequest {
    quint64 callId;
    quint64 requestId;
    CallMode target;
};

// A late response must not affect a newer request, even on the same call.
class ModeSwitch {
    quint64 sequence = 0;
    quint64 pending = 0;
public:
    bool active() const { return pending!=0; }
    ModeRequest begin(quint64 callId, CallMode target) {
        pending = ++sequence;
        return {callId,pending,target};
    }
    bool finish(quint64 callId,const ModeRequest& request) {
        if (!active() || callId!=request.callId || pending!=request.requestId) return false;
        cancel();
        return true;
    }
    void cancel() { pending = 0; }
};
}
