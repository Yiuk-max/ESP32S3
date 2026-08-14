// SensorFetcher.cpp — LHM 数据采集实现
#include "SensorFetcher.h"

#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QNetworkProxy>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QJsonArray>
#include <QJsonParseError>
#include <QUrl>

SensorFetcher::SensorFetcher(QObject* parent)
    : QObject(parent)
{
    m_nam = new QNetworkAccessManager(this);
    // 关键：禁用系统代理，否则 Windows 上开着代理/VPN 时
    // 连 localhost:8085 会被代理拦截（与 ChatPage / TelemetryClient 同一处理）
    m_nam->setProxy(QNetworkProxy::NoProxy);

    m_timer = new QTimer(this);
    m_timer->setInterval(1000);
    connect(m_timer, &QTimer::timeout, this, &SensorFetcher::fetchOnce);
}

SensorFetcher::~SensorFetcher() = default;

void SensorFetcher::setUrl(const QString& url) {
    m_url = url.trimmed();
}

void SensorFetcher::start(int periodMs) {
    if (periodMs <= 0) {
        stop();
        return;
    }
    m_timer->setInterval(periodMs);
    m_timer->start();
    fetchOnce();   // 立即拉一次，不用等第一个周期
}

void SensorFetcher::stop() {
    m_timer->stop();
}

void SensorFetcher::fetchOnce() {
    if (m_fetching) return;              // 上一请求未完成：跳过本次，防止堆积
    if (m_url.isEmpty()) {
        emit fetchError(QStringLiteral("LHM 地址为空"));
        return;
    }
    m_fetching = true;

    QNetworkRequest rq{QUrl(m_url)};
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    rq.setTransferTimeout(5000);         // 本地服务 5s 足够；卡住也能恢复
#endif
    QNetworkReply* reply = m_nam->get(rq);
    connect(reply, &QNetworkReply::finished, this, &SensorFetcher::onReplyFinished);
}

void SensorFetcher::onReplyFinished() {
    QNetworkReply* reply = qobject_cast<QNetworkReply*>(sender());
    m_fetching = false;
    if (!reply) return;
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        emit fetchError(reply->errorString());
        return;
    }
    const QByteArray raw = reply->readAll();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        emit fetchError(QStringLiteral("LHM 返回数据解析失败：%1").arg(pe.errorString()));
        return;
    }

    QList<SensorInfo> list;
    walkNode(doc.object(), list);
    emit sensorsReady(list);
}

// 递归整棵树：凡带 SensorId 的节点都收（LHM 里叶子节点才有 SensorId）
void SensorFetcher::walkNode(const QJsonObject& node, QList<SensorInfo>& out) {
    const QString sid = node.value(QStringLiteral("SensorId")).toString();
    if (!sid.isEmpty()) {
        SensorInfo info;
        info.id = sid;
        info.text = node.value(QStringLiteral("Text")).toString();
        info.value = node.value(QStringLiteral("Value")).toString();
        info.minValue = node.value(QStringLiteral("Min")).toString();
        info.maxValue = node.value(QStringLiteral("Max")).toString();
        parseValue(info.value, info.valueNum, info.unit);
        out.append(info);
    }
    const QJsonValue children = node.value(QStringLiteral("Children"));
    if (children.isArray()) {
        const QJsonArray arr = children.toArray();
        for (const QJsonValue& v : arr) {
            if (v.isObject()) walkNode(v.toObject(), out);
        }
    }
}

// "42 %" → 42 / "%"；"81.0 °C" → 81.0 / "°C"；"1.359 V" → 1.359 / "V"；
// "N/A"（无空格）→ 0 / ""（解析失败兜底）
void SensorFetcher::parseValue(const QString& raw, double& num, QString& unit) {
    num = 0;
    unit.clear();
    const QString s = raw.trimmed();
    if (s.isEmpty()) return;
    int i = 0;
    while (i < s.size() && !s.at(i).isSpace()) i++;
    if (i == 0) return;                       // 没有数值部分
    bool ok = false;
    num = s.left(i).toDouble(&ok);
    if (!ok) num = 0;
    unit = s.mid(i).trimmed();
}
