#include "MixWav.h"
#include "CallDetails.h"
#include "TranscriptView.h"
#include "ui/main/MainWindow.h"
#include <QtWidgets>
#include <QMediaPlayer>
#include <QAudioOutput>

namespace {
QString clockText(qint64 ms) {
    return QString("%1:%2").arg(ms/60000,2,10,QChar('0')).arg(ms/1000%60,2,10,QChar('0'));
}
CallDetails* current(MainWindow* phone) {
    return dynamic_cast<CallDetails*>(phone->findChild<QDialog*>("callDetailsView"));
}
}

void CallDetails::closeAll(MainWindow* phone) {
    if (auto view = current(phone)) view->close();
}

bool CallDetails::refreshOpen(MainWindow* phone, const QString& folder) {
    auto view = current(phone);
    if (!view || !view->segments || view->segments->currentData().toString()!=folder) return false;
    view->refreshText();
    return true;
}

void CallDetails::done(int result) {
    if (worker && worker->state()!=QProcess::NotRunning) worker->kill();
    setObjectName({});
    if (player) player->stop();
    QDialog::done(result);
}

CallDetails::CallDetails(MainWindow* owner, const QString& name, const QString& info,
                         const QStringList& paths, const QString& peer) : QDialog(owner), phone(owner) {
    peerLabel = phone->contactNameFor(peer);
    if (peerLabel.isEmpty()) peerLabel = peer.isEmpty() ? "对方" : "分机 " + peer;
    setObjectName("callDetailsView");
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle("LabLink · 通话详情");
    resize(1020,660);
    setStyleSheet(R"(
        QDialog {background:#f1f5fc;color:#162c4c}
        QLabel {color:#243d63;font-size:14px}
        QPushButton,QComboBox {background:white;color:#2450a5;border:1px solid #d4deef;
            border-radius:7px;padding:7px 12px;font-size:14px}
        QPushButton:hover {background:#e5eeff}
        QPushButton#primary {background:#245de0;color:white}
        QPushButton:disabled {background:#edf1f7;color:#8594aa}
        QSlider::groove:horizontal {height:5px;background:#dae4f8;border-radius:2px}
        QSlider::sub-page:horizontal {background:#356cf0}
        QSlider::handle:horizontal {background:#245de0;width:14px;margin:-5px 0;border-radius:7px}
    )");
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(26,24,26,22);
    layout->setSpacing(14);
    auto title = new QLabel(name);
    title->setTextFormat(Qt::PlainText);
    title->setStyleSheet("font-size:23px;font-weight:600;color:#16385e");
    layout->addWidget(title);
    auto subtitle = new QLabel(info);
    subtitle->setWordWrap(true);
    subtitle->setStyleSheet("color:#526980;font-size:14px");
    layout->addWidget(subtitle);
    segments = new QComboBox;
    segments->setObjectName("recordingSegments");
    for (auto& path : paths) {
        auto stamp = QDateTime::fromString(QDir(path).dirName().left(19),"yyyyMMdd-HHmmss-zzz");
        segments->addItem(QString("片段 %1    %2").arg(segments->count()+1).arg(stamp.toString("HH:mm:ss")),path);
    }
    if (paths.isEmpty()) {
        auto empty = new QLabel("这条通话记录没有关联的录音");
        empty->setAlignment(Qt::AlignCenter);
        layout->addWidget(empty,1);
        delete segments;
        segments = nullptr;
        return;
    }
    auto top = new QHBoxLayout;
    top->addWidget(segments,1);
    saveAudio = new QPushButton("导出录音");
    top->addWidget(saveAudio);
    auto controls = new QHBoxLayout;
    play = new QPushButton("播放");
    play->setObjectName("primary");
    position = new QSlider(Qt::Horizontal);
    time = new QLabel;
    controls->addWidget(play);
    for (int delta : {-15,15}) {
        auto skip = new QPushButton(delta<0 ? "−15 秒" : "+15 秒");
        controls->addWidget(skip);
        connect(skip,&QPushButton::clicked,this,[this,delta]{ seek(position->value()+delta*1000); });
    }
    controls->addWidget(position,1);
    controls->addWidget(time);
    auto speed = new QComboBox;
    speed->addItems({"0.75×","1×","1.25×","1.5×","2×"});
    speed->setCurrentIndex(1);
    controls->addWidget(speed);
    connect(speed,&QComboBox::currentTextChanged,this,[this](QString label){
        player->setPlaybackRate(label.chopped(1).toDouble());
    });
    notice = new QLabel;
    notice->setStyleSheet("color:#a04d1b;font-size:13px");
    layout->addWidget(notice);
    generate = new QPushButton("生成纪要与待办");
    generate->setObjectName("generateNotes");
    convert = new QPushButton("开始转写");
    connect(generate,&QPushButton::clicked,this,&CallDetails::startNotes);
    top->addWidget(convert);
    top->addWidget(generate);
    manage=new QPushButton("管理");
    manage->setObjectName("manageRecording");
    auto menu=new QMenu(manage);
    menu->setStyleSheet("QMenu{background:white;color:#19345b;padding:5px;} QMenu::item{padding:8px 14px;} QMenu::item:selected{background:#edf3ff;} QMenu::item:disabled{color:#a9b3c4;}");
    deleteText=menu->addAction("仅删除转写及纪要");
    connect(deleteText,&QAction::triggered,this,[this]{deleteSegment(false);});
    connect(menu->addAction("删除录音片段及关联文字"),&QAction::triggered,this,[this]{deleteSegment(true);});
    manage->setMenu(menu);
    top->addWidget(manage);
    layout->addLayout(top);
    auto split = new QSplitter(this);
    auto panel = [this,split](QTextBrowser* body,QString label,QString id,bool summary){
        auto box = new QFrame;
        box->setStyleSheet("QFrame{background:white;border-radius:10px}");
        auto col = new QVBoxLayout(box);
        col->setContentsMargins(16,16,16,16);
        auto header = new QLabel(label);
        header->setStyleSheet("color:#194994;font-weight:600;font-size:17px");
        auto row = new QHBoxLayout;
        row->addWidget(header,1);
        col->addLayout(row);
        body->setOpenLinks(false);
        body->setOpenExternalLinks(false);
        auto action = [row,body](QString text,QString key){
            auto button = new QPushButton(text);
            button->setObjectName(key);
            button->setStyleSheet("padding:4px 9px;font-size:13px");
            row->addWidget(button);
            button->setEnabled(false);
            connect(body,&QTextEdit::textChanged,button,[button,body]{
                button->setEnabled(!body->document()->isEmpty());
            });
            return button;
        };
        if (!summary) {
            auto copy = action("复制","copyTranscript");
            connect(copy,&QPushButton::clicked,body,[body]{
                QApplication::clipboard()->setText(body->toPlainText());
            });
        }
        auto save = action("导出 TXT",summary ? "exportNotes" : "exportTranscript");
        connect(save,&QPushButton::clicked,this,[this,summary]{ exportText(summary); });
        body->setObjectName(id);
        body->setReadOnly(true);
        body->setStyleSheet("background:white;color:#253951;border:none;font-size:15px;padding:5px;selection-background-color:#c9dcff");
        col->addWidget(body,1);
        split->addWidget(box);
    };
    notes = new QTextBrowser;
    transcript = new TranscriptView;
    panel(notes,"智能纪要与待办","meetingNotes",true);
    panel(transcript,"文字记录","segmentText",false);
    transcript->setToolTip("点击发言或时间跳转到对应录音位置");
    connect(transcript,&QTextBrowser::anchorClicked,this,[this](const QUrl& url){
        bool ok=false;
        const int ms=url.path().toInt(&ok);
        if (url.scheme()!="seek" || !ok || ms<0 || !player->isSeekable() || player->duration()<=0) return;
        seek(ms);
        syncControls();
    });
    split->setSizes({350,600});
    split->setChildrenCollapsible(false);
    layout->addWidget(split,1);
    layout->addLayout(controls);
    worker = new QProcess(this);
    connect(worker,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
        if (e==QProcess::FailedToStart) {
            notice->setText("无法启动 Python，请检查安装。");
            notice->show();
            syncControls();
        }
    });
    connect(worker,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status){
        if (!isVisible()) return;
        if (code==0 && status==QProcess::NormalExit) {
            loadNotes();
            updateStorage();
        } else {
            const auto error = QString::fromUtf8(worker->readAllStandardError()).trimmed();
            notice->setText(error.isEmpty() ? "纪要生成失败，请检查本地模型。" : error.right(300));
            notice->show();
        }
        syncControls();
    });
    notice->setWordWrap(true);
    notice->setTextFormat(Qt::PlainText);
    player = new QMediaPlayer(this);
    player->setAudioOutput(new QAudioOutput(player));
    connect(player,&QMediaPlayer::positionChanged,this,&CallDetails::syncHighlight);
    connect(player,&QMediaPlayer::playbackStateChanged,this,&CallDetails::syncHighlight);
    connect(player,&QMediaPlayer::mediaStatusChanged,this,&CallDetails::syncHighlight);
    connect(player,&QMediaPlayer::errorOccurred,this,[this]{
        notice->setText("录音无法播放，请检查文件和音频设备。");
        notice->show();
    });
    connect(saveAudio,&QPushButton::clicked,this,[this]{
        const auto source = player->source().toLocalFile();
        const auto path = QFileDialog::getSaveFileName(this,"导出双方通话录音",
            QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
            .filePath("LabLink-"+QFileInfo(source).dir().dirName().left(19)+".wav"),"WAV 录音 (*.wav)");
        if (path.isEmpty()) return;
        if (QFileInfo(path).absoluteDir()==QFileInfo(source).absoluteDir() ||
            QStringList{"local.wav","remote.wav","mixed.wav"}.contains(QFileInfo(path).fileName(),Qt::CaseInsensitive)) {
            QMessageBox::warning(this,"导出失败","请另选保存位置并避开原始录音文件名。");
            return;
        }
        QFile input(source);
        QSaveFile output(path);
        bool ok = input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly);
        while (ok && !input.atEnd()) {
            auto data = input.read(65536);
            ok = !data.isEmpty() && output.write(data)==data.size();
        }
        if (!ok || !output.commit()) QMessageBox::warning(this,"导出失败","请检查目标路径及剩余空间。");
    });
    connect(convert,&QPushButton::clicked,this,[this]{
        if (phone->transcribeFolder) phone->transcribeFolder(segments->currentData().toString());
    });
    connect(play,&QPushButton::clicked,this,[this]{
        if (playing()) player->pause();
        else {
            if (position->value()>=position->maximum()) seek(0);
            player->play();
        }
        syncControls();
    });
    connect(position,&QSlider::sliderReleased,this,[this]{ seek(position->value()); });
    connect(position,&QSlider::actionTriggered,this,[this](int){
        if (!position->isSliderDown()) seek(position->sliderPosition());
    });
    connect(segments,&QComboBox::currentIndexChanged,this,&CallDetails::loadSegment);
    auto timer = new QTimer(this);
    connect(timer,&QTimer::timeout,this,&CallDetails::syncControls);
    timer->start(150);
    loadSegment();
}

bool CallDetails::playing() const {
    return player->playbackState()==QMediaPlayer::PlayingState;
}

void CallDetails::seek(int ms) {
    player->setPosition(qBound(qint64(0),qint64(ms),player->duration()));
}

void CallDetails::syncHighlight() {
    const bool stopped = player->playbackState()==QMediaPlayer::StoppedState ||
                         player->mediaStatus()==QMediaPlayer::EndOfMedia ||
                         player->mediaStatus()==QMediaPlayer::InvalidMedia;
    transcript->highlightAt(stopped ? -1 : player->position());
}

void CallDetails::syncControls() {
    auto master = player;
    position->setRange(0,int(master->duration()));
    if (!position->isSliderDown()) position->setValue(int(master->position()));
    play->setEnabled(master->duration()>0);
    play->setText(playing() ? "暂停" : "播放");
    time->setText(clockText(position->value())+" / "+clockText(master->duration()));
    const bool running = worker->state()!=QProcess::NotRunning;
    segments->setEnabled(!running && !mixing && !phone->transcribing);
    manage->setEnabled(segments->isEnabled() && segments->currentIndex()>=0);
    generate->setEnabled(!mixing && !running && !transcript->document()->isEmpty() &&
                         !phone->transcribing);
    generate->setText(running ? "生成中…" : notes->document()->isEmpty() ? "生成纪要与待办" : "重新生成纪要");
    convert->setEnabled(!mixing && !running && phone->transcribeFolder && !phone->transcribing &&
                        complete);
    convert->setText(phone->transcribing ? "转写中…" :
                     transcript->document()->isEmpty() ? "开始转写" : "重新转写");
}

void CallDetails::exportText(bool summary) {
    const QString text=(summary ? notes : transcript)->toPlainText();
    if (text.trimmed().isEmpty()) return;
    const QDir folder(segments->currentData().toString());
    const QString label=summary ? "纪要与待办" : "转写";
    const auto suggested=QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
        .filePath("LabLink-"+folder.dirName().left(19)+"-"+label+".txt");
    auto path=QFileDialog::getSaveFileName(this,"导出"+label,suggested,"文本文件 (*.txt)");
    if (path.isEmpty()) return;
    const QFileInfo target(path);
    if (target.suffix().compare("txt",Qt::CaseInsensitive)!=0 ||
        target.fileName().compare("transcript.txt",Qt::CaseInsensitive)==0 ||
        target.absoluteDir()==folder) {
        QMessageBox::warning(this,"导出失败","请另存为 .txt 文件，并避开原始转写文件和录音目录。");
        return;
    }
    QSaveFile file(path);
    const auto bytes=text.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
        QMessageBox::warning(this,"导出失败","请检查保存路径和磁盘空间。");
}

void CallDetails::refreshText() {
    QFile file(segments->currentData().toString()+"/transcript.txt");
    transcript->resetTranscript();
    transcript->setPlaceholderText(complete?"此片段还没有转写。点击“开始转写”识别双方声音。":"缺少原始音轨，当前片段无法转写。");
    if (file.open(QIODevice::ReadOnly)) {
        // Keep the original transcript and its summary hash intact. Only format the view.
        static const QRegularExpression line(R"(^\[(\d{2,5}):([0-5]\d)\.(\d{3})\]\s*(我|对方)：(.+)$)");
        QFile timing(QFileInfo(file).dir().filePath("speech-spans.json"));
        if (timing.open(QIODevice::ReadOnly)) {
            const auto doc=QJsonDocument::fromJson(timing.readAll()).object();
            const auto hash=QCryptographicHash::hash(file.peek(file.size()),QCryptographicHash::Sha256).toHex();
            if (doc.value("transcriptHash").toString()==QString::fromLatin1(hash))
                transcript->setSpans(doc.value("spans").toObject());
        }
        QTextCursor cursor(transcript->document());
        cursor.beginEditBlock();
        while (!file.atEnd()) {
            const auto raw=QString::fromUtf8(file.readLine()).trimmed();
            if (raw.isEmpty()) continue;
            const auto match=line.match(raw);
            QTextBlockFormat block;
            block.setTopMargin(cursor.position() ? 14 : 0);
            if (cursor.position()) cursor.insertBlock(block);
            if (!match.hasMatch()) {
                cursor.insertText(raw,QTextCharFormat());
                continue;
            }
            const qint64 ms=match.captured(1).toLongLong()*60000+
                            match.captured(2).toInt()*1000+match.captured(3).toInt();
            const int begin=cursor.position();
            const bool mine=match.captured(4)=="我";
            QTextCharFormat link;
            link.setAnchor(true);
            link.setAnchorHref("seek:"+QString::number(ms));
            link.setFontUnderline(false);
            link.setForeground(QColor(mine ? "#08796b" : "#245de0"));
            link.setFontWeight(QFont::DemiBold);
            cursor.insertText(mine ? QString("我") : peerLabel,link);
            link.setForeground(QColor("#59708c"));
            link.setFontWeight(QFont::Normal);
            cursor.insertText("    "+clockText(ms),link);
            QTextBlockFormat speech;
            speech.setTopMargin(4);
            speech.setLineHeight(135,QTextBlockFormat::ProportionalHeight);
            cursor.insertBlock(speech);
            link.setForeground(QColor("#253951"));
            cursor.insertText(match.captured(5),link);
            transcript->addSpeech(ms,begin,cursor.position(),mine);
        }
        cursor.endEditBlock();
        transcript->moveCursor(QTextCursor::Start);
        transcript->finishTranscript();
        syncHighlight();
    }
    else if (file.exists()) transcript->setPlaceholderText("无法读取转写文件，请检查文件权限。");
    loadNotes();
    updateStorage();

}

void CallDetails::updateStorage() {
    const QDir folder(segments->currentData().toString());
    qint64 bytes=0;
    for (const auto& name:lablink::recordingFiles(true))
        bytes+=QFileInfo(folder.filePath(name)).size();
    manage->setText("管理 · "+QLocale().formattedDataSize(bytes,1));
    deleteText->setEnabled(lablink::hasRecordingFiles(folder,false));
}

void CallDetails::deleteSegment(bool audio) {
    if (!manage->isEnabled()) return;
    const auto index=segments->currentIndex();
    const QDir folder(segments->currentData().toString());
    auto message=segments->currentText()+(audio?
        "\n将永久删除本片段的双方音轨、混音、转写及纪要。":
        "\n将永久删除本片段的转写、发言时间及纪要，保留录音。");
    message+="\n其他片段、通话记录和已导出的文件不受影响。确认删除？";
    QPointer<CallDetails> guard(this);
    if (QMessageBox::warning(this,"确认删除",message,QMessageBox::Yes|QMessageBox::No,
                              QMessageBox::No)!=QMessageBox::Yes || !guard) return;
    if (!isVisible() || mixing || phone->transcribing || worker->state()!=QProcess::NotRunning ||
        index!=segments->currentIndex()) return;
    player->stop();
    player->setSource({});
    const bool removed=lablink::removeRecordingFiles(phone->history.recordingRoot(),folder,audio);
    if (!removed) {
        QMessageBox::warning(this,"未能完成删除","请检查文件是否被占用、目录位置和权限。部分文件可能已经移除。");
        if (!guard) return;
    }
    if (!lablink::hasRecordingFiles(folder)) {
        QSignalBlocker block(segments);
        segments->removeItem(index);
        if (segments->count()==0) { close(); return; }
    }
    loadSegment();
}

void CallDetails::loadSegment() {
    const QDir folder(segments->currentData().toString());
    player->stop();
    player->setSource(QUrl());
    saveAudio->setEnabled(false);
    updateStorage();
    complete = folder.exists("local.wav") && folder.exists("remote.wav");
    notice->show();
    const QFileInfo cached(folder.filePath("mixed.wav"));
    if (cached.size()>44 && !cached.isSymLink() &&
        cached.lastModified()>=QFileInfo(folder.filePath("local.wav")).lastModified() &&
        cached.lastModified()>=QFileInfo(folder.filePath("remote.wav")).lastModified()) {
        player->setSource(QUrl::fromLocalFile(cached.absoluteFilePath()));
        saveAudio->setEnabled(true);
        if (complete) notice->hide();
        else notice->setText("原始音轨缺失，可播放已有混音，无法重新转写。");
    } else if (!complete) {
        notice->setText("双方录音不完整，仍可查看已有文字记录。");
    } else {
        notice->setText("正在准备双方录音…");
        mixing=true;
        auto ok=std::make_shared<bool>(false);
        auto thread=QThread::create([folder,ok]{ *ok=lablink::mixWav(folder); });
        connect(thread,&QThread::finished,thread,&QObject::deleteLater);
        connect(thread,&QThread::finished,this,[this,folder,ok]{
            mixing=false;
            updateStorage();
            if (*ok) {
                notice->hide();
                player->setSource(QUrl::fromLocalFile(folder.filePath("mixed.wav")));
                saveAudio->setEnabled(true);
            } else notice->setText("无法合成录音，请检查音频格式和磁盘空间。");
            syncControls();
        });
        thread->start();
    }
    refreshText();
    syncControls();
}

void CallDetails::startNotes() {
    if (worker->state()!=QProcess::NotRunning || transcript->document()->isEmpty()) return;
    const auto launcher = QStandardPaths::findExecutable("py");
    const auto python = launcher.isEmpty() ? QStandardPaths::findExecutable("python") : launcher;
    const auto script = QDir(QString::fromUtf8(LABLINK_SCRIPT_DIR)).filePath("summarize.py");
    if (python.isEmpty() || !QFileInfo::exists(script)) {
        notice->setText("请检查 Python 和 scripts/summarize.py。");
        notice->show();
        return;
    }
    notice->hide();
    QStringList args{"-I",script,segments->currentData().toString()};
    if (!launcher.isEmpty()) args.prepend("-3");
    worker->start(python,args);
    syncControls();
}

void CallDetails::loadNotes() {
    notes->clear();
    notes->setPlaceholderText("先完成当前片段的语音转写，再生成纪要。");
    const QDir folder(segments->currentData().toString());
    QFile file(folder.filePath("summary.json")), source(folder.filePath("transcript.txt"));
    if (!file.open(QIODevice::ReadOnly) || !source.open(QIODevice::ReadOnly)) return;
    auto doc = QJsonDocument::fromJson(file.readAll()).object();
    auto hash = QCryptographicHash::hash(source.readAll(),QCryptographicHash::Sha256).toHex();
    if (doc.value("transcriptHash").toString()!=QString::fromLatin1(hash)) {
        notes->setPlaceholderText("转写内容已更新或纪要文件无效，请重新生成。");
        return;
    }
    QStringList text{"会议摘要",doc.value("summary").toString(),"","已确认的决定"};
    const auto decisions = doc.value("decisions").toArray();
    if (decisions.isEmpty()) text << "未提及明确决定";
    for (auto decision : decisions) text << "• " + decision.toString();
    text << "" << "待办事项";
    const auto todos = doc.value("todos").toArray();
    if (todos.isEmpty()) text << "未提及明确待办";
    for (auto value : todos) {
        const auto item = value.toObject();
        auto owner = item.value("owner").toString();
        if (owner=="对方") owner=peerLabel;
        const auto due = item.value("due").toString();
        text << "□ " + item.value("task").toString()
             << "   负责人  " + (owner.isEmpty() ? QString("未指定") : owner)
                + "    截止时间  " + (due.isEmpty() ? QString("未指定") : due)
             << "   原文  " + item.value("evidence").toString() << "";
    }
    text << "" << "AI 生成，请核对转写原文。";
    notes->setPlainText(text.join("\n"));
}
