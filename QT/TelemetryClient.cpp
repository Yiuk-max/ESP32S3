#include "TelemetryClient.h"

#include <QTcpSocket>
#include <QTimer>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QDebug>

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
}

TelemetryClient::~TelemetryClient() = default;

bool TelemetryClient::isConnected() const {
    return m_socket->state() == QAbstractSocket::ConnectedState;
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

// 按 \n 分行解析（板端每行一条 JSON）
void TelemetryClient::onSocketReadyRead() {
    m_buffer.append(m_socket->readAll());
    int idx;
    while ((idx = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(idx).trimmed();
        m_buffer.remove(0, idx + 1);
        if (!line.isEmpty()) handleIncoming(line);
    }
}

void TelemetryClient::onSocketError(QAbstractSocket::SocketError error) {
    Q_UNUSED(error)
    emit errorOccurred(m_socket->errorString());
}

void TelemetryClient::handleIncoming(const QByteArray& data) {
    emit logMessage(QStringLiteral("[接收] %1").arg(QString::fromUtf8(data)));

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
        return;
    }
    if (type == QStringLiteral("error")) {
        emit logMessage(QStringLiteral("[协议] 板子报错: %1").arg(root.value(QStringLiteral("msg")).toString()));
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
