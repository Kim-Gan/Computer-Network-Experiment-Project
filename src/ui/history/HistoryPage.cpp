#include "HistoryPage.h"
#include "CallDetails.h"
#include "ui/main/MainWindow.h"
#include <QtWidgets>

HistoryPage::HistoryPage(MainWindow* window) : QWidget(window), phone(window) {
    setObjectName("historyPage");
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(R"(
        QWidget#historyPage {background:#f5f8fc}
        QLabel#historyTitle {font-size:23px;font-weight:600}
        QLabel#historySummary {color:#526980;font-size:13px}
        QTableWidget {background:white;border:1px solid #dce5ef;border-radius:10px;
            selection-background-color:#e3eeff;selection-color:#174997;outline:none}
        QHeaderView::section {padding:10px 4px;background:#e9f0f8;color:#475e77;
            border:none;font-size:13px;font-weight:600}
        QTableWidget::item {padding:4px;border-bottom:1px solid #edf2f7}
    )");
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(24,22,24,22);
    layout->setSpacing(16);
    auto top = new QHBoxLayout;
    auto title = new QLabel("通话记录");
    title->setObjectName("historyTitle");
    top->addWidget(title);
    top->addStretch();
    search = new QLineEdit;
    search->setObjectName("historySearch");
    search->setClearButtonEnabled(true);
    search->setPlaceholderText("搜索姓名或分机号");
    top->addWidget(search);
    filter = new QComboBox;
    filter->setObjectName("historyFilter");
    filter->addItems({"全部通话","未接来电","来电","去电"});
    top->addWidget(filter);
    layout->addLayout(top);
    table = new QTableWidget(0,6);
    table->setObjectName("historyTable");
    table->setHorizontalHeaderLabels({"联系人 / 分机","方向","类型","结果","开始时间","时长"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    table->horizontalHeader()->setMinimumSectionSize(78);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(50);
    table->setShowGrid(false);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(table);
    auto bottom = new QHBoxLayout;
    summary = new QLabel;
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    summary->setObjectName("historySummary");
    bottom->addWidget(summary,1);
    details = new QPushButton("通话详情");
    details->setObjectName("callDetails");
    details->setEnabled(false);
    bottom->addWidget(details);
    connect(details,&QPushButton::clicked,this,&HistoryPage::showDetails);
    connect(table,&QTableWidget::cellDoubleClicked,this,[this]{ showDetails(); });
    redial = new QPushButton("重新呼叫");
    redial->setObjectName("redial");
    redial->setAutoDefault(false);
    bottom->addWidget(redial);
    layout->addLayout(bottom);
    connect(search,&QLineEdit::textChanged,this,&HistoryPage::applyFilter);
    connect(filter,&QComboBox::currentIndexChanged,this,&HistoryPage::applyFilter);
    connect(table,&QTableWidget::itemSelectionChanged,this,&HistoryPage::updateButton);
    connect(redial,&QPushButton::clicked,this,[this]{
        if (busy || !phone->number->isEnabled() || !phone->isVisible()) return;
        auto item = table->item(table->currentRow(),0);
        if (!item || !item->isSelected() || table->isRowHidden(item->row())) return;
        auto button = item->data(Qt::UserRole+1).toBool() ? phone->dialVideo : phone->audio;
        if (!button->isEnabled() || button->isHidden()) return;
        phone->showDialer();
        phone->number->setText(item->data(Qt::UserRole).toString());
        button->click();
    });
}

void HistoryPage::display(bool reset) {
    static const QHash<QString,QString> results{
        {"answered","已接通"},{"missed","未接来电"},{"rejected","已拒接"},
        {"cancelled","已取消"},{"busy","对方忙线"},{"timeout","超时或不可用"},{"failed","呼叫失败"}};
    QString error;
    const auto rows = phone->history.records(error);
    warning = !error.isEmpty() ? "读取失败：" + error :
        phone->history.lastError.isEmpty() ? QString() : "上次记录保存失败：" + phone->history.lastError;
    table->setRowCount(0);
    if (reset) {
        search->clear();
        filter->setCurrentIndex(0);
    }
    QHash<QString,QString> names;
    for (const auto& record : rows) {
        if (!names.contains(record.peer)) names.insert(record.peer,phone->contactNameFor(record.peer));
        const int row = table->rowCount();
        table->insertRow(row);
        const bool video = record.type=="video";
        const auto seconds = record.durationSeconds;
        const QStringList values{
            names.value(record.peer).isEmpty() ? record.peer : names.value(record.peer)+"  "+record.peer,
            record.direction=="incoming" ? "来电" : "去电",video ? "视频" : "语音",
            record.result=="missed" && record.direction=="outgoing" ? QString("无人接听") :
                results.value(record.result,record.result),
            QDateTime::fromMSecsSinceEpoch(record.startedUtcMs).toString("yyyy-MM-dd HH:mm:ss"),
            record.result=="answered" ? QString("%1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0')) : "—"};
        for (int col=0;col<values.size();++col) {
            auto cell = new QTableWidgetItem(values[col]);
            if (col) cell->setTextAlignment(Qt::AlignCenter);
            table->setItem(row,col,cell);
        }
        table->item(row,0)->setData(Qt::UserRole+2,record.callId);
        table->item(row,0)->setData(Qt::UserRole,record.peer);
        table->item(row,0)->setData(Qt::UserRole+1,video);
        table->item(row,1)->setData(Qt::UserRole,record.direction);
        table->item(row,3)->setData(Qt::UserRole,record.result);
        if (record.result=="missed") table->item(row,3)->setForeground(QColor("#bf3545"));
        if (record.result=="answered") table->item(row,3)->setForeground(QColor("#08705d"));
    }
    applyFilter();
}

void HistoryPage::setBusy(bool value) {
    busy = value;
    if (busy) CallDetails::closeAll(phone);
    if (!busy && isVisible()) display(false);
    else updateButton();
}

void HistoryPage::applyFilter() {
    table->clearSelection();
    int count = 0;
    const auto query = search->text().trimmed();
    const int mode = filter->currentIndex();
    for (int i=0;i<table->rowCount();++i) {
        const bool incoming = table->item(i,1)->data(Qt::UserRole)=="incoming";
        const bool match = table->item(i,0)->text().contains(query,Qt::CaseInsensitive)
            && (mode==0 || (mode==1 && incoming && table->item(i,3)->data(Qt::UserRole)=="missed")
                || (mode==2 && incoming) || (mode==3 && !incoming));
        table->setRowHidden(i,!match);
        if (match) ++count;
    }
    summary->setText(!warning.isEmpty() ? warning : count ? QString(busy ? "共 %1 条记录" : "共 %1 条记录 · 双击查看详情").arg(count)
        : table->rowCount() ? "没有匹配的记录" : "暂无通话记录");
    updateButton();
}

void HistoryPage::updateButton() {
    auto item = table->item(table->currentRow(),0);
    const bool selected = item && item->isSelected() && !table->isRowHidden(item->row());
    details->setEnabled(selected && !busy);
    const bool video = selected && item->data(Qt::UserRole+1).toBool();
    redial->setText(busy ? "通话中" : !selected ? "重新呼叫" : video ? "重新视频呼叫" : "重新语音呼叫");
    redial->setEnabled(!busy && selected && (!video || phone->dialVideo->isEnabled()) &&
        QRegularExpression("^[0-9]{1,16}$").match(item->data(Qt::UserRole).toString()).hasMatch());
}

void HistoryPage::showDetails() {
    const int row = table->currentRow();
    auto* item = table->item(row,0);
    if (busy || !item || !item->isSelected() || table->isRowHidden(row)) return;
    QStringList info;
    for (int col=1;col<table->columnCount();++col) info << table->item(row,col)->text();
    CallDetails::closeAll(phone);
    auto view = new CallDetails(phone,item->text(),info.join("   ·   "),
        lablink::segments(phone->history.recordingRoot(),item->data(Qt::UserRole+2).toString()),
        item->data(Qt::UserRole).toString());
    view->show();
}
