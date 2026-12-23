#pragma once
#include <QWidget>
#include "mock/MockCall.h"
#include "contacts/ContactRepository.h"
#include "history/CallHistory.h"
class HistoryDialog;
class QLineEdit;
class QComboBox;
class QPushButton;
class QLabel;
class VideoWindow;
class MainWindow : public QWidget {
public:
    explicit MainWindow(bool live = false);
    QPushButton *logout = nullptr, *answer = nullptr, *mute = nullptr;
    void setIdentity(const QString& extension, const QString& server);
    void setBusy(bool busy);
    QString contactNameFor(const QString& peer) const;
protected:
    void hideEvent(QHideEvent* event) override;
public:
    MockCall call;
    lablink::CallHistory history;
    VideoWindow *video = nullptr;
    QLineEdit *number;
    QComboBox *result;
    QPushButton *audio, *dialVideo, *cancel;
    QLabel *status;
private:
    HistoryDialog* historyDialog;
    lablink::ContactRepository repository;
    bool favoritesAvailable = false;
    void filterContacts();
    void loadContacts(const lablink::AccountKey& account);
};
