#pragma once
#include "database/DatabaseManager.h"
#include <memory>
class QLabel;

namespace lablink {
struct Device {
    int id;
    QString name, key;
};
struct DeviceList {
    QList<Device> microphones, speakers, cameras;
};
enum class DeviceKind { Microphone, Speaker, Camera };
// Empty keys in existing rows mean explicit system defaults.
inline const QString automaticDevice = QStringLiteral("@auto");
Device recommendDevice(DeviceKind kind, const QList<Device>& items);
struct DevicePreferences {
    QString mic = automaticDevice, speaker = automaticDevice, camera = automaticDevice;
    bool load(const AccountKey& account, QString& error);
    bool save(const AccountKey& account, QString& error) const;
};
class DeviceManager {
    struct State;
    std::unique_ptr<State> state;
public:
    DeviceManager();
    ~DeviceManager();
    static DeviceList devices();
    static QString apply(int accountId, int mic, int speaker, int camera);
    QString startMic(int id);
    QString startCamera(int id);
    int level();
    void paint(QLabel* target);
    void stop();
};
}
