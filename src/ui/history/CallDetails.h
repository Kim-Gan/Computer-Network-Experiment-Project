#pragma once
#include <QDialog>
class MainWindow;
class QMediaPlayer;
class QProcess;

class QComboBox;
class QPushButton;
class QTextBrowser;
class TranscriptView;
class QSlider;
class QLabel;

class CallDetails final : public QDialog {
public:
    CallDetails(MainWindow*, const QString& name, const QString& info, const QStringList& paths, const QString& peer);
    static void closeAll(MainWindow*);
    static bool refreshOpen(MainWindow*, const QString& folder);
    void done(int result) override;
private:
    MainWindow* phone;
    QComboBox *segments;
    TranscriptView* transcript;
    QTextBrowser* notes;
    QString peerLabel;
    void exportText(bool summary);
    bool mixing = false;
    QPushButton *saveAudio, *manage;
    class QAction* deleteText;
    void deleteSegment(bool audio);
    void updateStorage();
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
    void syncHighlight();
    void seek(int ms);
    bool playing() const;
};
