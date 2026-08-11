#include "MainWindow.h"

#include <QLineEdit>
#include <QSpinBox>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QGroupBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QProgressBar>
#include <QTimer>
#include <QDateTime>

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
    root->addWidget(connBox);
    root->addLayout(grid, 1);
    root->addWidget(logBox, 1);
    setCentralWidget(central);

    // 信号
    connect(m_connectBtn, &QPushButton::clicked, this, &MainWindow::onConnectClicked);
    connect(m_client, &TelemetryClient::connected,      this, &MainWindow::onClientConnected);
    connect(m_client, &TelemetryClient::disconnected,   this, &MainWindow::onClientDisconnected);
    connect(m_client, &TelemetryClient::errorOccurred,  this, &MainWindow::onClientError);
    connect(m_client, &TelemetryClient::statusReceived, this, &MainWindow::onStatusReceived);
    connect(m_client, &TelemetryClient::logMessage,     this, &MainWindow::onLog);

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
    m_client->setAutoRequestInterval(1000); // 之后每秒自动刷新
}

void MainWindow::onClientDisconnected() {
    setConnState("未连接", "#888888");
    m_connectBtn->setText("连接");
    m_hostEdit->setEnabled(true);
    m_portSpin->setEnabled(true);
    m_client->setAutoRequestInterval(0);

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
    m_modeLabel->setText(s.mode.isEmpty() ? "--" : s.mode);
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
}

void MainWindow::onLog(const QString& line) {
    m_log->appendPlainText(QStringLiteral("[%1] %2")
                               .arg(QDateTime::currentDateTime().toString("HH:mm:ss"), line));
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
