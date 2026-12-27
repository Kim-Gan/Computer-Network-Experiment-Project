#pragma once
#include <pjsua2.hpp>
#include <QImage>
#include <QLabel>
#include <QMutex>

#if PJMEDIA_HAS_VIDEO
// PJMEDIA may finish removing a port after the dialog closes. Only the
// bridge's final reference releases the mailbox and its private pool.
class VideoSink {
    struct Mailbox {
        pjmedia_port port{};
        pj_pool_t* pool = nullptr;
        QMutex lock;
        QImage frame;
        static pj_status_t put(pjmedia_port* p, pjmedia_frame* f) {
            auto* box = static_cast<Mailbox*>(p->port_data.pdata);
            auto size = p->info.fmt.det.vid.size;
            if (f->type == PJMEDIA_FRAME_TYPE_VIDEO && f->buf &&
                f->size >= size.w * size.h * 4) {
                QImage view(static_cast<const uchar*>(f->buf), size.w, size.h,
                            size.w * 4, QImage::Format_RGB32);
                QMutexLocker guard(&box->lock);
                box->frame = view.copy();
            }
            return PJ_SUCCESS;
        }
        static pj_status_t destroy(pjmedia_port* p) {
            auto* box = static_cast<Mailbox*>(p->port_data.pdata);
            pj_pool_release(box->pool);
            delete box;
            return PJ_SUCCESS;
        }
    };
    Mailbox* box = nullptr;
    int slot = -1;
public:
    VideoSink() = default;
    VideoSink(const VideoSink&) = delete;
    VideoSink& operator=(const VideoSink&) = delete;
    ~VideoSink() { reset(); }
    void reset() {
        if (!box) return;
        if (slot >= 0) pjsua_vid_conf_remove_port(slot);
        pjmedia_port_destroy(&box->port);
        slot = -1;
        box = nullptr;
    }
    bool attach(int source, unsigned width, unsigned height) {
        if (box) return true;
        if (source < 0) return false;
        box = new Mailbox;
        box->pool = pjsua_pool_create("qtvideo", 2048, 2048);
        if (!box->pool) { delete box; box = nullptr; return false; }
        auto& port = box->port;
        port.port_data.pdata = box;
        port.put_frame = Mailbox::put;
        port.on_destroy = Mailbox::destroy;
        pjmedia_format fmt;
        pjmedia_format_init_video(&fmt, PJMEDIA_FORMAT_BGRA, width, height, 20, 1);
        pj_str_t name;
        pj_strdup2(box->pool, &name, "Qt video");
        pjmedia_port_info_init2(&port.info, &name, PJMEDIA_SIG_CLASS_PORT_VID('Q','T'),
                                PJMEDIA_DIR_RENDER, &fmt);
        if (pjsua_vid_conf_add_port(box->pool, &port, nullptr, &slot) != PJ_SUCCESS ||
            pjsua_vid_conf_connect(source, slot, nullptr) != PJ_SUCCESS) {
            reset();
            return false;
        }
        return true;
    }
    void discard() {
        if (!box) return;
        QMutexLocker guard(&box->lock);
        box->frame = QImage();
    }
    bool paint(QLabel* target) {
        if (!box) return false;
        QImage image;
        {
            QMutexLocker guard(&box->lock);
            image.swap(box->frame);
        }
        if (!image.isNull())
            target->setPixmap(QPixmap::fromImage(image).scaled(target->contentsRect().size(),
                              Qt::KeepAspectRatio, Qt::SmoothTransformation));
        return !image.isNull();
    }
};
#endif
