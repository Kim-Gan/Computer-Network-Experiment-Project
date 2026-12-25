#pragma once
#include <QWidget>
#include "media/DeviceManager.h"
class QComboBox;
class QPushButton;
class QProgressBar;
class QLabel;
class QTimer;

class DevicePage final : public QWidget {
public:
    explicit DevicePage(QWidget* parent);
    void setBusy(bool value);
    void configure(const lablink::AccountKey& key, int id);
    void display();
protected:
    void hideEvent(QHideEvent* event) override;
private:
    lablink::DeviceManager devices;
    lablink::AccountKey account;
    lablink::DevicePreferences saved;
    QString loadError;
    int accountId = -1;
    QComboBox *mic, *speaker, *camera;
    QPushButton *test, *preview, *save;
    QProgressBar* meter;
    QLabel *image, *notice;
    QTimer* timer;
    bool testingMic = false;
    bool busy = false;
    void stop();
    void start(bool audio);
    QString apply();
    void populate();
};
