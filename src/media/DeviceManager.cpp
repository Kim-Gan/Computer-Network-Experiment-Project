#include "DeviceManager.h"
#include "ui/video/VideoSink.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QRegularExpression>
#include <atomic>

namespace lablink {
Device recommendDevice(DeviceKind kind, const QList<Device>& items) {
    const bool output = kind==DeviceKind::Speaker;
    Device best{output ? PJMEDIA_AUD_DEFAULT_PLAYBACK_DEV : PJMEDIA_AUD_DEFAULT_CAPTURE_DEV,
                output ? "系统默认输出" : "系统默认",automaticDevice};
    // Respect the current output route, including headphones.
    if (output) return best;
    static const QRegularExpression virtualDevice(
        R"(virtual|虚拟|虛擬|\b(obs|cable|loopback)\b|回环|回送|colorbar)");
    static const QRegularExpression infrared(
        R"(infrared|infra.red|红外|紅外|depth|深度|(?<![a-z])ir(?![a-z])|ircamera)");
    static const QRegularExpression mix(
        R"(stereo[ _-]*mix|立体声混音|立體聲混音|what u hear|line[ _-]*in\b|线路输入)");
    int highest = 0;
    for (const auto& d : items) {
        const QString name = d.name.toLower();
        if (name.contains(virtualDevice)) continue;
        int score = 0;
        if (kind==DeviceKind::Camera) {
            if (name.contains(infrared)) continue;
            if (name.contains("webcam") || name.contains("摄像头") || name.contains("camera")) score += 40;
            if (name.contains("rgb") || name.contains("hd") || name.contains("高清")) score += 20;
            if (name.contains("integrated") || name.contains("内置")) score += 10;
        } else {
            if (name.contains(mix)) continue;
            if (name.contains("microphone") || name.contains("麦克风") ||
                name.contains("麥克風") || name.contains("mic ") || name.contains("话筒")) score += 40;
            if (name.contains("array") || name.contains("阵列") || name.contains("headset") ||
                name.contains("耳麦")) score += 20;
            if (name.contains("usb audio")) score += 10;
        }
        if (score>highest) {
            highest = score;
            best.id = d.id;
            best.name = d.name;
        }
    }
    return best;
}

static bool preferences(const AccountKey& account, DevicePreferences& data, bool write, QString& error) {
    error.clear();
    auto db = DatabaseManager::connection();
    if (!db.isOpen() || account.server.isEmpty() || account.extension.isEmpty()) {
        error = "无法访问当前账号的设备设置";
        return false;
    }
    QSqlQuery q(db);
    if (!q.exec("CREATE TABLE IF NOT EXISTS device_settings(server TEXT NOT NULL,"
                "extension TEXT NOT NULL,mic TEXT NOT NULL,speaker TEXT NOT NULL,"
                "camera TEXT NOT NULL,PRIMARY KEY(server,extension))") ||
        !q.prepare(write ?
            "INSERT INTO device_settings(server,extension,mic,speaker,camera) VALUES(?,?,?,?,?) "
            "ON CONFLICT(server,extension) DO UPDATE SET mic=excluded.mic,"
            "speaker=excluded.speaker,camera=excluded.camera" :
            "SELECT mic,speaker,camera FROM device_settings WHERE server=? AND extension=?")) {
        error = q.lastError().text();
        return false;
    }
    q.addBindValue(account.server);
    q.addBindValue(account.extension);
    if (write) {
        for (const auto& key : {data.mic,data.speaker,data.camera})
            q.addBindValue(key.isNull() ? QStringLiteral("") : key);
    }
    if (!q.exec()) { error = q.lastError().text(); return false; }
    if (!write && q.next()) data = {q.value(0).toString(),q.value(1).toString(),q.value(2).toString()};
    if (q.lastError().isValid()) { error = q.lastError().text(); return false; }
    return true;
}

bool DevicePreferences::load(const AccountKey& account, QString& error) {
    *this = {};
    return preferences(account,*this,false,error);
}
bool DevicePreferences::save(const AccountKey& account, QString& error) const {
    auto copy = *this;
    return preferences(account,copy,true,error);
}

struct DeviceManager::State {
    pjmedia_aud_stream* mic = nullptr;
    std::atomic<int> peak{0};
    static pj_status_t capture(void* user, pjmedia_frame* frame) {
        if (!frame->buf || frame->type!=PJMEDIA_FRAME_TYPE_AUDIO) return PJ_SUCCESS;
        auto samples = static_cast<const pj_int16_t*>(frame->buf);
        int value = 0;
        for (size_t i=0;i<frame->size/sizeof(*samples);++i)
            value = qMax(value,std::abs(int(samples[i])));
        static_cast<State*>(user)->peak.store(value);
        return PJ_SUCCESS;
    }
#if PJMEDIA_HAS_VIDEO
    VideoSink sink;
    int camera = PJMEDIA_VID_INVALID_DEV;
#endif
};

DeviceManager::DeviceManager() : state(std::make_unique<State>()) {}
DeviceManager::~DeviceManager() { stop(); }

DeviceList DeviceManager::devices() {
    DeviceList list;
    auto add = [](QList<Device>& items,int id,QString driver,QString name){
        QString key = driver + "/" + name;
        int duplicate = 0;
        for (const auto& d : items) if (d.key==key || d.key.startsWith(key+"#")) ++duplicate;
        if (duplicate) {
            key += QString("#%1").arg(duplicate+1);
            name += QString(" (%1)").arg(duplicate+1);
        }
        items.append(Device{id,name,key});
    };
    for (unsigned i=0;i<pjmedia_aud_dev_count();++i) {
        pjmedia_aud_dev_info info{};
        if (pjmedia_aud_dev_get_info(i,&info)!=PJ_SUCCESS) continue;
        if (info.input_count) add(list.microphones,i,info.driver,info.name);
        if (info.output_count) add(list.speakers,i,info.driver,info.name);
    }
#if PJMEDIA_HAS_VIDEO
    for (unsigned i=0;i<pjsua_vid_dev_count();++i) {
        pjmedia_vid_dev_info info{};
        if (pjsua_vid_dev_get_info(i,&info)==PJ_SUCCESS && (info.dir & PJMEDIA_DIR_CAPTURE)
            && !QString(info.name).contains("Colorbar",Qt::CaseInsensitive))
            add(list.cameras,i,info.driver,info.name);
    }
#endif
    return list;
}

QString DeviceManager::apply(int accountId, int mic, int speaker, int camera) {
    if (!pjsua_acc_is_valid(accountId)) return "账号已失效，请重新登录";
    pjsua_snd_dev_param oldAudio;
    pjsua_snd_dev_param_default(&oldAudio);
    if (pjsua_get_snd_dev2(&oldAudio)!=PJ_SUCCESS) return "无法读取当前音频设置";
    pjsua_snd_dev_param audio;
    pjsua_snd_dev_param_default(&audio);
    audio.capture_dev = mic;
    audio.playback_dev = speaker;
    audio.mode = PJSUA_SND_DEV_NO_IMMEDIATE_OPEN;
    if (pjsua_set_snd_dev2(&audio)!=PJ_SUCCESS) {
        pjsua_set_snd_dev2(&oldAudio);
        return "音频设备不可用，请检查连接";
    }
#if PJMEDIA_HAS_VIDEO
    auto pool = pjsua_pool_create("device-settings",2048,2048);
    pjsua_acc_config cfg;
    auto status = pool ? pjsua_acc_get_config(accountId,pool,&cfg) : PJ_ENOMEM;
    if (status==PJ_SUCCESS && cfg.vid_cap_dev!=camera) {
        cfg.vid_cap_dev = camera;
        status = pjsua_acc_modify(accountId,&cfg);
    }
    if (pool) pj_pool_release(pool);
    if (status!=PJ_SUCCESS) {
        pjsua_set_snd_dev2(&oldAudio);
        return "摄像头设置失败，请重新选择";
    }
#endif
    return {};
}

QString DeviceManager::startMic(int id) {
    stop();
    pjmedia_aud_param param;
    if (pjmedia_aud_dev_default_param(id,&param)!=PJ_SUCCESS) return "未找到麦克风";
    param.dir = PJMEDIA_DIR_CAPTURE;
    param.rec_id = id;
    param.play_id = PJMEDIA_AUD_INVALID_DEV;
    param.bits_per_sample = 16;
    param.flags = 0;
    if (pjmedia_aud_stream_create(&param,State::capture,nullptr,state.get(),&state->mic)!=PJ_SUCCESS ||
        pjmedia_aud_stream_start(state->mic)!=PJ_SUCCESS) {
        stop();
        return "麦克风不可用，请检查权限和设备占用";
    }
    return {};
}

int DeviceManager::level() { return qMin(100,state->peak.exchange(0)*100/32767); }

QString DeviceManager::startCamera(int id) {
    stop();
#if PJMEDIA_HAS_VIDEO
    pjsua_vid_preview_param param;
    pjsua_vid_preview_param_default(&param);
    param.show = PJ_FALSE;
    if (pjsua_vid_preview_start(id,&param)!=PJ_SUCCESS)
        return "摄像头不可用，请检查权限和设备占用";
    state->camera = id;
    if (!state->sink.attach(pjsua_vid_preview_get_vid_conf_port(id),320,240)) {
        stop();
        return "无法读取摄像头画面";
    }
    return {};
#else
    return "当前版本未启用视频";
#endif
}

void DeviceManager::paint(QLabel* target) {
#if PJMEDIA_HAS_VIDEO
    state->sink.paint(target);
#endif
}
void DeviceManager::stop() {
    if (state->mic) {
        pjmedia_aud_stream_stop(state->mic);
        pjmedia_aud_stream_destroy(state->mic);
        state->mic = nullptr;
    }
    state->peak = 0;
#if PJMEDIA_HAS_VIDEO
    if (state->camera!=PJMEDIA_VID_INVALID_DEV) {
        state->sink.reset();
        pjsua_vid_preview_stop(state->camera);
        state->camera = PJMEDIA_VID_INVALID_DEV;
    }
#endif
}
}
