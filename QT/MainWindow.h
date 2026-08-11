#pragma once

#include <QMainWindow>
#include <QLabel>
#include <QProgressBar>

#include "TelemetryClient.h"

class QLineEdit;
class QSpinBox;
class QPushButton;
class QPlainTextEdit;

// 主面板：连接控制 + 四块状态显示（基本状态 / 内存 / 存储 / 网络）+ 通信日志
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

private slots:
    void onConnectClicked();
    void onClientConnected();
    void onClientDisconnected();
    void onClientError(const QString& message);
    void onStatusReceived(const StatusData& status);
    void onLog(const QString& line);

private:
    QWidget* buildConnectionBox();
    QWidget* buildStatusBox();
    QWidget* buildMemoryBox();
    QWidget* buildStorageBox();
    QWidget* buildNetworkBox();

    void setConnState(const QString& text, const QString& color);

    static QString formatBytes(quint64 v);
    static QString formatRate(quint64 bps);
    static QString formatUptime(quint64 ms);

    TelemetryClient* m_client = nullptr;

    // 连接区
    QLineEdit*    m_hostEdit = nullptr;
    QSpinBox*     m_portSpin = nullptr;
    QPushButton*  m_connectBtn = nullptr;
    QLabel*       m_connStateLabel = nullptr;
    QLabel*       m_connDot = nullptr;

    // 基本状态
    QLabel*       m_chipLabel = nullptr;
    QLabel*       m_coreFreqLabel = nullptr;
    QLabel*       m_fwLabel = nullptr;
    QLabel*       m_modeLabel = nullptr;
    QLabel*       m_uptimeLabel = nullptr;
    QLabel*       m_ipLabel = nullptr;

    // 内存
    QProgressBar* m_heapBar = nullptr;
    QLabel*       m_heapLabel = nullptr;
    QProgressBar* m_psramBar = nullptr;
    QLabel*       m_psramLabel = nullptr;
    QLabel*       m_heapMinLabel = nullptr;

    // 存储
    QLabel*       m_sdStateLabel = nullptr;
    QProgressBar* m_sdBar = nullptr;
    QLabel*       m_sdLabel = nullptr;

    // 网络
    QLabel*       m_netStateLabel = nullptr;
    QLabel*       m_rssiLabel = nullptr;
    QLabel*       m_upLabel = nullptr;
    QLabel*       m_downLabel = nullptr;

    QPlainTextEdit* m_log = nullptr;
    qint64          m_uptimeMs = -1;   // 用于本地“走秒”显示运行时长
};
