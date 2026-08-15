#include "TelemetryClient.h"

#include <QTcpSocket>
#include <QTimer>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QJsonArray>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QDebug>

// JSON 字符串转义（人格提示词/API 地址可能含引号、换行等字符）
static QString jsonEscape(const QString& s) {
    QString out;
    out.reserve(s.size() + 8);
    for (const QChar& ch : s) {
        switch (ch.unicode()) {
        case '"':  out += QStringLiteral("\\\""); break;
        case '\\': out += QStringLiteral("\\\\"); break;
        case '\n': out += QStringLiteral("\\n");   break;
        case '\r': out += QStringLiteral("\\r");   break;
        case '\t': out += QStringLiteral("\\t");   break;
        default:
            if (ch.unicode() < 0x20)
                out += QStringLiteral("\\u%1")
                           .arg(static_cast<int>(ch.unicode()), 4, 16, QLatin1Char('0'));
            else
                out += ch;
        }
    }
    return out;
}

TelemetryClient::TelemetryClient(QObject* parent)
    : QObject(parent)
{
    m_socket = new QTcpSocket(this);
    // 关键：禁用系统代理，否则 Windows 上开着代理/VPN 时
    // 直连局域网 TCP 会报 “The proxy type is invalid for this operation”
    m_socket->setProxy(QNetworkProxy::NoProxy);
    connect(m_socket, &QTcpSocket::connected,    this, &TelemetryClient::onSocketConnected);
    connect(m_socket, &QTcpSocket::disconnected, this, &TelemetryClient::onSocketDisconnected);
    connect(m_socket, &QTcpSocket::readyRead,    this, &TelemetryClient::onSocketReadyRead);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    connect(m_socket, &QAbstractSocket::errorOccurred, this, &TelemetryClient::onSocketError);
#else
    connect(m_socket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::error),
            this, &TelemetryClient::onSocketError);
#endif

    m_autoTimer = new QTimer(this);
    connect(m_autoTimer, &QTimer::timeout, this, &TelemetryClient::requestStatus);

    // 上传单文件超时保护（防止板端卡住后上位机干等）
    m_uploadTimer = new QTimer(this);
    m_uploadTimer->setSingleShot(true);
    connect(m_uploadTimer, &QTimer::timeout, this, [this]() {
        emit logMessage(QStringLiteral("[上传] 超时"));
        if (!m_uploadPendingCmd.isEmpty()) {
            emit uploadFinished(m_uploadName, false, QStringLiteral("传输超时"));
            resetUpload();
        }
    });
}

TelemetryClient::~TelemetryClient() = default;

bool TelemetryClient::isConnected() const {
    return m_socket->state() == QAbstractSocket::ConnectedState;
}
bool TelemetryClient::isConnecting() const {
    return m_socket->state() == QAbstractSocket::ConnectingState;
}

void TelemetryClient::connectToHost(const QString& host, quint16 port) {
    if (isConnected()) return;
    emit logMessage(QStringLiteral("[连接] %1:%2 ...").arg(host).arg(port));
    m_socket->abort();
    m_buffer.clear();
    m_socket->connectToHost(host, port);
}

void TelemetryClient::disconnectFromHost() {
    m_socket->disconnectFromHost();
}

void TelemetryClient::requestStatus() {
    if (!isConnected()) return;
    sendLine(QStringLiteral("{\"cmd\":\"get_status\"}"));
}

void TelemetryClient::setAutoRequestInterval(int ms) {
    m_autoIntervalMs = ms;
    if (m_uploadActive) return;              // 上传中：保持暂停，结束后自动恢复
    if (ms > 0) {
        m_autoTimer->start(ms);
    } else {
        m_autoTimer->stop();
    }
}

void TelemetryClient::setDisplayMode(const QString& mode) {
    sendLine(QStringLiteral("{\"cmd\":\"set_mode\",\"mode\":\"%1\"}").arg(mode));
}

void TelemetryClient::setLedStyle(const QString& style) {
    sendLine(QStringLiteral("{\"cmd\":\"set_led\",\"style\":\"%1\"}").arg(style));
}

void TelemetryClient::setBrightness(int level) {
    sendLine(QStringLiteral("{\"cmd\":\"set_brightness\",\"level\":%1}").arg(level));
}

// ---------------------------------------------------------------
// 配网（网络配置）
// ---------------------------------------------------------------
void TelemetryClient::requestWifiConfig() {
    sendLine(QStringLiteral("{\"cmd\":\"get_wifi_config\"}"));
}

void TelemetryClient::addWifiConfig(const QString& ssid, const QString& pass) {
    sendLine(QStringLiteral("{\"cmd\":\"add_wifi_config\",\"ssid\":\"%1\",\"pass\":\"%2\"}")
                 .arg(jsonEscape(ssid), jsonEscape(pass)));
}

void TelemetryClient::clearWifiConfig() {
    sendLine(QStringLiteral("{\"cmd\":\"clear_wifi_config\"}"));
}

void TelemetryClient::removeWifiConfig(const QString& ssid) {
    sendLine(QStringLiteral("{\"cmd\":\"remove_wifi_config\",\"ssid\":\"%1\"}")
                 .arg(jsonEscape(ssid)));
}

// ---------------------------------------------------------------
// AI 配置
// ---------------------------------------------------------------
void TelemetryClient::requestAiConfig() {
    sendLine(QStringLiteral("{\"cmd\":\"get_ai_config\"}"));
}

// apiKey 为空 = 不修改板端已有 key（协议层省略该字段）
void TelemetryClient::setAiConfig(bool enabled, const QString& vendor, const QString& baseUrl,
                                  const QString& model, const QString& apiKey,
                                  const QString& systemPrompt) {
    QString j = QStringLiteral("{\"cmd\":\"set_ai_config\",\"enabled\":%1,\"vendor\":\"%2\","
                               "\"base_url\":\"%3\",\"model\":\"%4\"")
                    .arg(enabled ? QStringLiteral("true") : QStringLiteral("false"))
                    .arg(jsonEscape(vendor))
                    .arg(jsonEscape(baseUrl))
                    .arg(jsonEscape(model));
    if (!apiKey.isEmpty())
        j += QStringLiteral(",\"api_key\":\"%1\"").arg(jsonEscape(apiKey));
    j += QStringLiteral(",\"system_prompt\":\"%1\"}").arg(jsonEscape(systemPrompt));
    sendLine(j);
}

// ---------------------------------------------------------------
// 表情包管理
// ---------------------------------------------------------------
void TelemetryClient::requestAnimList() {
    sendLine(QStringLiteral("{\"cmd\":\"get_anim_list\"}"));
}

void TelemetryClient::deleteAnimation(const QString& name) {
    sendLine(QStringLiteral("{\"cmd\":\"del_anim\",\"name\":\"%1\"}").arg(name));
}

void TelemetryClient::renameAnimation(const QString& oldName, const QString& newName) {
    sendLine(QStringLiteral("{\"cmd\":\"rename_anim\",\"old\":\"%1\",\"new\":\"%2\"}")
                 .arg(oldName, newName));
}

// 立即播放指定动画（AI function_calling 的 play_emoji 工具用）
void TelemetryClient::playAnimation(const QString& name) {
    sendLine(QStringLiteral("{\"cmd\":\"play_anim\",\"name\":\"%1\"}").arg(name));
}

// ---------------------------------------------------------------
// 传感器面板
// ---------------------------------------------------------------
// 推送板端 4 槽传感器数据：{"cmd":"sensor_batch","items":[
//   {"k":"cpu","n":"..","v":..,"u":"..","min":..,"max":..,"s":"..","a":".."}, ...]}
// 板端按 k 键定位槽位（cpu/gpu/ram/disk），未出现的槽位视为取消指派自动清空。
void TelemetryClient::sendSensorBatch(const QList<SensorRowItem>& rows) {
    QString j = QStringLiteral("{\"cmd\":\"sensor_batch\",\"items\":[");
    for (int i = 0; i < rows.size(); ++i) {
        if (i) j += ',';
        const SensorRowItem& r = rows.at(i);
        j += QStringLiteral("{\"k\":\"%1\",\"n\":\"%2\",\"v\":%3,\"u\":\"%4\","
                            "\"min\":%5,\"max\":%6,\"s\":\"%7\",\"a\":\"\"}")
                 .arg(jsonEscape(r.key))
                 .arg(jsonEscape(r.name))
                 .arg(QString::number(r.value, 'g', 4))      // 数字走 QString::number，本地化无关
                 .arg(jsonEscape(r.unit))
                 .arg(QString::number(r.minV, 'g', 4))
                 .arg(QString::number(r.maxV, 'g', 4))
                 .arg(jsonEscape(r.sub));
    }
    j += QStringLiteral("]}");
    sendLine(j);
}

// 清空板端传感器行（恢复默认显示模式）
void TelemetryClient::clearSensorPanel() {
    sendLine(QStringLiteral("{\"cmd\":\"sensor_clear\"}"));
}

void TelemetryClient::fetchFile(const QString& path) {
    // 切换预览目标时清掉旧的下载状态，避免串数据
    m_fetchActive = false;
    m_fetchRemaining = 0;
    m_fetchBuf.clear();
    sendLine(QStringLiteral("{\"cmd\":\"get_file\",\"path\":\"%1\"}").arg(path));
}

// 上传：把 gif_prepare.py 处理好的目录(manifest.txt + frames/*.png) 传到板端
void TelemetryClient::uploadAnimation(const QString& name, const QString& dir) {
    if (!m_uploadPendingCmd.isEmpty()) {
        emit uploadFinished(name, false, QStringLiteral("已有上传任务进行中"));
        return;
    }
    m_uploadLocal.clear();
    m_uploadRemote.clear();
    m_uploadName = name;

    QFileInfo mf(dir + "/manifest.txt");
    if (!mf.exists()) {
        emit uploadFinished(name, false, QStringLiteral("缺少 manifest.txt"));
        return;
    }
    QDir fdir(dir + "/frames");
    const QStringList pngs = fdir.entryList(QStringList() << "*.png", QDir::Files, QDir::Name);
    if (pngs.isEmpty()) {
        emit uploadFinished(name, false, QStringLiteral("frames 目录为空"));
        return;
    }
    // 先传帧，manifest.txt 最后传：中途失败时板端目录没有 manifest，
    // 不会被识别成可播放动画，播放器也就不会读到半截数据卡死
    for (const QString& p : pngs) {
        m_uploadLocal << fdir.absoluteFilePath(p);
        m_uploadRemote << QStringLiteral("/gifs/%1/frames/%2").arg(name, p);
    }
    m_uploadLocal << mf.absoluteFilePath();
    m_uploadRemote << QStringLiteral("/gifs/%1/manifest.txt").arg(name);

    m_uploadIdx = 0;
    emit uploadProgress(0, m_uploadLocal.size());
    // 上传期间暂停状态自动轮询：否则每轮 get_status 会写进同一个 TCP 流，
    // 被板端当文件数据写进 SD，导致上传的文件损坏
    m_uploadActive = true;
    m_autoTimer->stop();
    startNextUploadFile();
}

// 上传状态机：发起当前文件（put_file_start）或全部完成后 reload
void TelemetryClient::startNextUploadFile() {
    if (m_uploadIdx >= m_uploadLocal.size()) {
        // 全部传完 → 让板子重新扫描 /gifs
        sendLine(QStringLiteral("{\"cmd\":\"reload_anims\"}"));
        m_uploadPendingCmd = QStringLiteral("reload_anims");
        m_uploadTimer->start(30000);   // 板端要重新扫描 SD，放宽超时
        return;
    }

    QFile f(m_uploadLocal[m_uploadIdx]);
    if (!f.open(QIODevice::ReadOnly)) {
        emit uploadFinished(m_uploadName, false,
                            QStringLiteral("本地文件打开失败: %1").arg(m_uploadLocal[m_uploadIdx]));
        resetUpload();
        return;
    }
    m_uploadData = f.readAll();
    f.close();

    sendLine(QStringLiteral("{\"cmd\":\"put_file_start\",\"path\":\"%1\",\"size\":%2}")
                 .arg(m_uploadRemote[m_uploadIdx])
                 .arg(m_uploadData.size()));
    m_uploadPendingCmd = QStringLiteral("put_file_start");
    m_uploadTimer->start(20000);
}

void TelemetryClient::resetUpload() {
    m_uploadTimer->stop();
    m_uploadPendingCmd.clear();
    m_uploadData.clear();
    m_uploadIdx = 0;
    m_uploadActive = false;
    if (m_autoIntervalMs > 0) m_autoTimer->start(m_autoIntervalMs);   // 恢复自动轮询
}

// ---------------------------------------------------------------
// 内部
// ---------------------------------------------------------------
void TelemetryClient::sendLine(const QString& line) {
    if (!isConnected()) return;
    QByteArray data = line.toUtf8();
    data.append('\n');
    emit logMessage(QStringLiteral("[发送] %1").arg(QString::fromUtf8(data.trimmed())));
    m_socket->write(data);
}

void TelemetryClient::onSocketConnected() {
    emit logMessage(QStringLiteral("[连接] 成功：%1:%2")
                        .arg(m_socket->peerAddress().toString())
                        .arg(m_socket->peerPort()));
    emit connected();
}

void TelemetryClient::onSocketDisconnected() {
    emit logMessage(QStringLiteral("[连接] 已断开"));
    m_buffer.clear();
    emit disconnected();
}

// 按 \n 分行解析（板端每行一条 JSON）。
// 收到 type=file 文件头后会进入裸字节模式：先精确消费 size 字节（可能含 \n），
// 收满后再回到分行解析，避免二进制数据被 readLine 拆坏。
void TelemetryClient::onSocketReadyRead() {
    m_buffer.append(m_socket->readAll());

    if (m_fetchActive) {              // 文件数据已在缓冲里（或还没到齐）
        receiveFetchBytes();
        if (m_fetchActive) return;
    }

    int idx;
    while ((idx = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(idx).trimmed();
        m_buffer.remove(0, idx + 1);
        if (!line.isEmpty()) handleIncoming(line);
        if (m_fetchActive) {          // 处理到 file 头，切到裸数据模式
            receiveFetchBytes();
            if (m_fetchActive) return;
        }
    }
}

// 从接收缓冲里消费 m_fetchRemaining 字节裸数据；收满后发 fileReceived
void TelemetryClient::receiveFetchBytes() {
    while (m_fetchActive && m_fetchRemaining > 0 && !m_buffer.isEmpty()) {
        const int n = static_cast<int>(qMin<qint64>(m_fetchRemaining, m_buffer.size()));
        m_fetchBuf.append(m_buffer.left(n));
        m_buffer.remove(0, n);
        m_fetchRemaining -= n;
    }
    if (m_fetchActive && m_fetchRemaining == 0) {
        m_fetchActive = false;
        emit fileReceived(m_fetchPath, m_fetchBuf);
        m_fetchBuf.clear();
    }
}

void TelemetryClient::onSocketError(QAbstractSocket::SocketError error) {
    Q_UNUSED(error)
    emit errorOccurred(m_socket->errorString());
}

void TelemetryClient::handleIncoming(const QByteArray& data) {
    // ai_config 含明文 API Key：日志打码，不打印原始 JSON（Key 仅存内存用于聊天页）
    const QString raw = QString::fromUtf8(data);
    if (raw.contains(QStringLiteral("\"type\":\"ai_config\"")))
        emit logMessage(QStringLiteral("[接收] ai_config（含 API Key，已打码）"));
    else
        emit logMessage(QStringLiteral("[接收] %1").arg(raw));

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        emit logMessage(QStringLiteral("[错误] JSON 解析失败：%1").arg(err.errorString()));
        return;
    }
    const QJsonObject root = doc.object();

    const QString type = root.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("pong")) {
        emit logMessage(QStringLiteral("[协议] pong"));
        return;
    }
    if (type == QStringLiteral("ack")) {
        const QString cmd = root.value(QStringLiteral("cmd")).toString();
        const bool ok = root.value(QStringLiteral("ok")).toBool();
        emit logMessage(QStringLiteral("[协议] ack: %1 ok=%2").arg(cmd).arg(ok ? QStringLiteral("true") : QStringLiteral("false")));
        emit commandAcked(cmd, ok);

        // 上传状态机推进：ack 顺序 = put_file_start → (发裸字节) → put_file → … → reload_anims
        if (!m_uploadPendingCmd.isEmpty() && cmd == m_uploadPendingCmd) {
            m_uploadTimer->stop();
            if (!ok) {
                emit uploadFinished(m_uploadName, false, QStringLiteral("板子拒绝: %1").arg(cmd));
                resetUpload();
            } else if (cmd == QStringLiteral("put_file_start")) {
                m_socket->write(m_uploadData);          // 发当前文件的裸字节
                m_uploadPendingCmd = QStringLiteral("put_file");
                m_uploadTimer->start(20000);
            } else if (cmd == QStringLiteral("put_file")) {
                m_uploadIdx++;
                emit uploadProgress(m_uploadIdx, m_uploadLocal.size());
                startNextUploadFile();
            } else if (cmd == QStringLiteral("reload_anims")) {
                emit uploadFinished(m_uploadName, true, QStringLiteral("上传完成"));
                resetUpload();
            }
        }
        return;
    }
    if (type == QStringLiteral("anim_list")) {
        QStringList anims;
        const QJsonArray arr = root.value(QStringLiteral("anims")).toArray();
        for (const QJsonValue& v : arr) anims << v.toString();
        emit logMessage(QStringLiteral("[协议] 动画列表: %1 个").arg(anims.size()));
        emit animListReceived(anims);
        return;
    }
    if (type == QStringLiteral("file")) {
        m_fetchPath    = root.value(QStringLiteral("path")).toString();
        m_fetchRemaining = static_cast<qint64>(root.value(QStringLiteral("size")).toDouble());
        m_fetchBuf.clear();
        m_fetchActive = true;
        emit logMessage(QStringLiteral("[协议] 文件头: %1 (%2 字节)")
                            .arg(m_fetchPath).arg(m_fetchRemaining));
        if (m_fetchRemaining > 0) receiveFetchBytes();  // 头行之后可能紧跟数据
        return;
    }
    if (type == QStringLiteral("error")) {
        emit logMessage(QStringLiteral("[协议] 板子报错: %1").arg(root.value(QStringLiteral("msg")).toString()));
        return;
    }
    if (type == QStringLiteral("wifi_config")) {
        QList<WifiConfigItem> items;
        const QJsonArray arr = root.value(QStringLiteral("networks")).toArray();
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            WifiConfigItem it;
            it.ssid = o.value(QStringLiteral("ssid")).toString();
            it.pass = o.value(QStringLiteral("pass")).toString();
            items << it;
        }
        const bool ap = root.value(QStringLiteral("ap_mode")).toBool();
        emit logMessage(QStringLiteral("[协议] 网络配置: %1 个, AP模式=%2")
                            .arg(items.size()).arg(ap ? QStringLiteral("是") : QStringLiteral("否")));
        emit wifiConfigReceived(items, ap);
        return;
    }
    if (type == QStringLiteral("ai_config")) {
        const QJsonObject c = root.value(QStringLiteral("config")).toObject();
        AiConfigData d;
        d.valid = true;
        d.enabled     = c.value(QStringLiteral("enabled")).toBool();
        d.vendor      = c.value(QStringLiteral("vendor")).toString();
        d.baseUrl     = c.value(QStringLiteral("base_url")).toString();
        d.model       = c.value(QStringLiteral("model")).toString();
        d.apiKeySet   = c.value(QStringLiteral("api_key_set")).toBool();
        d.apiKeyMasked = c.value(QStringLiteral("api_key_masked")).toString();
        d.apiKey      = c.value(QStringLiteral("api_key")).toString();   // 明文（板端回传）
        d.systemPrompt = c.value(QStringLiteral("system_prompt")).toString();
        emit logMessage(QStringLiteral("[协议] AI 配置: enabled=%1, vendor=%2, model=%3, key=%4")
                            .arg(d.enabled ? QStringLiteral("开") : QStringLiteral("关"))
                            .arg(d.vendor, d.model)
                            .arg(d.apiKeySet ? d.apiKeyMasked : QStringLiteral("未设置")));
        emit aiConfigReceived(d);
        return;
    }
    if (type != QStringLiteral("status")) return;

    StatusData s;
    s.valid = true;

    // ---- board ----
    const QJsonObject b = root.value(QStringLiteral("board")).toObject();
    s.chip     = b.value(QStringLiteral("chip")).toString();
    s.cores    = b.value(QStringLiteral("cores")).toInt();
    s.freqMHz  = b.value(QStringLiteral("freq")).toInt();
    s.fw       = b.value(QStringLiteral("fw")).toString();
    s.mode     = b.value(QStringLiteral("mode")).toString();
    s.ledStyle = b.value(QStringLiteral("led")).toString();
    s.brightness = b.value(QStringLiteral("brightness")).toInt();
    s.uptimeMs = static_cast<quint64>(b.value(QStringLiteral("uptime_ms")).toDouble());
    s.localIp  = b.value(QStringLiteral("local_ip")).toString();

    // ---- memory ----
    const QJsonObject m = root.value(QStringLiteral("memory")).toObject();
    s.heapTotal   = static_cast<quint32>(m.value(QStringLiteral("heap_total")).toDouble());
    s.heapFree    = static_cast<quint32>(m.value(QStringLiteral("heap_free")).toDouble());
    s.heapMinFree = static_cast<quint32>(m.value(QStringLiteral("heap_min_free")).toDouble());
    s.psramTotal  = static_cast<quint32>(m.value(QStringLiteral("psram_total")).toDouble());
    s.psramFree   = static_cast<quint32>(m.value(QStringLiteral("psram_free")).toDouble());

    // ---- storage ----
    const QJsonObject st = root.value(QStringLiteral("storage")).toObject();
    s.sdReady = st.value(QStringLiteral("ready")).toBool();
    s.sdTotal = static_cast<quint64>(st.value(QStringLiteral("total")).toDouble());
    s.sdUsed  = static_cast<quint64>(st.value(QStringLiteral("used")).toDouble());

    // ---- network ----
    const QJsonObject n = root.value(QStringLiteral("network")).toObject();
    s.netConnected = n.value(QStringLiteral("connected")).toBool();
    s.rssi       = n.value(QStringLiteral("rssi")).toInt();
    s.uploadBps  = static_cast<quint32>(n.value(QStringLiteral("upload_bps")).toDouble());
    s.downloadBps = static_cast<quint32>(n.value(QStringLiteral("download_bps")).toDouble());

    s.ts = static_cast<qint64>(root.value(QStringLiteral("ts")).toDouble());

    emit statusReceived(s);
}
