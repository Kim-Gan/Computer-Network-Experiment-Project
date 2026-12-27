#pragma once
#include <QWidget>
#include <functional>
#include "mock/MockCall.h"
#include "contacts/ContactRepository.h"
#include "contacts/Presence.h"
#include "history/CallHistory.h"
class QAction;
class HistoryPage;
class DevicePage;
class QLineEdit;
class QComboBox;
class QPushButton;
class QLabel;
class VideoWindow;
class MainWindow : public QWidget {
public:
    explicit MainWindow(bool live = false);
    QAction *logout = nullptr;
    QPushButton *answer = nullptr, *mute = nullptr;
    void setIdentity(const QString& extension, const QString& server, int accountId = -1);
    std::function<void(bool)> manageAccount;
    void reloadDirectory(const lablink::AccountKey& account);
    void showDialer();
    QString dialTarget() const;
    void syncContactActions();
    QPushButton *record = nullptr;
    bool transcribing = false;
    QPushButton* returnToCall = nullptr;
    void setBusy(bool busy);
    QString contactNameFor(const QString& peer) const;
    QStringList contactNumbers() const;
    void setPresence(const QString& peer,lablink::Presence state);
    std::function<void(const QString&)> transcribeFolder;
    MockCall call;
    lablink::CallHistory history;
    VideoWindow *video = nullptr;
    QLineEdit *number;
    QComboBox *result;
    QPushButton *audio, *dialVideo, *cancel;
    QLabel *status;
private:
    QWidget *dialPage, *profile, *emptyProfile;
    QLabel *detailAvatar, *detailName, *detailNumber, *detailGroup, *detailPresence;
    QPushButton *contactVoice, *contactVideo;
    QString selectedTarget;
    void updateProfile();
    HistoryPage* historyPage;
    class QStackedWidget* pages;
    class QToolButton* dialNav;
    class QFrame* callBar;
    class QVBoxLayout* dialLayout;
    int statusIndex;
    bool inCall = false;
    DevicePage* settings;
    lablink::ContactRepository repository;
    bool favoritesAvailable = false;
    void filterContacts();
    void loadContacts(const lablink::AccountKey& account);
};
