#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <QAbstractSocket>

class QTcpSocket;
class QTimer;

// 一次完整的状态快照（与板端 JSON 字段一一对应）
struct StatusData {
    bool valid = false;

    // ---- board 基本状态 ----
    QString chip;                 // 芯片型号, 如 ESP32-S3
    int     cores = 0;            // 核心数
    int     freqMHz = 0;          // 主频 MHz
    QString fw;                   // 固件版本
    QString mode;                 // 显示模式: auto(轮流) / emoji(表情包) / clock(时间)
    QString ledStyle;             // 灯效: default / rainbow / white_fade / off
    int     brightness = 0;       // 背光亮度 0~255
    quint64 uptimeMs = 0;         // 运行时长 ms
    QString localIp;              // 板子本地 IP（配网模式=热点 IP）
    bool    apMode = false;       // 板子是否处于配网热点(AP)模式

    // ---- memory 内存 ----
    quint32 heapTotal = 0;        // 堆总量
    quint32 heapFree  = 0;        // 当前空闲堆
    quint32 heapMinFree = 0;      // 历史最小空闲堆
    quint32 psramTotal = 0;       // PSRAM 总量
    quint32 psramFree  = 0;       // PSRAM 空闲

    // ---- storage SD 卡 ----
    bool    sdReady = false;
    quint64 sdTotal = 0;          // 总容量
    quint64 sdUsed  = 0;          // 已用

    // ---- network 网络 ----
    bool    netConnected = false;
    int     rssi = 0;             // 信号强度 dBm
    quint32 uploadBps = 0;        // 上行速率 板→上位机
    quint32 downloadBps = 0;      // 下行速率 上位机→板

    // ---- 其它 ----
    qint64  ts = 0;               // 板端 unix 时间戳

    quint32 heapUsed() const  { return heapTotal >= heapFree  ? heapTotal  - heapFree  : 0; }
    quint32 psramUsed() const { return psramTotal >= psramFree ? psramTotal - psramFree : 0; }
    quint64 sdFree() const    { return sdTotal >= sdUsed      ? sdTotal    - sdUsed     : 0; }
};

// 传感器面板：一行（与板端 SensorPanel 的 4 个槽位一一对应）
struct SensorRowItem {
    QString key;         // 槽位键: cpu/gpu/ram/disk（板端按此定位，缺槽位不会错位）
    QString name;        // 显示名（板端限制 ≤19 字符，ASCII，禁 \" \n , { }）
    double  value = 0;   // 当前数值
    QString unit;        // 单位（板端限制 ≤3 字符）
    double  minV = 0;    // 进度条量程下限
    double  maxV = 100;  // 进度条量程上限
    QString sub;         // 附加信息行（CPU 槽显示在数值下方，右侧槽显示在数值后；可含 ° ·）
    QString additional;  // 附加说明（协议预留，暂未使用）
};

// AI 基础配置（与板端 get_ai_config 的 config 段一一对应；api_key 只回掩码）
struct AiConfigData {
    bool valid = false;
    bool enabled = false;       // AI 功能总开关
    QString vendor;             // 模型商（目前仅 deepseek）
    QString baseUrl;            // API 地址
    QString model;              // 模型名
    bool apiKeySet = false;     // 板端是否已配置 API Key
    QString apiKeyMasked;       // 掩码显示，如 sk-****1234
    QString apiKey;             // 明文 Key（板端 get_ai_config 回传，聊天页直接用；仅存内存）
    QString systemPrompt;       // AI 人格/系统提示词
};

// 板端网络配置（设置页·配网子页用）：一条 {SSID, 密码}（对应 /wifi_config.json）
struct WifiConfigItem {
    QString ssid;
    QString pass;
};

// TCP + JSON 通信客户端：连接板子 → 发 {"cmd":"get_status"} → 收 status JSON
class TelemetryClient : public QObject {
    Q_OBJECT
public:
    explicit TelemetryClient(QObject* parent = nullptr);
    ~TelemetryClient() override;

    bool isConnected() const;
    bool isConnecting() const;    // 是否正在建立连接（配网自动探测防重复触发用）

public slots:
    void connectToHost(const QString& host, quint16 port);
    void disconnectFromHost();
    void requestStatus();                 // 手动请求一次状态
    void setAutoRequestInterval(int ms);  // 周期自动请求, 0 = 关闭
    void setDisplayMode(const QString& mode);   // 设置显示模式: auto/emoji/clock
    void setLedStyle(const QString& style);     // 设置灯效: default/rainbow/white_fade/off
    void setBrightness(int level);              // 设置背光亮度 0~255

    // ---- 配网（网络配置）----
    void requestWifiConfig();                                   // 读板端网络配置（get_wifi_config）
    void addWifiConfig(const QString& ssid, const QString& pass);  // 新增/更新一个网络（最多 3 个）
    void clearWifiConfig();                                     // 清空全部网络配置 → 板端进入配网模式
    void removeWifiConfig(const QString& ssid);                 // 删除一个网络配置（设置页·配网子页每行“删除”）

    // ---- AI 配置 ----
    void requestAiConfig();                     // 读板端 AI 配置（key 只回掩码）
    void setAiConfig(bool enabled, const QString& vendor, const QString& baseUrl,
                     const QString& model, const QString& apiKey, const QString& systemPrompt);
    // apiKey 传空串 = 不修改板端已有 key

    // ---- 表情包管理 ----
    void requestAnimList();                        // 列出板端动画
    void uploadAnimation(const QString& name, const QString& dir); // 上传处理好的目录(manifest+frames)
    void deleteAnimation(const QString& name);     // 删除板端动画
    void renameAnimation(const QString& oldName, const QString& newName); // 重命名板端动画
    void fetchFile(const QString& path);           // 下载板端文件(预览第一帧用)
    void playAnimation(const QString& name);       // 立即播放指定动画（AI function_calling）

    // ---- 传感器面板 ----
    void sendSensorBatch(const QList<SensorRowItem>& rows);  // 推送 4 槽传感器数据（按 k 键定位）
    void clearSensorPanel();                       // 清空板端传感器行

signals:
    void connected();
    void disconnected();
    void errorOccurred(const QString& message);
    void statusReceived(const StatusData& status);
    void commandAcked(const QString& cmd, bool ok);  // 板子已处理上位机控制指令
    void animListReceived(const QStringList& anims); // 板端动画列表
    void aiConfigReceived(const AiConfigData& config); // 板端 AI 配置
    void wifiConfigReceived(const QList<WifiConfigItem>& configs, bool apMode); // 板端网络配置
    void uploadProgress(int done, int total);        // 上传进度
    void uploadFinished(const QString& name, bool ok, const QString& msg);
    void fileReceived(const QString& path, const QByteArray& data); // 下载到文件内容
    void logMessage(const QString& line);   // 调试日志（原始收发 JSON 等）

private slots:
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketReadyRead();
    void onSocketError(QAbstractSocket::SocketError error);

private:
    void sendLine(const QString& line);
    void handleIncoming(const QByteArray& data);
    void startNextUploadFile();       // 上传状态机：发起下一个文件
    void resetUpload();               // 上传结束/失败：清状态
    void receiveFetchBytes();         // 文件下载：读满 size 字节裸数据

    QTcpSocket* m_socket = nullptr;
    QTimer*     m_autoTimer = nullptr;
    int         m_autoIntervalMs = 3000;  // 状态自动轮询间隔（0=关闭）
    bool        m_uploadActive = false;   // 上传中：暂停自动轮询，防止 get_status 混入文件流
    QByteArray  m_buffer;                 // 粘包/拆包缓冲

    // ---- 表情包上传状态机 ----
    QStringList m_uploadLocal;        // 本地待上传文件
    QStringList m_uploadRemote;       // 对应板端 /gifs 路径
    QString     m_uploadName;
    int         m_uploadIdx = 0;
    QByteArray  m_uploadData;         // 当前文件内容
    QString     m_uploadPendingCmd;   // 正在等待的 ack 命令
    QTimer*     m_uploadTimer = nullptr;  // 单文件传输超时保护

    // ---- 文件下载（预览）----
    bool        m_fetchActive = false;
    QString     m_fetchPath;
    qint64      m_fetchRemaining = 0;
    QByteArray  m_fetchBuf;
};
