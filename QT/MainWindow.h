#pragma once

#include <QMainWindow>
#include <QLabel>
#include <QProgressBar>
#include <QProcess>

#include "LocalConfig.h"
#include "TelemetryClient.h"

class QLineEdit;
class QSpinBox;
class QPushButton;
class QPlainTextEdit;
class QRadioButton;
class QButtonGroup;
class QTabWidget;
class QListWidget;
class QComboBox;
class QSlider;
class QCheckBox;
class QVBoxLayout;
class QResizeEvent;
class QTableWidget;
class QTimer;
class QSystemTrayIcon;
class QMenu;
class QAction;
class QEvent;
class QCloseEvent;
class ChatPage;
class MainWindowSensorPage;

// 主面板：连接控制 + 四块状态显示（基本状态 / 内存 / 存储 / 网络）+ 通信日志
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

    // 全局右上角 toast 弹窗（error=true 红色，否则绿色）
    void showToast(const QString& text, bool error = false);

    // 开机自启动（--tray）：直接托盘运行，不显示主窗口
    void startInTray();

protected:
    void resizeEvent(QResizeEvent* e) override;   // toast 跟随窗口尺寸
    void changeEvent(QEvent* e) override;         // 最小化 → 收进系统托盘
    void closeEvent(QCloseEvent* e) override;     // 关闭 → 收进系统托盘（托盘菜单“退出”才是真正退出）

private slots:
    void onConnectClicked();
    void onClientConnected();
    void onClientDisconnected();
    void onClientError(const QString& message);
    void onStatusReceived(const StatusData& status);
    void onCommandAcked(const QString& cmd, bool ok);
    void onLedStyleClicked(int id);
    void onModeClicked(int id);
    void onBrightnessChanged(int value);

    // ---- 表情包管理页 ----
    void onAnimListReceived(const QStringList& anims);
    void onAiConfigReceived(const AiConfigData& config);
    void onAiSaveClicked();
    void onWifiConfigReceived(const QList<WifiConfigItem>& configs, bool apMode);
    void onAddWifiClicked();
    void onRemoveWifiClicked(const QString& ssid);   // 删除单个网络配置（设置页·配网子页每行“删除”按钮）
    void onAutostartToggled(bool checked);          // 开机自启动开关（创建/删除启动文件夹快捷方式）
    void onProvProbeTimeout();       // 配网自动探测定时器（未连接且处于设备热点网段时）
    void onReconnectTick();          // 断线自动重连定时器（10s 一次，最多 10 次）
    void onAnimSelected(int row);
    void onRefreshAnims();
    void onPlayAnim();
    void onUploadAnim();
    void onRenameAnim();
    void onDeleteAnim();
    void onProcessFinished(int exitCode, QProcess::ExitStatus status);
    void onUploadProgress(int done, int total);
    void onUploadFinished(const QString& name, bool ok, const QString& msg);
    void onFileReceived(const QString& path, const QByteArray& data);
    void onLog(const QString& line);

private:
    QWidget* buildConnectionBox();
    QWidget* buildStatusBox();
    QWidget* buildMemoryBox();
    QWidget* buildStorageBox();
    QWidget* buildNetworkBox();
    QWidget* buildControlPage();     // 设置页·子页：灯效 / 显示模式 / 亮度
    QWidget* buildGifPage();         // 表情包管理页(上传/预览/删除)
    QWidget* buildAiPage();          // 设置页·子页：AI 基础配置
    QWidget* buildChatPage();        // AI 对话页(function_calling)
    QWidget* buildSensorPage();      // 传感器面板页(LHM→板子)
    QWidget* buildWifiPage();        // 设置页·子页：配网（板端网络配置管理）
    QWidget* buildSettingsPage();    // 最后一个页面：设置（内含 显示与亮度/AI 设置/配网 三个子页）
    void switchToWifiPage();         // 切到“设置 → 配网”子页（板端配网热点模式时自动跳转）

    void setConnState(const QString& text, const QString& color);
    void setControlEnabled(bool en);      // 控制页控件随连接状态启用/禁用
    QString toolsDir() const;             // 构建目录下的 tools/ 路径(run.bat 所在)
    void adjustToastGeometry();
    bool onProvisioningNetwork() const;   // 本机是否已连上设备热点网段(192.168.4.x)
    void startAutoReconnect();      // 断线后启动自动重连（10s 一次，最多 10 次）
    void stopAutoReconnect();       // 停止自动重连（连接成功/手动接管时）
    void initTray();          // 初始化系统托盘（最小化/关闭时收进去）
    void hideToTray();        // 隐藏到托盘（首次隐藏弹提示）
    void showMainWindow();    // 从托盘恢复主窗口

    // 本地配置（config.json）：启动读取并应用到界面 / 界面变更时保存
    void loadLocalConfig();               // 读取本地配置并应用到控件（无文件则以默认新建）
    void saveLocalConfig();               // 把控件当前值写入本地配置

    static QString formatBytes(quint64 v);
    static QString formatRate(quint64 bps);
    static QString formatUptime(quint64 ms);

    TelemetryClient* m_client = nullptr;
    LocalConfig::Data m_localCfg;      // 本地配置当前值（内存态）

    // 连接区
    QLineEdit*    m_hostEdit = nullptr;
    QSpinBox*     m_portSpin = nullptr;
    QPushButton*  m_connectBtn = nullptr;
    QLabel*       m_connStateLabel = nullptr;
    QLabel*       m_connDot = nullptr;
    QCheckBox*    m_autostartCheck = nullptr;  // 开机自启动（托盘运行）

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

    // 控制页：灯效 / 显示模式
    QRadioButton* m_ledDefault = nullptr;
    QRadioButton* m_ledRainbow = nullptr;
    QRadioButton* m_ledWhite = nullptr;
    QRadioButton* m_ledOff = nullptr;
    QButtonGroup* m_ledGroup = nullptr;
    QRadioButton* m_modeAuto = nullptr;
    QRadioButton* m_modeEmoji = nullptr;
    QRadioButton* m_modeClock = nullptr;
    QRadioButton* m_modeSensor = nullptr;  // 显示模式：传感器面板（单独模式）
    QButtonGroup* m_modeGroup = nullptr;
    QSlider*      m_brightnessSlider = nullptr; // 背光亮度 0~255
    QLabel*       m_brightnessLabel = nullptr;  // 亮度数值/百分比提示
    QLabel*       m_ctrlStatus = nullptr;   // 指令应用结果提示
    QComboBox*    m_logFreqCombo = nullptr; // 状态/日志自动刷新频率（控制页）

    // 表情包管理页
    QListWidget*  m_animList = nullptr;     // 板端动画列表
    QLabel*       m_previewLabel = nullptr; // 预览（第一帧 PNG）
    QPushButton*  m_refreshBtn = nullptr;
    QPushButton*  m_playBtn = nullptr;      // 播放选中动画（临时播 10s 后自动切回原模式）
    QPushButton*  m_uploadBtn = nullptr;
    QPushButton*  m_renameBtn = nullptr;
    QPushButton*  m_deleteBtn = nullptr;
    QProgressBar* m_uploadBar = nullptr;    // 上传进度
    QLabel*       m_animStatus = nullptr;   // 处理/上传状态文字
    QProcess*     m_proc = nullptr;         // 调用 run.bat 处理 GIF

    QString m_uploadNamePending;   // 正在处理/上传的动画名
    QString m_pendingSelect;       // 列表刷新后要自动选中的动画名
    QString m_previewAnim;         // 当前预览的动画名
    bool    m_previewFallback = false;  // 是否已尝试根目录直放帧

    // 设置页·AI 设置子页
    QComboBox*      m_aiVendor = nullptr;    // 模型商（目前仅 deepseek）
    QLineEdit*      m_aiBaseUrl = nullptr;   // API 地址
    QComboBox*      m_aiModel = nullptr;     // 模型名
    QLineEdit*      m_aiApiKey = nullptr;    // API Key（密码框）
    QLabel*         m_aiKeyState = nullptr;  // 板端 key 是否已设置/掩码
    QPlainTextEdit* m_aiPrompt = nullptr;    // AI 人格/系统提示词
    QPushButton*    m_aiSaveBtn = nullptr;   // 保存到板子
    QLabel*         m_aiStatus = nullptr;    // 保存结果提示

    // AI 对话页
    ChatPage* m_chatPage = nullptr;

    // 传感器面板页
    MainWindowSensorPage* m_sensorPage = nullptr;

    // 设置页·配网子页：板端网络配置管理
    QTableWidget* m_wifiTable = nullptr;     // SSID / 密码 表格
    QLineEdit*    m_wifiSsidEdit = nullptr;  // 新增网络 SSID
    QLineEdit*    m_wifiPassEdit = nullptr;  // 新增网络密码
    QPushButton*  m_wifiAddBtn = nullptr;    // 新增/更新
    QLabel*       m_wifiStatus = nullptr;    // 配置/配网状态提示
    QLabel*       m_wifiApLabel = nullptr;   // 板端配网模式提示条

    // 配网自动探测：连上设备热点后自动进“设置→配网”页（见 onProvProbeTimeout）
    QTabWidget* m_tabs = nullptr;            // 主 Tab 容器（切到“设置→配网”页用）
    QTabWidget* m_settingsTabs = nullptr;    // “设置”页内子 Tab（显示与亮度 / AI 设置 / 配网）
    QWidget*    m_wifiPage = nullptr;        // 配网子页实例（在“设置”页内）
    QTimer*     m_provProbeTimer = nullptr;  // 自动探测定时器
    bool        m_autoProvProbe = false;     // 本次连接是否由配网自动探测发起（失败不刷屏）
    bool        m_boardApMode = false;       // 板端上次已知 AP 模式（上升沿自动切页）
    qint64      m_lastProvProbeAt = 0;       // 上次探测时刻（节流 10s）
    qint64      m_lastAutoProvErrLog = 0;    // 上次探测失败日志时刻（节流 60s）

    // 断线自动重连（监控模式）：断开后每 10s 重连一次，最多 10 次
    QTimer* m_reconnectTimer = nullptr;
    int     m_reconnectAttempts = 0;   // 已尝试重连次数
    bool    m_manualDisconnect = false; // 用户手动断开（不自动重连）
    static constexpr int kMaxReconnectAttempts = 10;

    // 全局右上角 toast 弹窗（挂在主窗口上，可覆盖 tab 栏区域）
    QWidget*     m_toastHost = nullptr;
    QVBoxLayout* m_toastLay = nullptr;

    // 系统托盘（最小化/关闭 → 收进托盘，托盘菜单“退出”才是真正退出）
    QSystemTrayIcon* m_trayIcon = nullptr;
    QMenu*           m_trayMenu = nullptr;
    bool             m_quitRequested = false;  // 托盘“退出”置位：关闭窗口直接退出
    bool             m_trayHintShown = false;  // 首次收进托盘已提示过
};
