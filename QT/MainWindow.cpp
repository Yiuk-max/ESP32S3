// MainWindow.cpp — 主窗口核心：构造函数 + 监控页 + 设置页容器 + 连接/状态/通用工具
// 页面与槽按职责拆分（类成员函数可分布多个 .cpp）：
//   MainWindowControlPage.cpp  设置页·显示与亮度子页（灯效/模式/亮度）
//   MainWindowGifPage.cpp      表情包管理页
//   MainWindowAiPage.cpp       设置页·AI 设置子页
//   MainWindowWifiPage.cpp     设置页·配网子页
#include "MainWindow.h"
#include "ChatPage.h"
#include "MainWindowSensorPage.h"
#include "Autostart.h"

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
#include <QCheckBox>
#include <QCoreApplication>
#include <QResizeEvent>
#include <QTableWidget>
#include <QHeaderView>
#include <QNetworkInterface>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QAction>
#include <QCloseEvent>
#include <QEvent>
#include <QApplication>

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

    // 五个页面：监控 / 表情包管理 / AI 对话 / 传感器面板 / 设置（最后，内含 显示与亮度/AI/配网）
    QTabWidget* tabs = new QTabWidget(central);
    m_tabs = tabs;   // 自动切到“设置 → 配网”页用
    QWidget* monPage = new QWidget(tabs);
    QVBoxLayout* monLay = new QVBoxLayout(monPage);
    monLay->addWidget(connBox);
    monLay->addLayout(grid, 1);
    monLay->addWidget(logBox, 1);
    tabs->addTab(monPage, QStringLiteral("监控"));
    tabs->addTab(buildGifPage(), QStringLiteral("表情包管理"));
    tabs->addTab(buildChatPage(), QStringLiteral("AI 对话"));
    tabs->addTab(buildSensorPage(), QStringLiteral("传感器面板"));
    tabs->addTab(buildSettingsPage(), QStringLiteral("设置"));
    // 顶部标签：选中态加蓝色下划线 + 浅蓝底，避免与页面内容混淆
    tabs->setStyleSheet(QStringLiteral(R"(
        QTabBar::tab {
            background: transparent; color: #55555c;
            padding: 8px 16px; margin-right: 2px;
            border: none; border-bottom: 2px solid transparent;
            font-size: 13px;
        }
        QTabBar::tab:selected {
            color: #1f6feb; border-bottom: 2px solid #1f6feb;
            background: rgba(31, 111, 235, 0.10); font-weight: 600;
        }
        QTabBar::tab:hover:!selected { color: #333333; background: rgba(0, 0, 0, 0.05); }
        QTabWidget::pane { border: none; }
    )"));
    root->addWidget(tabs);
    setCentralWidget(central);

    // 信号
    connect(m_connectBtn, &QPushButton::clicked, this, &MainWindow::onConnectClicked);
    connect(m_autostartCheck, &QCheckBox::toggled, this, &MainWindow::onAutostartToggled);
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
                // 本地配置持久化：刷新频率一改就记住，下次启动沿用
                m_localCfg.logFreqMs = m_logFreqCombo->currentData().toInt();
                saveLocalConfig();
                if (m_client->isConnected())
                    m_client->setAutoRequestInterval(m_logFreqCombo->currentData().toInt());
            });

    // 表情包管理页
    connect(m_client, &TelemetryClient::animListReceived, this, &MainWindow::onAnimListReceived);
    connect(m_client, &TelemetryClient::aiConfigReceived, this, &MainWindow::onAiConfigReceived);
    connect(m_client, &TelemetryClient::uploadProgress,   this, &MainWindow::onUploadProgress);
    connect(m_client, &TelemetryClient::uploadFinished,   this, &MainWindow::onUploadFinished);
    connect(m_client, &TelemetryClient::fileReceived,     this, &MainWindow::onFileReceived);
    connect(m_animList, &QListWidget::currentRowChanged,  this, &MainWindow::onAnimSelected);
    connect(m_refreshBtn, &QPushButton::clicked, this, &MainWindow::onRefreshAnims);
    connect(m_playBtn,    &QPushButton::clicked, this, &MainWindow::onPlayAnim);
    connect(m_uploadBtn,  &QPushButton::clicked, this, &MainWindow::onUploadAnim);
    connect(m_renameBtn,  &QPushButton::clicked, this, &MainWindow::onRenameAnim);
    connect(m_deleteBtn,  &QPushButton::clicked, this, &MainWindow::onDeleteAnim);
    connect(m_aiSaveBtn,  &QPushButton::clicked, this, &MainWindow::onAiSaveClicked);

    // 设置页·配网子页
    connect(m_client, &TelemetryClient::wifiConfigReceived, this, &MainWindow::onWifiConfigReceived);
    connect(m_wifiAddBtn,   &QPushButton::clicked, this, &MainWindow::onAddWifiClicked);

    // AI 对话页：板端动画列表同步给聊天页（注入 system prompt，供 AI 准确调用 play_emoji）
    connect(m_client, &TelemetryClient::animListReceived, m_chatPage, &ChatPage::onBoardAnimList);
    // AI 对话页：右上角 toast（未连接等）统一由主窗口显示
    connect(m_chatPage, &ChatPage::toastRequested, this, &MainWindow::showToast);

    // 传感器面板页：toast / 日志统一由主窗口显示
    connect(m_sensorPage, &MainWindowSensorPage::toastRequested, this, &MainWindow::showToast);
    connect(m_sensorPage, &MainWindowSensorPage::logRequested, this, &MainWindow::onLog);

    // 运行时长本地走秒（两次状态之间也连续走动）
    QTimer* upTimer = new QTimer(this);
    connect(upTimer, &QTimer::timeout, this, [this]() {
        if (m_uptimeMs >= 0) {
            m_uptimeMs += 1000;
            m_uptimeLabel->setText(formatUptime(static_cast<quint64>(m_uptimeMs)));
        }
    });
    upTimer->start(1000);

    // 配网自动探测：未连接且本机处于设备热点网段(192.168.4.x)时，
    // 自动尝试连接板子热点 IP 192.168.4.1 → 连上后自动切到“设置 → 配网”页
    m_provProbeTimer = new QTimer(this);
    m_provProbeTimer->setInterval(5000);
    connect(m_provProbeTimer, &QTimer::timeout, this, &MainWindow::onProvProbeTimeout);
    m_provProbeTimer->start();

    // 断线自动重连（监控模式）：连接断开/失败后每 10s 尝试一次，最多 10 次
    // （电脑睡眠、热点切换、板子重启等造成的掉线，醒来/恢复后自动回连）
    m_reconnectTimer = new QTimer(this);
    m_reconnectTimer->setInterval(10000);
    connect(m_reconnectTimer, &QTimer::timeout, this, &MainWindow::onReconnectTick);

    // ---- 全局右上角 toast 弹窗（挂在主窗口上，可覆盖 tab 栏区域） ----
    m_toastHost = new QWidget(this);
    m_toastHost->setObjectName("toastHost");
    m_toastHost->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_toastHost->hide();
    m_toastLay = new QVBoxLayout(m_toastHost);
    m_toastLay->setContentsMargins(0, 0, 0, 0);
    m_toastLay->setSpacing(8);
    m_toastLay->setAlignment(Qt::AlignTop | Qt::AlignRight);

    // 本地配置：启动时读取（无文件则按默认参数新建），应用到连接框/日志刷新频率
    loadLocalConfig();

    // 系统托盘：最小化/关闭时收进托盘（托盘菜单“退出”才是真正退出）
    initTray();

    // 开机自启动：勾选状态以“启动”文件夹快捷方式是否真实存在为准
    {
        QSignalBlocker b(m_autostartCheck);
        m_autostartCheck->setChecked(Autostart::isEnabled());
    }

    setConnState("未连接", "#888888");
    onLog(QStringLiteral("就绪：输入板子 IP 后点击“连接”（默认端口 %1）").arg(m_portSpin->value()));
}

// ---------------------------------------------------------------
// 监控页 UI 构建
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

    // 开机自启动：在“启动”文件夹创建快捷方式（不修改注册表），开机直接进托盘
    lay->addSpacing(16);
    m_autostartCheck = new QCheckBox(QStringLiteral("开机自启动（托盘运行）"), box);
    m_autostartCheck->setToolTip(QStringLiteral("勾选后开机自动运行本程序并直接进入系统托盘。\n"
                                                "实现方式：在系统“启动”文件夹创建快捷方式，不修改注册表。"));
    lay->addWidget(m_autostartCheck);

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
// 槽：连接
// ---------------------------------------------------------------
void MainWindow::onConnectClicked() {
    if (m_client->isConnected()) {
        m_manualDisconnect = true;          // 手动断开：不自动重连
        m_client->disconnectFromHost();
        stopAutoReconnect();
        return;
    }
    stopAutoReconnect();                    // 手动接管连接：取消挂起的自动重连
    m_manualDisconnect = false;
    const QString host = m_hostEdit->text().trimmed();
    if (host.isEmpty()) {
        onLog(QStringLiteral("[连接] IP 不能为空"));
        return;
    }
    // 记住最近一次使用的连接参数，下次启动自动带上
    m_localCfg.host = host;
    m_localCfg.port = m_portSpin->value();
    saveLocalConfig();
    m_autoProvProbe = false;   // 手动连接：失败按正常报错处理
    m_client->connectToHost(host, static_cast<quint16>(m_portSpin->value()));
}

void MainWindow::onClientConnected() {
    stopAutoReconnect();                    // 连接成功：取消自动重连计划
    m_manualDisconnect = false;
    m_autoProvProbe = false;    // 连接成功（无论手动/自动探测）
    m_boardApMode = false;      // 待 status/wifi_config 回报最新 AP 状态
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
    m_playBtn->setEnabled(true);
    m_uploadBtn->setEnabled(true);
    m_renameBtn->setEnabled(true);
    m_deleteBtn->setEnabled(true);
    m_animStatus->setText("已连接，正在获取动画列表...");
    m_client->requestAnimList();

    // 设置页·AI 设置子页：启用控件并读取板端配置
    m_aiVendor->setEnabled(true);
    m_aiBaseUrl->setEnabled(true);
    m_aiModel->setEnabled(true);
    m_aiApiKey->setEnabled(true);
    m_aiPrompt->setEnabled(true);
    m_aiSaveBtn->setEnabled(true);
    m_client->requestAiConfig();   // 回读板端配置

    // 传感器面板页：启用推送相关控件
    if (m_sensorPage) m_sensorPage->onClientConnected();

    // 设置页·配网子页：启用控件并读取板端网络配置
    m_wifiSsidEdit->setEnabled(true);
    m_wifiPassEdit->setEnabled(true);
    m_wifiAddBtn->setEnabled(true);
    m_wifiStatus->setText("已连接，正在读取板端网络配置...");
    m_wifiStatus->setStyleSheet(QString());
    m_client->requestWifiConfig();
}

void MainWindow::onClientDisconnected() {
    const bool manual = m_manualDisconnect;   // 手动断开本次不自动重连
    m_manualDisconnect = false;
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
    m_playBtn->setEnabled(false);
    m_uploadBtn->setEnabled(false);
    m_renameBtn->setEnabled(false);
    m_deleteBtn->setEnabled(false);
    m_animList->clear();
    m_previewLabel->setText("未连接");
    m_uploadBar->setValue(0);
    m_animStatus->setText("未连接");

    // 设置页·AI 设置子页复位
    m_aiVendor->setEnabled(false);
    m_aiBaseUrl->setEnabled(false);
    m_aiModel->setEnabled(false);
    m_aiApiKey->setEnabled(false);
    m_aiPrompt->setEnabled(false);
    m_aiSaveBtn->setEnabled(false);
    m_aiApiKey->clear();
    m_aiKeyState->setText("板端未设置 API Key");
    m_aiStatus->setText("未连接：连接后在此修改 AI 配置");

    // 传感器面板页：停止推送、禁用按钮（LHM 采集仍可用）
    if (m_sensorPage) m_sensorPage->onClientDisconnected();

    // 设置页·配网子页复位
    m_wifiSsidEdit->setEnabled(false);
    m_wifiPassEdit->setEnabled(false);
    m_wifiAddBtn->setEnabled(false);
    m_wifiSsidEdit->clear();
    m_wifiPassEdit->clear();
    m_wifiTable->setRowCount(0);
    m_wifiApLabel->setText("未连接");
    m_wifiApLabel->setStyleSheet(QString());
    m_wifiStatus->setText("未连接。设备首次使用：连上设备热点 esp32s3（开放网络）后，"
                          "本程序会自动连接 192.168.4.1 并进入本页配网。");
    m_wifiStatus->setStyleSheet(QString());
    m_boardApMode = false;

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

    // 非手动断开 → 启动自动重连（10s 一次，最多 10 次）；睡眠/断网恢复后自动回连
    if (!manual) startAutoReconnect();
}

void MainWindow::onClientError(const QString& message) {
    // 配网自动探测的失败连接：不刷红、日志节流（每 60s 一条），避免每 5s 一次刷屏
    if (m_autoProvProbe) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - m_lastAutoProvErrLog >= 60000) {
            m_lastAutoProvErrLog = now;
            onLog(QStringLiteral("[配网] 自动连接 192.168.4.1:%1 失败（%2），将继续重试")
                      .arg(m_portSpin->value()).arg(message));
        }
        return;
    }
    setConnState("连接失败", "#e74c3c");
    onLog(QStringLiteral("[连接] 错误: %1").arg(message));
    startAutoReconnect();   // 连接失败（板子/网络不可达）也进入自动重连
}

// ---------------------------------------------------------------
// 断线自动重连（监控模式）：断开后每 10s 尝试一次，最多 10 次。
// 启动条件：非手动断开、不在配网热点网段（配网交给 onProvProbeTimeout）、已有连接参数。
// 重连成功由 onClientConnected 停止；手动连接/断开也会停止。
// ---------------------------------------------------------------
void MainWindow::startAutoReconnect() {
    if (m_manualDisconnect) return;                 // 用户手动断开：不自动重连
    if (m_client->isConnected() || m_client->isConnecting()) return;
    if (onProvisioningNetwork()) return;            // 板子配网热点网段：交给配网自动探测
    if (m_localCfg.host.isEmpty()) return;          // 无连接参数
    if (m_reconnectTimer->isActive()) return;       // 已在重连计划中（不重置次数）
    m_reconnectAttempts = 0;
    m_reconnectTimer->start();
    onLog(QStringLiteral("[重连] 连接断开，10 秒后自动重连（最多 %1 次）")
              .arg(kMaxReconnectAttempts));
}

void MainWindow::stopAutoReconnect() {
    if (m_reconnectTimer) m_reconnectTimer->stop();
    m_reconnectAttempts = 0;
}

void MainWindow::onReconnectTick() {
    if (m_client->isConnected()) { stopAutoReconnect(); return; }
    if (m_manualDisconnect)      { stopAutoReconnect(); return; }
    if (++m_reconnectAttempts > kMaxReconnectAttempts) {
        m_reconnectTimer->stop();
        m_reconnectAttempts = 0;
        onLog(QStringLiteral("[重连] 已尝试 %1 次均失败，停止自动重连（请检查板子/网络后手动连接）")
                  .arg(kMaxReconnectAttempts));
        return;
    }
    onLog(QStringLiteral("[重连] 第 %1/%2 次尝试连接 %3:%4 ...")
              .arg(m_reconnectAttempts)
              .arg(kMaxReconnectAttempts)
              .arg(m_localCfg.host)
              .arg(m_localCfg.port));
    m_client->connectToHost(m_localCfg.host, static_cast<quint16>(m_localCfg.port));
}

// 配网自动探测：本机已连上设备热点网段(192.168.4.x) 且未连接时，
// 自动连板子热点 IP 192.168.4.1（开放热点，连上后即进入配网页）
void MainWindow::onProvProbeTimeout() {
    if (m_client->isConnected() || m_client->isConnecting()) return;
    if (!onProvisioningNetwork()) return;              // 不在设备热点网段：不探测
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lastProvProbeAt < 10000) return;       // 节流：最多 10s 一次
    m_lastProvProbeAt = now;
    m_autoProvProbe = true;                            // 标记为自动探测连接（失败不刷屏）
    m_client->connectToHost(QStringLiteral("192.168.4.1"),
                            static_cast<quint16>(m_portSpin->value()));
}

// 本机任意网卡是否持有 192.168.4.x 的 IPv4 地址
// （板子配网热点默认网段：连上 esp32s3 后本机会被分配 192.168.4.2+，热点 IP 即 .1）
bool MainWindow::onProvisioningNetwork() const {
    const QList<QNetworkInterface> ifaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& iface : ifaces) {
        if (!(iface.flags() & QNetworkInterface::IsUp)) continue;
        if (iface.flags() & QNetworkInterface::IsLoopBack) continue;
        const QList<QNetworkAddressEntry> entries = iface.addressEntries();
        for (const QNetworkAddressEntry& e : entries) {
            if (e.ip().protocol() != QAbstractSocket::IPv4Protocol) continue;
            if (e.ip().toString().startsWith(QStringLiteral("192.168.4."))) return true;
        }
    }
    return false;
}

void MainWindow::onStatusReceived(const StatusData& s) {
    // 基本状态
    m_chipLabel->setText(s.chip.isEmpty() ? "--" : s.chip);
    m_coreFreqLabel->setText(QStringLiteral("%1 核 / %2 MHz").arg(s.cores).arg(s.freqMHz));
    m_fwLabel->setText(s.fw.isEmpty() ? "--" : s.fw);
    {
        const QString modeText = s.mode == "emoji" ? "表情包"
                               : s.mode == "clock" ? "时间屏幕"
                               : s.mode == "sensor" ? "传感器面板"
                               : s.mode == "auto"  ? "双模式轮流" : s.mode;
        m_modeLabel->setText(modeText.isEmpty() ? "--" : modeText);
    }
    m_ipLabel->setText(s.localIp.isEmpty() ? "--" : s.localIp);

    // 设置页·配网子页：板端是否处于配网(AP)热点模式
    // 上升沿（由非配网 → 配网）自动切到“设置 → 配网”子页，用户可直接添加 Wi-Fi
    if (s.apMode) {
        if (!m_boardApMode) {
            m_boardApMode = true;
            switchToWifiPage();
            showToast(QStringLiteral("板端处于配网模式，请在“设置 → 配网”页添加 Wi-Fi"), false);
        }
        m_wifiApLabel->setText(QStringLiteral("⚠ 板端处于配网热点模式（无网络配置或全部连不上）"));
        m_wifiApLabel->setStyleSheet(QStringLiteral("color:#b45309;background:#fef3c7;border-radius:4px;padding:6px 10px;font-weight:600;"));
    } else {
        m_boardApMode = false;
        m_wifiApLabel->setText(QStringLiteral("板端已联网（非配网模式）"));
        m_wifiApLabel->setStyleSheet(QStringLiteral("color:#16a34a;background:#ecfdf5;border-radius:4px;padding:6px 10px;"));
    }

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
        // FAT 下板端 SD.usedBytes() 可能不准（曾见返回 0/异常值）：0 或超总容量按“未用”处理，
        // 与板端时钟屏同一兜底逻辑，避免百分比异常
        const quint64 sdUsed = (s.sdUsed > 0 && s.sdUsed < s.sdTotal) ? s.sdUsed : 0;
        const int pct = static_cast<int>(sdUsed * 100 / s.sdTotal);
        m_sdBar->setValue(pct);
        m_sdLabel->setText(QStringLiteral("已用 %1 / %2  (%3%)")
                               .arg(formatBytes(sdUsed))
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
    if      (s.mode == "emoji")  m_modeEmoji->setChecked(true);
    else if (s.mode == "clock")  m_modeClock->setChecked(true);
    else if (s.mode == "sensor") m_modeSensor->setChecked(true);
    else                          m_modeAuto->setChecked(true);

    // 同步控制页亮度滑块为板端实际亮度；
    // 正在拖滑块时跳过，避免 3 秒轮询把滑块拽回去（松手后以用户设置值为准）
    if (!m_brightnessSlider->isSliderDown())
        m_brightnessSlider->setValue(qBound(0, s.brightness, 255));

    // 传感器面板页：底部状态栏（IP / WIFI）用板端数据
    if (m_sensorPage) m_sensorPage->onStatusData(s);
}

// 板子确认了控制指令（按命令分发给各页面状态标签）
void MainWindow::onCommandAcked(const QString& cmd, bool ok) {
    // 板端不认识的命令（如旧固件对 sensor_* 的应答）：忽略，避免控制页刷红
    if (cmd == "unknown") return;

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
    // AI 配置：保存成功后回读确认（含新 Key 掩码）
    if (cmd == "set_ai_config") {
        if (ok) {
            m_aiStatus->setText("✓ 已保存");
            m_client->requestAiConfig();
        } else {
            m_aiStatus->setText("✗ 保存失败");
        }
        return;
    }
    // AI function_calling：板子确认开始播放指定表情包
    if (cmd == "play_anim") {
        if (m_chatPage) m_chatPage->notifyPlayAnimResult(ok);
        return;
    }
    // 设置页·配网子页：新增/更新网络配置的 ack
    if (cmd == "add_wifi_config") {
        if (ok) {
            m_wifiStatus->setText("✓ 已保存，板端正在连接新网络...");
            m_wifiStatus->setStyleSheet(QStringLiteral("color:#2ecc71;"));
            m_wifiSsidEdit->clear();
            m_wifiPassEdit->clear();
            m_client->requestWifiConfig();   // 回读最新配置（含配网模式状态）
        } else {
            m_wifiStatus->setText("✗ 添加失败（名称非法或已满 3 个）");
            m_wifiStatus->setStyleSheet(QStringLiteral("color:#e74c3c;"));
        }
        return;
    }
    // 设置页·配网子页：删除单个网络配置的 ack（删除当前连接的网络时板端会自动重连剩余网络）
    if (cmd == "remove_wifi_config") {
        if (ok) {
            m_wifiStatus->setText("✓ 已删除");
            m_wifiStatus->setStyleSheet(QStringLiteral("color:#2ecc71;"));
            m_client->requestWifiConfig();   // 回读最新配置
        } else {
            m_wifiStatus->setText("✗ 删除失败（该网络不存在）");
            m_wifiStatus->setStyleSheet(QStringLiteral("color:#e74c3c;"));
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

    // 传感器面板页：同步 set_mode / sensor_clear / sensor_batch 的 ack
    if (m_sensorPage) m_sensorPage->onCommandAcked(cmd, ok);
}

void MainWindow::onLog(const QString& line) {
    m_log->appendPlainText(QStringLiteral("[%1] %2")
                               .arg(QDateTime::currentDateTime().toString("HH:mm:ss"), line));
}

// ---------------------------------------------------------------
// 本地配置（config.json）：启动读取并应用 / 界面变更时保存
// ---------------------------------------------------------------
void MainWindow::loadLocalConfig() {
    m_localCfg = LocalConfig::load();

    m_hostEdit->setText(m_localCfg.host);
    m_portSpin->setValue(m_localCfg.port);

    // 日志刷新频率：按配置值选中对应下拉项（找不到则保持默认项）
    const int idx = m_logFreqCombo->findData(m_localCfg.logFreqMs);
    if (idx >= 0) m_logFreqCombo->setCurrentIndex(idx);

    onLog(QStringLiteral("已加载本地配置：%1:%2，日志刷新 %3 ms")
              .arg(m_localCfg.host)
              .arg(m_localCfg.port)
              .arg(m_localCfg.logFreqMs));

    // 启动后成功读到上次配置 → 直接用上次的 IP/端口尝试连接一次
    // （首次启动/文件损坏回退默认值时 loaded=false，不自动连）
    if (m_localCfg.loaded) {
        onLog(QStringLiteral("[连接] 检测到上次配置，自动连接 %1:%2 ...")
                  .arg(m_localCfg.host).arg(m_localCfg.port));
        m_client->connectToHost(m_localCfg.host, static_cast<quint16>(m_localCfg.port));
    }
}

void MainWindow::saveLocalConfig() {
    if (LocalConfig::save(m_localCfg))
        onLog(QStringLiteral("[配置] 已保存到 %1").arg(LocalConfig::filePath()));
}

// ---------------------------------------------------------------
// AI 对话页（DeepSeek function_calling → 板子播表情包）
// ---------------------------------------------------------------
QWidget* MainWindow::buildChatPage() {
    m_chatPage = new ChatPage(m_client, this);
    return m_chatPage;
}

// ---------------------------------------------------------------
// 传感器面板页（LHM 采集 → sensor_batch 推送板子）
// ---------------------------------------------------------------
QWidget* MainWindow::buildSensorPage() {
    m_sensorPage = new MainWindowSensorPage(m_client, this);
    return m_sensorPage;
}

// ---------------------------------------------------------------
// 设置页（最后一个 Tab）：内含 显示与亮度 / AI 设置 / 配网 三个子页
// ---------------------------------------------------------------
QWidget* MainWindow::buildSettingsPage() {
    // 设置页（主 Tab 最后一页）：内部用独立 QTabWidget 承载三个子页。
    // 注意两点：① 用普通 QWidget 容器包裹内层 QTabWidget，而不是直接把 QTabWidget 当外层 tab 页，
    //    避免嵌套 QTabWidget 在 reparent 到外层 pane 时布局异常导致子标签不显示；
    // ② 内层 QTabWidget 单独设置样式表，不继承主 Tab 的透明样式，确保“显示与亮度/AI 设置/配网”三个子标签始终可见。
    QWidget* page = new QWidget(this);
    QVBoxLayout* lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 0, 0, 0);

    m_settingsTabs = new QTabWidget(page);
    m_settingsTabs->setStyleSheet(QStringLiteral(
        "QTabWidget::pane { border: none; }"
        "QTabBar::tab { background: transparent; color: #55555c; padding: 6px 14px;"
        "  margin-right: 2px; border: none; border-bottom: 2px solid transparent; font-size: 13px; }"
        "QTabBar::tab:selected { color: #1f6feb; border-bottom: 2px solid #1f6feb;"
        "  background: rgba(31, 111, 235, 0.10); font-weight: 600; }"
        "QTabBar::tab:hover:!selected { color: #333333; background: rgba(0, 0, 0, 0.05); }"));
    m_settingsTabs->addTab(buildControlPage(), QStringLiteral("显示与亮度"));
    m_settingsTabs->addTab(buildAiPage(), QStringLiteral("AI 设置"));
    m_wifiPage = buildWifiPage();
    m_settingsTabs->addTab(m_wifiPage, QStringLiteral("配网"));

    lay->addWidget(m_settingsTabs);
    return page;
}

// 自动切到“设置 → 配网”子页（板端处于配网热点模式/回读配置时调用）
void MainWindow::switchToWifiPage() {
    if (!m_tabs || !m_settingsTabs || !m_wifiPage) return;
    m_tabs->setCurrentWidget(m_settingsTabs);
    m_settingsTabs->setCurrentWidget(m_wifiPage);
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
    m_modeSensor->setEnabled(en);
    m_brightnessSlider->setEnabled(en);
}

// ---------------------------------------------------------------
// 全局右上角 toast：横长条、小圆角；error=红色，否则绿色；约 3 秒后自动移除
// ---------------------------------------------------------------
void MainWindow::showToast(const QString& text, bool error) {
    if (!m_toastHost) return;
    QLabel* lbl = new QLabel(text, m_toastHost);
    lbl->setWordWrap(true);
    lbl->setFixedHeight(42);
    lbl->setAttribute(Qt::WA_TransparentForMouseEvents);
    lbl->setStyleSheet(error
        ? QStringLiteral("background:#dc2626;color:#ffffff;border-radius:8px;padding:0 16px;font-size:13px;")
        : QStringLiteral("background:#16a34a;color:#ffffff;border-radius:8px;padding:0 16px;font-size:13px;"));
    m_toastLay->addWidget(lbl);
    m_toastHost->show();
    adjustToastGeometry();

    QTimer::singleShot(2800, lbl, [this, lbl]() {
        m_toastLay->removeWidget(lbl);
        lbl->deleteLater();
        adjustToastGeometry();
        if (m_toastLay->count() == 0) m_toastHost->hide();
    });
}

// 钉在程序窗口最右上角；窗口尺寸变化时跟随
void MainWindow::adjustToastGeometry() {
    if (!m_toastHost) return;
    const int margin = 12;
    const int w = 360;
    const int n = m_toastLay->count();
    const int h = n > 0 ? n * 42 + (n - 1) * m_toastLay->spacing() : 0;
    m_toastHost->setGeometry(width() - w - margin, margin, w, h);
}

void MainWindow::resizeEvent(QResizeEvent* e) {
    QMainWindow::resizeEvent(e);
    adjustToastGeometry();
}

// ---------------------------------------------------------------
// 系统托盘：最小化/关闭 → 收进托盘；托盘菜单“退出”才是真正退出
// ---------------------------------------------------------------
void MainWindow::initTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;   // 系统无托盘（少见）→ 按普通窗口行为

    m_trayIcon = new QSystemTrayIcon(windowIcon(), this);
    m_trayIcon->setToolTip(QStringLiteral("ESP32-S3 遥测面板"));

    m_trayMenu = new QMenu(this);
    QAction* showAct = m_trayMenu->addAction(QStringLiteral("显示主窗口"));
    m_trayMenu->addSeparator();
    QAction* quitAct = m_trayMenu->addAction(QStringLiteral("退出"));
    m_trayIcon->setContextMenu(m_trayMenu);

    connect(showAct, &QAction::triggered, this, [this]() { showMainWindow(); });
    connect(quitAct, &QAction::triggered, this, [this]() {
        m_quitRequested = true;
        if (m_trayIcon) m_trayIcon->hide();
        QApplication::quit();
    });
    connect(m_trayIcon, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                    showMainWindow();
            });

    m_trayIcon->show();
}

// 隐藏到托盘（首次隐藏弹一条气泡提示）
void MainWindow::hideToTray() {
    hide();
    if (!m_trayHintShown && m_trayIcon) {
        m_trayHintShown = true;
        m_trayIcon->showMessage(QStringLiteral("ESP32-S3 遥测面板"),
                                QStringLiteral("已最小化到系统托盘，双击图标可恢复窗口。"),
                                QSystemTrayIcon::Information, 3000);
    }
}

// 从托盘恢复主窗口
void MainWindow::showMainWindow() {
    showNormal();          // 从最小化/托盘状态恢复
    raise();
    activateWindow();
}

// 开机自启动（--tray）：直接托盘运行，不显示主窗口
void MainWindow::startInTray() {
    m_trayHintShown = true;          // 自启动时不弹“已最小化到托盘”气泡
    hide();                          // 不显示主窗口（托盘图标已在构造函数里显示）
}

// 开机自启动开关：创建/删除“启动”文件夹里的快捷方式（不碰注册表）
void MainWindow::onAutostartToggled(bool checked) {
    if (checked == Autostart::isEnabled()) return;   // 状态已一致（如启动时的初始化）
    const bool ok = checked ? Autostart::enable() : Autostart::disable();
    if (ok) {
        onLog(checked ? QStringLiteral("[自启动] 已开启：开机自动运行（托盘）")
                      : QStringLiteral("[自启动] 已关闭"));
        showToast(checked ? QStringLiteral("已开启开机自启动（托盘运行）")
                          : QStringLiteral("已关闭开机自启动"));
    } else {
        onLog(QStringLiteral("[自启动] 设置失败"));
        showToast(checked ? QStringLiteral("开启自启动失败")
                          : QStringLiteral("关闭自启动失败"), true);
        // 恢复勾选到实际状态
        QSignalBlocker b(m_autostartCheck);
        m_autostartCheck->setChecked(Autostart::isEnabled());
    }
}

// 最小化 → 收进托盘（任务栏图标消失，程序继续后台运行）
void MainWindow::changeEvent(QEvent* e) {
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange && isMinimized() && m_trayIcon) {
        QTimer::singleShot(0, this, [this]() { hideToTray(); });
    }
}

// 点关闭 = 收进托盘（不是退出）；托盘菜单“退出”才真正退出
void MainWindow::closeEvent(QCloseEvent* e) {
    if (m_quitRequested || !m_trayIcon) {
        e->accept();
        return;
    }
    e->ignore();
    hideToTray();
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
