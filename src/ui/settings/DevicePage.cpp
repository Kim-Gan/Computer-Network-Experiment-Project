#include "DevicePage.h"
#include <QtWidgets>

using namespace lablink;

DevicePage::DevicePage(QWidget* parent) : QWidget(parent) {
    setObjectName("devicePage");
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(R"(
        QWidget#devicePage {background:#f5f8fc}
        #deviceTitle {font-size:23px;font-weight:600}
        #deviceNote {color:#526980;font-size:13px}
        #cameraView {background:#14253e;color:#dce9fb;border-radius:12px}
        QProgressBar {background:#dbe6f1;border:none;border-radius:4px}
        QProgressBar::chunk {background:#14977e;border-radius:4px}
        QPushButton {padding:10px 16px;font-size:14px}
        QPushButton#micTest,QPushButton#cameraTest,QPushButton#cancelDevice {
            background:#e1ecfb;color:#1654a7}
        QPushButton:hover {border:1px solid #6395d9}
        QPushButton#micTest:disabled,QPushButton#cameraTest:disabled,QPushButton#cancelDevice:disabled {
            background:#e6ebf1;color:#718096}
        QComboBox:disabled {color:#405974;background:#edf2f8}
    )");
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(26,24,26,24);
    root->setSpacing(18);
    auto title = new QLabel("设备设置");
    title->setObjectName("deviceTitle");
    root->addWidget(title);
    auto columns = new QHBoxLayout;
    columns->setSpacing(24);
    root->addStretch();
    root->addLayout(columns);
    root->addStretch();
    auto fields = new QVBoxLayout;
    fields->setSpacing(9);
    columns->addLayout(fields);
    auto add = [&](QString name, QString id){
        fields->addWidget(new QLabel(name));
        auto box = new QComboBox;
        box->setObjectName(id);
        box->setMinimumWidth(284);
        box->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        fields->addWidget(box);
        connect(box,&QComboBox::currentIndexChanged,this,&DevicePage::stop);
        connect(box,&QComboBox::currentTextChanged,box,&QWidget::setToolTip);
        return box;
    };
    mic = add("麦克风","micDevice");
    meter = new QProgressBar;
    meter->setTextVisible(false);
    meter->setFixedHeight(8);
    fields->addWidget(meter);
    test = new QPushButton;
    test->setObjectName("micTest");
    fields->addWidget(test);
    fields->addSpacing(6);
    speaker = add("扬声器","speakerDevice");
    fields->addSpacing(6);
    camera = add("摄像头","cameraDevice");
    auto right = new QVBoxLayout;
    right->setSpacing(12);
    columns->addLayout(right);
    image = new QLabel;
    image->setObjectName("cameraView");
    image->setAlignment(Qt::AlignCenter);
    image->setFixedSize(320,240);
    right->addWidget(image);
    preview = new QPushButton;
    preview->setObjectName("cameraTest");
    right->addWidget(preview);
    auto footer = new QHBoxLayout;
    root->addLayout(footer);
    notice = new QLabel;
    notice->setTextFormat(Qt::PlainText);
    notice->setWordWrap(true);
    notice->setObjectName("deviceNote");
    footer->addWidget(notice,1);
    auto cancel = new QPushButton("撤销更改");
    cancel->setObjectName("cancelDevice");
    save = new QPushButton("保存设置");
    save->setObjectName("saveDevices");
    footer->addWidget(cancel);
    footer->addWidget(save);
    timer = new QTimer(this);
    connect(timer,&QTimer::timeout,this,[this]{
        if (testingMic) meter->setValue(accountId<0 ? QRandomGenerator::global()->bounded(15,85) : devices.level());
        else if (accountId>=0) devices.paint(image);
    });
    connect(test,&QPushButton::clicked,this,[this]{ start(true); });
    connect(preview,&QPushButton::clicked,this,[this]{ start(false); });
    connect(cancel,&QPushButton::clicked,this,&DevicePage::display);
    connect(save,&QPushButton::clicked,this,[this]{
        stop();
        QString error = apply();
        if (!error.isEmpty()) { notice->setText(error); return; }
        DevicePreferences next{mic->currentData().toString(),speaker->currentData().toString(),
                               camera->currentData().toString()};
        if (!next.save(account,error)) {
            populate();
            const auto rollback = apply();
            notice->setText("保存失败：" + error + " " + rollback);
            return;
        }
        saved = next;
        loadError.clear();
        notice->setText(accountId<0 ? "模拟设置已保存" : "设备设置已保存，下次通话生效");
    });
}

void DevicePage::configure(const AccountKey& key, int id) {
    stop();
    account = key;
    accountId = id;
    saved.load(key,loadError);
    populate();
    const QString problem = apply();
    if (!problem.isEmpty()) loadError = problem;
}

void DevicePage::populate() {
    DeviceList list;
    if (accountId>=0) list = DeviceManager::devices();
    else {
        list.microphones.append(Device{0,"模拟麦克风","mock-mic"});
        list.speakers.append(Device{0,"模拟扬声器","mock-speaker"});
        list.cameras.append(Device{0,"模拟摄像头","mock-camera"});
    }
    bool missing = false;
    auto fill = [&](QComboBox* box,const QList<Device>& items,const QString& selected,DeviceKind kind){
        box->clear();
        const auto recommended = recommendDevice(kind,items);
        auto add = [box](QString text,QString key,int id){
            box->addItem(text,key);
            box->setItemData(box->count()-1,id,Qt::UserRole+1);
            box->setItemData(box->count()-1,text,Qt::ToolTipRole);
        };
        add(items.isEmpty() ? "未检测到设备" : "智能推荐 · "+recommended.name,
            automaticDevice,recommended.id);
        add("系统默认",QStringLiteral(""),kind==DeviceKind::Speaker ? -2 : -1);
        for (const auto& item : items) add(item.name,item.key,item.id);
        int index = box->findData(selected);
        if (index<0) {
            // Keep the absent device's key when saving changes to another selector.
            missing = true;
            index = box->count();
            add("临时推荐 · "+recommended.name,selected,recommended.id);
        }
        box->setCurrentIndex(index);
        box->setEnabled(!items.isEmpty());
    };
    fill(mic,list.microphones,saved.mic,DeviceKind::Microphone);
    fill(speaker,list.speakers,saved.speaker,DeviceKind::Speaker);
    fill(camera,list.cameras,saved.camera,DeviceKind::Camera);
    test->setEnabled(!list.microphones.isEmpty());
    preview->setEnabled(!list.cameras.isEmpty());
    notice->setText(!loadError.isEmpty() ? loadError :
        missing ? "部分设备未找到，临时使用推荐设备。原选择已保留。" :
        accountId<0 ? "模拟模式 · 不采集声音或画面" : "仅在本机测试，保存后用于下次通话。");
}

QString DevicePage::apply() {
    if (accountId<0) return {};
    return DeviceManager::apply(accountId,mic->currentData(Qt::UserRole+1).toInt(),
        speaker->currentData(Qt::UserRole+1).toInt(),camera->currentData(Qt::UserRole+1).toInt());
}

void DevicePage::display() {
    if (busy) return;
    populate();
    stop();

}

void DevicePage::setBusy(bool value) {
    busy = value;
    stop();
    if (busy) {
        populate();
        for (auto box : {mic,speaker,camera}) box->setEnabled(false);
        test->setEnabled(false);
        preview->setEnabled(false);
        image->setText("通话期间暂停设备预览");
        notice->setText("通话中可查看设置，挂断后可更改或测试设备。");
    } else {
        populate();
        stop();
    }
    save->setEnabled(!busy);
    findChild<QPushButton*>("cancelDevice")->setEnabled(!busy);
}

void DevicePage::stop() {
    timer->stop();
    devices.stop();
    meter->setValue(0);
    test->setText("测试麦克风");
    preview->setText("开启预览");
    image->setText(camera->isEnabled() ? "摄像头预览已关闭" : "未检测到摄像头");
}

void DevicePage::start(bool audio) {
    if (busy) return;
    const bool toggleOff = timer->isActive() && testingMic==audio;
    stop();
    if (toggleOff) return;
    testingMic = audio;
    if (accountId>=0) {
        const auto error = audio ? devices.startMic(mic->currentData(Qt::UserRole+1).toInt())
                                 : devices.startCamera(camera->currentData(Qt::UserRole+1).toInt());
        if (!error.isEmpty()) { notice->setText(error); return; }
        notice->setText("仅在本机测试，保存后用于下次通话。");
    }
    if (audio) test->setText("停止测试");
    else {
        image->setText(accountId<0 ? "模拟摄像头预览" : "等待摄像头画面…");
        preview->setText("停止预览");
    }
    timer->start(60);
}

void DevicePage::hideEvent(QHideEvent* event) {
    if (!busy) stop();
    QWidget::hideEvent(event);
}
