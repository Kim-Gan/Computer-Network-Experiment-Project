#pragma once
#include <QDialog>
#include <QTimer>
#include "ui_VoiceCallWindow.h"

class VoiceCallWindow final : public QDialog {
    Ui::VoiceCallWindow ui;
    QTimer dismiss;
    QString identity;
    bool ended = false;
    QString target;
    bool videoCall = false;
    void reject() override;
public:
    explicit VoiceCallWindow(QWidget* parent);
    void present(const QString& extension, bool video, bool incoming);
    void sync(bool ringing, bool connected, bool stopping, bool muted,
              const QString& status, const QString& time);
    void finishCall(const QString& reason, const QString& time);
    void showFailure(const QString& reason, bool editNumber);
    bool isFinished() const { return ended; }
    QString lastTarget() const { return target; }
    bool wasVideo() const { return videoCall; }
    QString displayName() const { return identity; }
    QPushButton* primary() const { return ui.answerCall; }
    QPushButton* hangup() const { return ui.decline; }
};
