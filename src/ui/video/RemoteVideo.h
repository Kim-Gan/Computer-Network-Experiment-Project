#pragma once
#include "VideoSink.h"
#include "core/CameraState.h"
#include <QElapsedTimer>

#if PJMEDIA_HAS_VIDEO
// Only the rendering sink is rebuilt. SIP, audio and the decoder stay connected.
class RemoteVideo {
    VideoSink sink;
    QElapsedTimer clock;
    unsigned revision = 0;
    bool playing = false, recovering = false, requested = false, rebuilt = false;
    void begin(bool resume) {
        sink.discard();
        recovering = resume;
        playing = requested = rebuilt = false;
        clock.start();
    }
public:
    void reset() {
        sink.reset();
        clock.invalidate();
        revision = 0;
        playing = recovering = false;
    }
    void retry() {
        sink.reset();
        begin(true);
    }
    // Returns true only while the manual retry action should be visible.
    bool update(int slot, lablink::CameraState& state, QLabel* display) {
        if (state.peerOff) {
            revision = state.peerRevision();
            sink.discard();
            clock.invalidate();
            playing = false;
            display->setText("对方已关闭摄像头");
            return false;
        }
        if (!clock.isValid() || revision != state.peerRevision()) {
            begin(revision != 0);
            revision = state.peerRevision();
        }
        if (slot<0) {
            display->setText("未协商远端视频，当前可语音通话");
            return false;
        }
        const auto elapsed = clock.elapsed();
        if (sink.attach(slot,640,480) && sink.paint(display)) {
            if (!playing) state.receivedFrame();
            playing = true;
            requested = rebuilt = false;
            clock.restart();
            return false;
        }
        if (playing && elapsed<3000) return false;
        if (playing) recovering = true;
        playing = false;
        if (!requested && elapsed>=3000) {
            state.requestFrame();
            requested = true;
        }
        if (!rebuilt && elapsed>=5000) {
            sink.reset();
            sink.attach(slot,640,480);
            state.requestFrame();
            rebuilt = true;
        }
        if (elapsed>=8000) display->setText("视频恢复失败，请重试");
        else if (elapsed>=3000) display->setText("正在尝试重新连接视频…");
        else display->setText(recovering ? "正在恢复视频…" : "正在连接视频…");
        return elapsed>=8000;
    }
};
#endif
