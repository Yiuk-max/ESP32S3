#include "MainWindow.h"

#include <QLineEdit>
#include <QSpinBox>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QComboBox>
#include <QGroupBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QProgressBar>
#include <QTimer>
#include <QDateTime>
#include <QTabWidget>
#include <QRadioButton>
#include <QButtonGroup>
#include <QAbstractButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QListWidget>
#include <QFrame>
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QProcess>
#include <QPixmap>
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , m_client(new TelemetryClient(this))
    , m_hostEdit(new QLineEdit("192.168.137.2", this))
    , m_portSpin(new QSpinBox(this))
    , m_connectBtn(new QPushButton("连接", this))
    , m_connStateLabel(new QLabel("未连接", this))
    , m_connDot(new QLabel(this))
    , m_log(new QPlainTextEdit(this))
{
    setWindowTitle("ESP32-S3 遥测面板");
    resize(860, 700);

    QWidget* connBox = buildConnectionBox();
    QWidget* statusBox = buildStatusBox();
    QWidget* memBox = buildMemoryBox();
    QWidget* storBox = buildStorageBox();
    QWidget* netBox = buildNetworkBox();

    // 四块状态区：2x2 网格
    QGridLayout* grid = new QGridLayout;
    grid->addWidget(statusBox, 0, 0);
    grid->addWidget(memBox,    0, 1);
    grid->addWidget(storBox,   1, 0);
    grid->addWidget(netBox,    1, 1);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);

    // 日志区
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(3000);
    QGroupBox* logBox = new QGroupBox("通信日志（JSON）", this);
    QVBoxLayout* logLay = new QVBoxLayout(logBox);
    logLay->addWidget(m_log);

    QWidget* central = new QWidget(this);
    QVBoxLayout* root = new QVBoxLayout(central);

    // 两个页面：监控 / 控制
    QTabWidget* tabs = new QTabWidget(central);
    QWidget* monPage = new QWidget(tabs);
    QVBoxLayout* monLay = new QVBoxLayout(monPage);
    monLay->addWidget(connBox);
    monLay->addLayout(grid, 1);
    monLay->addWidget(logBox, 1);
    tabs->addTab(monPage, QStringLiteral("监控"));
    tabs->addTab(buildControlPage(), QStringLiteral("控制"));
    tabs->addTab(buildGifPage(), QStringLiteral("表情包管理"));
    root->addWidget(tabs);
    setCentralWidget(central);

    // 信号
    connect(m_connectBtn, &QPushButton::clicked, this, &MainWindow::onConnectClicked);
    connect(m_client, &TelemetryClient::connected,      this, &MainWindow::onClientConnected);
    connect(m_client, &TelemetryClient::disconnected,   this, &MainWindow::onClientDisconnected);
    connect(m_client, &TelemetryClient::errorOccurred,  this, &MainWindow::onClientError);
    connect(m_client, &TelemetryClient::statusReceived, this, &MainWindow::onStatusReceived);
    connect(m_client, &TelemetryClient::commandAcked,   this, &MainWindow::onCommandAcked);
    connect(m_client, &TelemetryClient::logMessage,     this, &MainWindow::onLog);

    // 控制页：灯效 / 显示模式
    // 注：QButtonGroup::buttonClicked(int) 在 Qt6 已被 idClicked 取代，
    //     这里用 QAbstractButton* 重载（Qt5/Qt6 通用），再取按钮 id。
    connect(m_ledGroup, QOverload<QAbstractButton*>::of(&QButtonGroup::buttonClicked),
            this, [this](QAbstractButton* btn) { onLedStyleClicked(m_ledGroup->id(btn)); });
    connect(m_modeGroup, QOverload<QAbstractButton*>::of(&QButtonGroup::buttonClicked),
            this, [this](QAbstractButton* btn) { onModeClicked(m_modeGroup->id(btn)); });

    // 控制页：背光亮度滑块（拖动实时显示数值，松手才发给板子）
    connect(m_brightnessSlider, &QSlider::valueChanged, this, [this](int v) {
        const int pct = (v * 100 + 127) / 255;
        m_brightnessLabel->setText(QStringLiteral("亮度: %1 (%2%)").arg(v).arg(pct));
    });
    connect(m_brightnessSlider, &QSlider::sliderReleased, this,
            [this]() { onBrightnessChanged(m_brightnessSlider->value()); });

    // 控制页：状态/日志刷新频率（未连接时改也能保存，连接时生效）
    connect(m_logFreqCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this]() {
                if (m_client->isConnected())
                    m_client->setAutoRequestInterval(m_logFreqCombo->currentData().toInt());
            });

    // 表情包管理页
    connect(m_client, &TelemetryClient::animListReceived, this, &MainWindow::onAnimListReceived);
    connect(m_client, &TelemetryClient::uploadProgress,   this, &MainWindow::onUploadProgress);
    connect(m_client, &TelemetryClient::uploadFinished,   this, &MainWindow::onUploadFinished);
    connect(m_client, &TelemetryClient::fileReceived,     this, &MainWindow::onFileReceived);
    connect(m_animList, &QListWidget::currentRowChanged,  this, &MainWindow::onAnimSelected);
    connect(m_refreshBtn, &QPushButton::clicked, this, &MainWindow::onRefreshAnims);
    connect(m_uploadBtn,  &QPushButton::clicked, this, &MainWindow::onUploadAnim);
    connect(m_renameBtn,  &QPushButton::clicked, this, &MainWindow::onRenameAnim);
    connect(m_deleteBtn,  &QPushButton::clicked, this, &MainWindow::onDeleteAnim);

    // 运行时长本地走秒（两次状态之间也连续走动）
    QTimer* upTimer = new QTimer(this);
    connect(upTimer, &QTimer::timeout, this, [this]() {
        if (m_uptimeMs >= 0) {
            m_uptimeMs += 1000;
            m_uptimeLabel->setText(formatUptime(static_cast<quint64>(m_uptimeMs)));
        }
    });
    upTimer->start(1000);

    setConnState("未连接", "#888888");
    onLog(QStringLiteral("就绪：输入板子 IP 后点击“连接”（默认端口 %1）").arg(m_portSpin->value()));
}

// ---------------------------------------------------------------
// UI 构建
// ---------------------------------------------------------------
QWidget* MainWindow::buildConnectionBox() {
    QGroupBox* box = new QGroupBox("连接", this);
    QHBoxLayout* lay = new QHBoxLayout(box);

    lay->addWidget(new QLabel("板子 IP:", box));
    m_hostEdit->setMinimumWidth(150);
    m_hostEdit->setPlaceholderText("192.168.137.2");
    lay->addWidget(m_hostEdit);

    lay->addWidget(new QLabel("端口:", box));
    m_portSpin->setRange(1, 65535);
    m_portSpin->setValue(9999);
    m_portSpin->setFixedWidth(80);
    lay->addWidget(m_portSpin);

    lay->addSpacing(12);
    m_connectBtn->setFixedWidth(90);
    lay->addWidget(m_connectBtn);

    lay->addSpacing(16);
    m_connDot->setFixedSize(14, 14);
    lay->addWidget(m_connDot);
    lay->addWidget(m_connStateLabel);

    lay->addStretch(1);
    return box;
}

QWidget* MainWindow::buildStatusBox() {
    QGroupBox* box = new QGroupBox("基本状态", this);
    QFormLayout* f = new QFormLayout(box);
    m_chipLabel      = new QLabel("--", box);
    m_coreFreqLabel  = new QLabel("--", box);
    m_fwLabel        = new QLabel("--", box);
    m_modeLabel      = new QLabel("--", box);
    m_uptimeLabel    = new QLabel("--", box);
    m_ipLabel        = new QLabel("--", box);
    f->addRow("芯片:", m_chipLabel);
    f->addRow("核心 / 主频:", m_coreFreqLabel);
    f->addRow("固件版本:", m_fwLabel);
    f->addRow("运行模式:", m_modeLabel);
    f->addRow("运行时长:", m_uptimeLabel);
    f->addRow("本地 IP:", m_ipLabel);
    return box;
}

QWidget* MainWindow::buildMemoryBox() {
    QGroupBox* box = new QGroupBox("内存使用情况", this);
    QVBoxLayout* v = new QVBoxLayout(box);

    v->addWidget(new QLabel("堆内存 (SRAM):", box));
    m_heapBar = new QProgressBar(box);
    m_heapBar->setRange(0, 100);
    m_heapLabel = new QLabel("--", box);
    v->addWidget(m_heapBar);
    v->addWidget(m_heapLabel);

    v->addSpacing(6);
    v->addWidget(new QLabel("PSRAM:", box));
    m_psramBar = new QProgressBar(box);
    m_psramBar->setRange(0, 100);
    m_psramLabel = new QLabel("--", box);
    v->addWidget(m_psramBar);
    v->addWidget(m_psramLabel);

    v->addSpacing(6);
    m_heapMinLabel = new QLabel("最小可用堆: --", box);
    v->addWidget(m_heapMinLabel);
    v->addStretch(1);
    return box;
}

QWidget* MainWindow::buildStorageBox() {
    QGroupBox* box = new QGroupBox("存储使用情况（SD 卡）", this);
    QVBoxLayout* v = new QVBoxLayout(box);
    m_sdStateLabel = new QLabel("--", box);
    m_sdBar = new QProgressBar(box);
    m_sdBar->setRange(0, 100);
    m_sdLabel = new QLabel("--", box);
    v->addWidget(m_sdStateLabel);
    v->addWidget(m_sdBar);
    v->addWidget(m_sdLabel);
    v->addStretch(1);
    return box;
}

QWidget* MainWindow::buildNetworkBox() {
    QGroupBox* box = new QGroupBox("网络使用情况", this);
    QFormLayout* f = new QFormLayout(box);
    m_netStateLabel = new QLabel("--", box);
    m_rssiLabel     = new QLabel("--", box);
    m_upLabel       = new QLabel("--", box);
    m_downLabel     = new QLabel("--", box);
    f->addRow("Wi-Fi:", m_netStateLabel);
    f->addRow("信号强度:", m_rssiLabel);
    f->addRow("上行速率(板→PC):", m_upLabel);
    f->addRow("下行速率(PC→板):", m_downLabel);
    return box;
}

// ---------------------------------------------------------------
// 第二个页面：背板灯效 + 显示模式控制
// ---------------------------------------------------------------
QWidget* MainWindow::buildControlPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);

    // ---- 背板 RGB 灯 ----
    QGroupBox* ledBox = new QGroupBox("背板 RGB 灯", page);
    QVBoxLayout* ledLay = new QVBoxLayout(ledBox);
    m_ledDefault = new QRadioButton("默认（跟随播放画面主题色）", ledBox);
    m_ledRainbow = new QRadioButton("彩虹渐变", ledBox);
    m_ledWhite   = new QRadioButton("白色渐变（呼吸）", ledBox);
    m_ledOff     = new QRadioButton("关闭", ledBox);
    m_ledDefault->setChecked(true);
    m_ledGroup = new QButtonGroup(page);
    m_ledGroup->addButton(m_ledDefault, 0);
    m_ledGroup->addButton(m_ledRainbow, 1);
    m_ledGroup->addButton(m_ledWhite,   2);
    m_ledGroup->addButton(m_ledOff,     3);
    ledLay->addWidget(m_ledDefault);
    ledLay->addWidget(m_ledRainbow);
    ledLay->addWidget(m_ledWhite);
    ledLay->addWidget(m_ledOff);

    // ---- 显示模式 ----
    QGroupBox* modeBox = new QGroupBox("显示模式", page);
    QVBoxLayout* modeLay = new QVBoxLayout(modeBox);
    m_modeAuto  = new QRadioButton("双模式轮流（表情包 ↔ 时间屏幕）", modeBox);
    m_modeEmoji = new QRadioButton("表情包播放", modeBox);
    m_modeClock = new QRadioButton("时间屏幕", modeBox);
    m_modeAuto->setChecked(true);
    m_modeGroup = new QButtonGroup(page);
    m_modeGroup->addButton(m_modeAuto,  0);
    m_modeGroup->addButton(m_modeEmoji, 1);
    m_modeGroup->addButton(m_modeClock, 2);
    modeLay->addWidget(m_modeAuto);
    modeLay->addWidget(m_modeEmoji);
    modeLay->addWidget(m_modeClock);

    // ---- 背光亮度（调低可减少背光电流与整板发热）----
    QGroupBox* brightBox = new QGroupBox("背光亮度（调低可减少发热）", page);
    QVBoxLayout* brightLay = new QVBoxLayout(brightBox);
    QHBoxLayout* brightRow = new QHBoxLayout;
    m_brightnessSlider = new QSlider(Qt::Horizontal, brightBox);
    m_brightnessSlider->setRange(0, 255);
    m_brightnessSlider->setValue(120);   // 与板端 config.h 的 LCD_BRIGHTNESS 默认一致
    m_brightnessSlider->setTickPosition(QSlider::TicksBelow);
    m_brightnessSlider->setTickInterval(51);
    brightRow->addWidget(new QLabel("0", brightBox));
    brightRow->addWidget(m_brightnessSlider, 1);
    brightRow->addWidget(new QLabel("255", brightBox));
    brightLay->addLayout(brightRow);
    m_brightnessLabel = new QLabel(QStringLiteral("亮度: %1 (%2%)")
                                       .arg(120).arg((120 * 100 + 127) / 255), brightBox);
    brightLay->addWidget(m_brightnessLabel);
    brightBox->setMaximumWidth(600);

    // ---- 状态/日志刷新频率 ----
    QGroupBox* freqBox = new QGroupBox("状态/日志刷新频率", page);
    QHBoxLayout* freqLay = new QHBoxLayout(freqBox);
    m_logFreqCombo = new QComboBox(freqBox);
    m_logFreqCombo->addItem(QStringLiteral("关闭自动刷新"), 0);
    m_logFreqCombo->addItem(QStringLiteral("0.5 秒"), 500);
    m_logFreqCombo->addItem(QStringLiteral("1 秒"), 1000);
    m_logFreqCombo->addItem(QStringLiteral("2 秒"), 2000);
    m_logFreqCombo->addItem(QStringLiteral("3 秒（默认）"), 3000);
    m_logFreqCombo->addItem(QStringLiteral("5 秒"), 5000);
    m_logFreqCombo->addItem(QStringLiteral("10 秒"), 10000);
    m_logFreqCombo->setCurrentIndex(4);   // 默认 3 秒
    freqLay->addWidget(m_logFreqCombo);
    freqLay->addWidget(new QLabel(QStringLiteral("上传期间会自动暂停轮询，避免干扰文件传输"), freqBox), 1);
    freqBox->setMaximumWidth(600);

    // ---- 指令结果 ----
    m_ctrlStatus = new QLabel("未连接：连接后在此控制板端灯效与显示模式", page);
    m_ctrlStatus->setWordWrap(true);

    v->addWidget(ledBox);
    v->addWidget(modeBox);
    v->addWidget(brightBox);
    v->addWidget(freqBox);
    v->addWidget(m_ctrlStatus);
    v->addStretch(1);
    return page;
}

// ---------------------------------------------------------------
// 第三个页面：表情包管理（列表 + 预览 + 上传 + 删除）
// ---------------------------------------------------------------
QWidget* MainWindow::buildGifPage() {
    QWidget* page = new QWidget(this);
    QHBoxLayout* h = new QHBoxLayout(page);

    // ---- 左：动画列表 + 操作按钮 ----
    QWidget* left = new QWidget(page);
    QVBoxLayout* lv = new QVBoxLayout(left);
    lv->addWidget(new QLabel("板端动画（/gifs）:", left));
    m_animList = new QListWidget(left);
    lv->addWidget(m_animList, 1);

    QHBoxLayout* btns = new QHBoxLayout;
    m_refreshBtn = new QPushButton("刷新列表", left);
    m_uploadBtn  = new QPushButton("上传 GIF", left);
    m_renameBtn  = new QPushButton("重命名", left);
    m_deleteBtn  = new QPushButton("删除选中", left);
    m_refreshBtn->setEnabled(false);
    m_uploadBtn->setEnabled(false);
    m_renameBtn->setEnabled(false);
    m_deleteBtn->setEnabled(false);
    btns->addWidget(m_refreshBtn);
    btns->addWidget(m_uploadBtn);
    btns->addWidget(m_renameBtn);
    btns->addWidget(m_deleteBtn);
    lv->addLayout(btns);

    // ---- 右：预览 + 进度 ----
    QWidget* right = new QWidget(page);
    QVBoxLayout* rv = new QVBoxLayout(right);
    rv->addWidget(new QLabel("预览（第一帧）:", right));
    m_previewLabel = new QLabel("连接板子后点选动画查看预览", right);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setMinimumSize(180, 180);
    m_previewLabel->setFrameShape(QFrame::StyledPanel);
    rv->addWidget(m_previewLabel, 1);

    rv->addSpacing(6);
    m_uploadBar = new QProgressBar(right);
    m_uploadBar->setRange(0, 100);
    m_uploadBar->setValue(0);
    rv->addWidget(m_uploadBar);

    m_animStatus = new QLabel("未连接", right);
    m_animStatus->setWordWrap(true);
    rv->addWidget(m_animStatus);

    h->addWidget(left, 1);
    h->addWidget(right, 1);
    return page;
}

// ---------------------------------------------------------------
// 槽
// ---------------------------------------------------------------
void MainWindow::onConnectClicked() {
    if (m_client->isConnected()) {
        m_client->disconnectFromHost();
        return;
    }
    const QString host = m_hostEdit->text().trimmed();
    if (host.isEmpty()) {
        onLog(QStringLiteral("[连接] IP 不能为空"));
        return;
    }
    m_client->connectToHost(host, static_cast<quint16>(m_portSpin->value()));
}

void MainWindow::onClientConnected() {
    setConnState("已连接", "#2ecc71");
    m_connectBtn->setText("断开");
    m_hostEdit->setEnabled(false);
    m_portSpin->setEnabled(false);
    m_client->requestStatus();              // 立即请求一次
    // 之后按控制页“状态/日志刷新频率”设置自动刷新（默认 3 秒）
    m_client->setAutoRequestInterval(m_logFreqCombo->currentData().toInt());

    // 控制页同步为“已连接”，并启用控制控件
    m_ctrlStatus->setText(QStringLiteral("已连接：点选下方选项即可控制板端灯效与显示模式"));
    m_ctrlStatus->setStyleSheet(QStringLiteral("color:#2ecc71;"));
    setControlEnabled(true);

    // 表情包管理页：启用按钮并拉取动画列表
    m_refreshBtn->setEnabled(true);
    m_uploadBtn->setEnabled(true);
    m_renameBtn->setEnabled(true);
    m_deleteBtn->setEnabled(true);
    m_animStatus->setText("已连接，正在获取动画列表...");
    m_client->requestAnimList();
}

void MainWindow::onClientDisconnected() {
    setConnState("未连接", "#888888");
    m_connectBtn->setText("连接");
    m_hostEdit->setEnabled(true);
    m_portSpin->setEnabled(true);
    m_client->setAutoRequestInterval(0);

    // 控制页同步为“未连接”，并禁用控制控件
    m_ctrlStatus->setText(QStringLiteral("未连接：连接后在此控制板端灯效与显示模式"));
    m_ctrlStatus->setStyleSheet(QString());
    setControlEnabled(false);

    // 表情包管理页恢复默认
    m_refreshBtn->setEnabled(false);
    m_uploadBtn->setEnabled(false);
    m_renameBtn->setEnabled(false);
    m_deleteBtn->setEnabled(false);
    m_animList->clear();
    m_previewLabel->setText("未连接");
    m_uploadBar->setValue(0);
    m_animStatus->setText("未连接");

    // 清空面板
    m_chipLabel->setText("--");
    m_coreFreqLabel->setText("--");
    m_fwLabel->setText("--");
    m_modeLabel->setText("--");
    m_uptimeLabel->setText("--");
    m_ipLabel->setText("--");
    m_heapBar->setValue(0);   m_heapLabel->setText("--");
    m_psramBar->setValue(0);  m_psramLabel->setText("--");
    m_heapMinLabel->setText("最小可用堆: --");
    m_sdStateLabel->setText("--");  m_sdBar->setValue(0);  m_sdLabel->setText("--");
    m_netStateLabel->setText("--"); m_rssiLabel->setText("--");
    m_upLabel->setText("--");       m_downLabel->setText("--");
    m_brightnessSlider->setValue(120);
    m_brightnessLabel->setText(QStringLiteral("亮度: %1 (%2%)")
                                   .arg(120).arg((120 * 100 + 127) / 255));
    m_uptimeMs = -1;
}

void MainWindow::onClientError(const QString& message) {
    setConnState("连接失败", "#e74c3c");
    onLog(QStringLiteral("[连接] 错误: %1").arg(message));
}

void MainWindow::onStatusReceived(const StatusData& s) {
    // 基本状态
    m_chipLabel->setText(s.chip.isEmpty() ? "--" : s.chip);
    m_coreFreqLabel->setText(QStringLiteral("%1 核 / %2 MHz").arg(s.cores).arg(s.freqMHz));
    m_fwLabel->setText(s.fw.isEmpty() ? "--" : s.fw);
    {
        const QString modeText = s.mode == "emoji" ? "表情包"
                               : s.mode == "clock" ? "时间屏幕"
                               : s.mode == "auto"  ? "双模式轮流" : s.mode;
        m_modeLabel->setText(modeText.isEmpty() ? "--" : modeText);
    }
    m_ipLabel->setText(s.localIp.isEmpty() ? "--" : s.localIp);

    m_uptimeMs = static_cast<qint64>(s.uptimeMs);
    m_uptimeLabel->setText(formatUptime(s.uptimeMs));

    // 内存
    if (s.heapTotal > 0) {
        const int pct = static_cast<int>(s.heapUsed() * 100 / s.heapTotal);
        m_heapBar->setValue(pct);
        m_heapLabel->setText(QStringLiteral("已用 %1 / %2  (%3%)")
                                 .arg(formatBytes(s.heapUsed()))
                                 .arg(formatBytes(s.heapTotal))
                                 .arg(pct));
    } else {
        m_heapBar->setValue(0);
        m_heapLabel->setText("--");
    }
    if (s.psramTotal > 0) {
        const int pct = static_cast<int>(s.psramUsed() * 100 / s.psramTotal);
        m_psramBar->setValue(pct);
        m_psramLabel->setText(QStringLiteral("已用 %1 / %2  (%3%)")
                                  .arg(formatBytes(s.psramUsed()))
                                  .arg(formatBytes(s.psramTotal))
                                  .arg(pct));
    } else {
        m_psramBar->setValue(0);
        m_psramLabel->setText("--");
    }
    m_heapMinLabel->setText(QStringLiteral("最小可用堆: %1").arg(formatBytes(s.heapMinFree)));

    // 存储
    if (s.sdReady && s.sdTotal > 0) {
        m_sdStateLabel->setText("SD 已就绪");
        const int pct = static_cast<int>(s.sdUsed * 100 / s.sdTotal);
        m_sdBar->setValue(pct);
        m_sdLabel->setText(QStringLiteral("已用 %1 / %2  (%3%)")
                               .arg(formatBytes(s.sdUsed))
                               .arg(formatBytes(s.sdTotal))
                               .arg(pct));
    } else {
        m_sdStateLabel->setText("SD 未就绪");
        m_sdBar->setValue(0);
        m_sdLabel->setText("--");
    }

    // 网络
    m_netStateLabel->setText(s.netConnected ? "已连接" : "未连接");
    m_rssiLabel->setText(QStringLiteral("%1 dBm").arg(s.rssi));
    m_upLabel->setText(formatRate(s.uploadBps));
    m_downLabel->setText(formatRate(s.downloadBps));

    // 同步控制页单选状态（QSignalBlocker 避免回环重复发指令）
    QSignalBlocker ledBlocker(m_ledGroup);
    QSignalBlocker modeBlocker(m_modeGroup);
    if      (s.ledStyle == "rainbow")    m_ledRainbow->setChecked(true);
    else if (s.ledStyle == "white_fade") m_ledWhite->setChecked(true);
    else if (s.ledStyle == "off")        m_ledOff->setChecked(true);
    else                                  m_ledDefault->setChecked(true);
    if      (s.mode == "emoji") m_modeEmoji->setChecked(true);
    else if (s.mode == "clock") m_modeClock->setChecked(true);
    else                         m_modeAuto->setChecked(true);

    // 同步控制页亮度滑块为板端实际亮度；
    // 正在拖滑块时跳过，避免 3 秒轮询把滑块拽回去（松手后以用户设置值为准）
    if (!m_brightnessSlider->isSliderDown())
        m_brightnessSlider->setValue(qBound(0, s.brightness, 255));
}

// 控制页：用户点了灯效单选 → 发给板子
void MainWindow::onLedStyleClicked(int id) {
    if (!m_client->isConnected()) {
        onLog(QStringLiteral("[控制] 未连接，无法设置灯效"));
        return;
    }
    static const char* styles[] = {"default", "rainbow", "white_fade", "off"};
    if (id < 0 || id > 3) return;
    m_client->setLedStyle(QString::fromLatin1(styles[id]));
}

// 控制页：用户点了显示模式单选 → 发给板子
void MainWindow::onModeClicked(int id) {
    if (!m_client->isConnected()) {
        onLog(QStringLiteral("[控制] 未连接，无法设置显示模式"));
        return;
    }
    static const char* modes[] = {"auto", "emoji", "clock"};
    if (id < 0 || id > 2) return;
    m_client->setDisplayMode(QString::fromLatin1(modes[id]));
}

// 控制页：亮度滑块松手 → 发给板子（拖动过程不发送，只在松手时发一次）
void MainWindow::onBrightnessChanged(int value) {
    if (!m_client->isConnected()) {
        onLog(QStringLiteral("[控制] 未连接，无法设置亮度"));
        return;
    }
    m_client->setBrightness(qBound(0, value, 255));
}

// 板子确认了控制指令
void MainWindow::onCommandAcked(const QString& cmd, bool ok) {
    // 删除动画：成功则刷新列表
    if (cmd == "del_anim") {
        if (ok) {
            m_animStatus->setText("删除成功");
            m_client->requestAnimList();
        } else {
            m_animStatus->setText("删除失败：名称不存在或非法");
        }
        return;
    }
    // 重命名动画：成功则刷新列表（并选中新名称）
    if (cmd == "rename_anim") {
        if (ok) {
            m_animStatus->setText("重命名成功");
            m_client->requestAnimList();
        } else {
            m_animStatus->setText("重命名失败：名称非法、源不存在或新名称已存在");
        }
        return;
    }
    // 预览取帧失败：再试一次根目录直放的帧（旧工具可能没建 frames/ 子目录）
    if (cmd == "get_file" && !ok) {
        if (!m_previewAnim.isEmpty() && !m_previewFallback) {
            m_previewFallback = true;
            m_client->fetchFile(QStringLiteral("/gifs/%1/0000.png").arg(m_previewAnim));
        } else {
            m_previewLabel->setText("无预览（找不到帧文件）");
        }
        return;
    }

    const QString name = cmd == "set_mode"      ? "显示模式"
                       : cmd == "set_led"       ? "灯效"
                       : cmd == "set_brightness" ? "背光亮度" : cmd;
    if (ok) {
        m_ctrlStatus->setText(QStringLiteral("✓ %1 已应用到板子").arg(name));
        m_ctrlStatus->setStyleSheet(QStringLiteral("color:#2ecc71;"));
    } else {
        m_ctrlStatus->setText(QStringLiteral("✗ %1 应用失败（参数不识别）").arg(name));
        m_ctrlStatus->setStyleSheet(QStringLiteral("color:#e74c3c;"));
    }
}

// ---------------------------------------------------------------
// 表情包管理页槽
// ---------------------------------------------------------------
void MainWindow::onAnimListReceived(const QStringList& anims) {
    m_animList->clear();
    m_animList->addItems(anims);
    m_animStatus->setText(QStringLiteral("共 %1 个动画").arg(anims.size()));
    if (!m_pendingSelect.isEmpty()) {
        const int row = anims.indexOf(m_pendingSelect);
        if (row >= 0) {
            m_animList->setCurrentRow(row);
            onAnimSelected(row);
        }
        m_pendingSelect.clear();
    }
}

void MainWindow::onAnimSelected(int row) {
    QListWidgetItem* it = m_animList->item(row);
    if (!it) return;
    m_previewAnim = it->text();
    m_previewFallback = false;
    m_previewLabel->setText("加载预览...");
    m_client->fetchFile(QStringLiteral("/gifs/%1/frames/0000.png").arg(m_previewAnim));
}

void MainWindow::onRefreshAnims() {
    m_client->requestAnimList();
}

void MainWindow::onDeleteAnim() {
    QListWidgetItem* it = m_animList->currentItem();
    if (!it) {
        m_animStatus->setText("请先在列表中选择要删除的动画");
        return;
    }
    const QString name = it->text();
    const auto ret = QMessageBox::question(this, "删除动画",
                                           QStringLiteral("确定删除 /gifs/%1 吗？").arg(name));
    if (ret != QMessageBox::Yes) return;
    m_client->deleteAnimation(name);
    m_animStatus->setText(QStringLiteral("正在删除 %1 ...").arg(name));
}

void MainWindow::onRenameAnim() {
    QListWidgetItem* it = m_animList->currentItem();
    if (!it) {
        m_animStatus->setText("请先在列表中选择要重命名的动画");
        return;
    }
    const QString oldName = it->text();
    const QString rawName = QInputDialog::getText(this, "重命名动画",
                                                  QStringLiteral("板端文件夹名（/gifs/<名称>），当前：%1")
                                                      .arg(oldName),
                                                  QLineEdit::Normal, oldName);
    if (rawName.isEmpty() || rawName == oldName) return;
    // 与板端校验一致：允许中文等 UTF-8 名称和空格，
    // 只去掉路径分隔符 / FAT 非法字符 / 控制字符
    QString name;
    for (const QChar& c : rawName) {
        const ushort u = c.unicode();
        if (u < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            continue;
        name += c;
    }
    if (name.trimmed().isEmpty()) {
        m_animStatus->setText("名称不合法（不能为空/仅空白）");
        return;
    }
    m_pendingSelect = name;                    // 刷新列表后自动选中新名称
    m_animStatus->setText(QStringLiteral("正在重命名 %1 → %2 ...").arg(oldName, name));
    m_client->renameAnimation(oldName, name);
}

void MainWindow::onUploadAnim() {
    if (!m_client->isConnected()) {
        m_animStatus->setText("未连接：先连接板子再上传");
        return;
    }
    const QString gif = QFileDialog::getOpenFileName(this, "选择原始 GIF", QString(),
                                                     "GIF 动画 (*.gif);;所有文件 (*.*)");
    if (gif.isEmpty()) return;

    // 默认名字 = GIF 文件名，只保留安全字符，避免 SD 路径出问题
    QString safe;
    for (const QChar& c : QFileInfo(gif).completeBaseName()) {
        if (c.isLetterOrNumber() || c == '_' || c == '-') safe += c;
    }
    if (safe.isEmpty()) safe = QStringLiteral("anim");
    const QString rawName = QInputDialog::getText(this, "动画名称",
                                                  "板端文件夹名（/gifs/<名称>）：",
                                                  QLineEdit::Normal, safe);
    if (rawName.isEmpty()) return;
    // 用户可能输入了空格/引号等，统一过滤成安全字符，避免 SD 路径和 JSON 出问题
    QString name;
    for (const QChar& c : rawName) {
        if (c.isLetterOrNumber() || c == '_' || c == '-') name += c;
    }
    if (name.isEmpty()) name = QStringLiteral("anim");

    const QString outDir = toolsDir() + "/output/" + name;
    QDir(outDir).removeRecursively();          // 清掉旧输出，避免混入旧帧

    m_uploadNamePending = name;
    m_pendingSelect = name;
    m_animStatus->setText("正在调用 run.bat 处理 GIF...（需已安装 Python + Pillow + numpy）");

    if (m_proc) {
        if (m_proc->state() != QProcess::NotRunning) m_proc->kill();
        delete m_proc;
    }
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);
#ifdef Q_OS_WIN
    // 隐藏 run.bat 的控制台黑窗（GUI 程序启动 .bat 默认会弹 cmd 窗口）
    m_proc->setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
#endif
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &MainWindow::onProcessFinished);
    m_proc->start(toolsDir() + "/run.bat", QStringList() << gif << outDir);
}

void MainWindow::onProcessFinished(int exitCode, QProcess::ExitStatus status) {
    const QByteArray out = m_proc ? m_proc->readAllStandardOutput() : QByteArray();
    const QByteArray err = m_proc ? m_proc->readAllStandardError() : QByteArray();
    const QString text = QString::fromLocal8Bit(out + err).trimmed();

    if (exitCode == 0 && status == QProcess::NormalExit) {
        const QString outDir = toolsDir() + "/output/" + m_uploadNamePending;
        if (QFileInfo::exists(outDir + "/manifest.txt")) {
            m_animStatus->setText("处理完成，正在上传到板子...");
            m_client->uploadAnimation(m_uploadNamePending, outDir);
        } else {
            m_animStatus->setText(QStringLiteral("处理失败：未生成 manifest.txt\n%1")
                                      .arg(text.right(300)));
        }
    } else {
        m_animStatus->setText(QStringLiteral("处理失败（exit=%1）\n%2")
                                  .arg(exitCode).arg(text.right(300)));
    }
}

void MainWindow::onUploadProgress(int done, int total) {
    m_uploadBar->setRange(0, qMax(1, total));
    m_uploadBar->setValue(done);
    m_animStatus->setText(QStringLiteral("上传中 %1 / %2 ...").arg(done).arg(total));
}

void MainWindow::onUploadFinished(const QString& name, bool ok, const QString& msg) {
    m_uploadBar->setValue(0);
    if (ok) {
        m_animStatus->setText(QStringLiteral("✓ %1 已上传到板子").arg(name));
        m_client->requestAnimList();        // 刷新列表（会自动选中刚上传的）
    } else {
        m_animStatus->setText(QStringLiteral("✗ %1 上传失败：%2").arg(name, msg));
    }
}

void MainWindow::onFileReceived(const QString& path, const QByteArray& data) {
    Q_UNUSED(path)
    QPixmap pm;
    if (!pm.loadFromData(data, "PNG")) {
        m_previewLabel->setText("无法解析 PNG 预览");
        return;
    }
    m_previewLabel->setPixmap(pm.scaled(m_previewLabel->size(),
                                        Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void MainWindow::onLog(const QString& line) {
    m_log->appendPlainText(QStringLiteral("[%1] %2")
                               .arg(QDateTime::currentDateTime().toString("HH:mm:ss"), line));
}

QString MainWindow::toolsDir() const {
    // run.bat / gif_prepare.py 由 CMake 在构建后复制到可执行文件旁的 tools/
    return QCoreApplication::applicationDirPath() + "/tools";
}

// 控制页控件随连接状态启用/禁用（避免“连不上还狂点”的困惑）
void MainWindow::setControlEnabled(bool en) {
    m_ledDefault->setEnabled(en);
    m_ledRainbow->setEnabled(en);
    m_ledWhite->setEnabled(en);
    m_ledOff->setEnabled(en);
    m_modeAuto->setEnabled(en);
    m_modeEmoji->setEnabled(en);
    m_modeClock->setEnabled(en);
    m_brightnessSlider->setEnabled(en);
}

// ---------------------------------------------------------------
// 工具
// ---------------------------------------------------------------
void MainWindow::setConnState(const QString& text, const QString& color) {
    m_connStateLabel->setText(text);
    m_connDot->setStyleSheet(QStringLiteral("background:%1;border-radius:7px;").arg(color));
}

QString MainWindow::formatBytes(quint64 v) {
    if (v >= (1024ull * 1024 * 1024)) return QString::number(v / 1073741824.0, 'f', 2) + " GB";
    if (v >= (1024ull * 1024))        return QString::number(v / 1048576.0, 'f', 1) + " MB";
    if (v >= 1024ull)                 return QString::number(v / 1024.0, 'f', 1) + " KB";
    return QString::number(v) + " B";
}

QString MainWindow::formatRate(quint64 bps) {
    if (bps >= 1048576ull) return QString::number(bps / 1048576.0, 'f', 2) + " MB/s";
    if (bps >= 1024ull)    return QString::number(bps / 1024.0, 'f', 1) + " KB/s";
    return QString::number(bps) + " B/s";
}

QString MainWindow::formatUptime(quint64 ms) {
    const quint64 sec = ms / 1000;
    const quint64 d   = sec / 86400;
    const quint64 h   = (sec % 86400) / 3600;
    const quint64 m   = (sec % 3600) / 60;
    const quint64 s   = sec % 60;

    QString out = QStringLiteral("%1:%2:%3")
                      .arg(h, 2, 10, QLatin1Char('0'))
                      .arg(m, 2, 10, QLatin1Char('0'))
                      .arg(s, 2, 10, QLatin1Char('0'));
    if (d > 0) out = QString::number(d) + " 天 " + out;
    return out;
}
