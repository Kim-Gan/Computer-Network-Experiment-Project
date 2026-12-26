#pragma once
#include <pjsua2.hpp>
#include <memory>
#include <string>

namespace lablink {
// Owned by one call. The bridge resamples both sources to its PCM clock.
// Destroy both recorders before shutting down the endpoint to finalize WAV headers.
class CallRecording {
    struct Tracks {
        pj::AudioMediaRecorder local, remote;
    };
    std::unique_ptr<Tracks> tracks;
public:
    bool active() const { return bool(tracks); }

    void start(pj::AudioMedia& mic, pj::AudioMedia& peer, bool muted,
               const std::string& directory) {
        if (active()) return;
        auto next = std::make_unique<Tracks>();
        next->local.createRecorder(directory + "/local.wav");
        next->remote.createRecorder(directory + "/remote.wav");
        // Zero the recording sink, not the shared capture device. Keep its clock running.
        if (muted) next->local.adjustRxLevel(0);
        mic.startTransmit(next->local);
        peer.startTransmit(next->remote);
        tracks = std::move(next);
    }
    void mute(bool muted) {
        if (tracks) tracks->local.adjustRxLevel(muted ? 0.f : 1.f);
    }
    void stop() { tracks.reset(); }
};
}
