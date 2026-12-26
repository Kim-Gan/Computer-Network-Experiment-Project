#pragma once
#include <QDialog>
class MainWindow;
class QMediaPlayer;
class QProcess;

class QComboBox;
class QPushButton;
class QPlainTextEdit;
class QSlider;
class QLabel;

class CallDetails final : public QDialog {
public:
    CallDetails(MainWindow*, const QString& name, const QString& info, const QStringList& paths);
    static void closeAll(MainWindow*);
    static bool refreshOpen(MainWindow*, const QString& folder);
    void done(int result) override;
private:
    MainWindow* phone;
    QComboBox *segments;
    QPlainTextEdit *transcript, *notes;
    bool mixing = false;
    QPushButton* mode = nullptr;
    class QSslSocket* connection = nullptr;
    QByteArray remoteJob;
    void pairAI();
    void remoteAI(bool summary);
    QPushButton* saveAudio;
    bool complete = false;
    QPushButton* generate;
    QProcess* worker = nullptr;
    void startNotes();
    void loadNotes();
    QPushButton *play, *convert;
    QSlider* position;
    QLabel *time, *notice;
    QMediaPlayer* player = nullptr;
    void loadSegment();
    void refreshText();
    void syncControls();
    void seek(int ms);
    bool playing() const;
};
