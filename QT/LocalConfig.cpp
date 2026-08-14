// LocalConfig.cpp — 本地配置读写（QJsonDocument，缩进格式化）
#include "LocalConfig.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonParseError>

QString LocalConfig::filePath() {
    // 与可执行文件同目录：免安装程序随目录整体拷贝/移动，配置跟着走
    return QCoreApplication::applicationDirPath() + "/config.json";
}

LocalConfig::Data LocalConfig::load() {
    Data d;
    bool needCreate = true;   // 文件不存在或解析失败 → 用默认值新建

    QFile f(filePath());
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray raw = f.readAll();
        f.close();

        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonObject o = doc.object();
            d.host = o.value("host").toString(d.host).trimmed();
            d.port = o.value("port").toInt(d.port);
            d.logFreqMs = o.value("log_freq_ms").toInt(d.logFreqMs);

            // ---- 传感器面板 ----
            d.lhmUrl = o.value("lhm_url").toString(d.lhmUrl).trimmed();
            d.sensorPushPeriodMs = o.value("sensor_push_period_ms").toInt(d.sensorPushPeriodMs);
            const QJsonObject slotsObj = o.value("sensor_slots").toObject();
            for (auto it = slotsObj.constBegin(); it != slotsObj.constEnd(); ++it) {
                const QString slot = it.key();
                if (slot != "cpu" && slot != "gpu" && slot != "ram" && slot != "disk")
                    continue;   // 只认已知槽位
                const QJsonObject so = it.value().toObject();
                SlotAssignment a;
                a.sensorId   = so.value("sensor").toString();
                a.sensorName = so.value("name").toString();
                a.minV = so.value("min").toDouble(0);
                a.maxV = so.value("max").toDouble(100);
                if (!a.sensorId.isEmpty()) d.sensorSlots.insert(slot, a);
            }

            d.loaded = true;   // 成功读到已有配置 → 上层可据此自动连接
            needCreate = false;   // 文件有效，按文件内容走
        }
    }

    // 兜底校验：非法值回退默认（避免端口 0 / 负刷新频率等让程序行为异常）
    if (d.host.isEmpty()) d.host = Data().host;
    d.port = qBound(1, d.port, 65535);
    d.logFreqMs = qMax(0, d.logFreqMs);
    if (d.lhmUrl.isEmpty()) d.lhmUrl = Data().lhmUrl;
    d.sensorPushPeriodMs = qBound(200, d.sensorPushPeriodMs, 60000);  // 0.2s~60s
    if (d.sensorSlots.size() > 4)
        d.sensorSlots.clear();   // 异常：只接受固定 4 槽

    if (needCreate) save(d);   // 首次启动/文件损坏：以默认参数新建一份
    return d;
}

bool LocalConfig::save(const Data& d) {
    QJsonObject o;
    o.insert("host", d.host);
    o.insert("port", d.port);
    o.insert("log_freq_ms", d.logFreqMs);

    // ---- 传感器面板 ----
    o.insert("lhm_url", d.lhmUrl);
    o.insert("sensor_push_period_ms", d.sensorPushPeriodMs);
    QJsonObject slotsObj;
    for (auto it = d.sensorSlots.constBegin(); it != d.sensorSlots.constEnd(); ++it) {
        const SlotAssignment& a = it.value();
        QJsonObject so;
        so.insert("sensor", a.sensorId);
        so.insert("name", a.sensorName);
        so.insert("min", a.minV);
        so.insert("max", a.maxV);
        slotsObj.insert(it.key(), so);
    }
    o.insert("sensor_slots", slotsObj);

    const QByteArray raw = QJsonDocument(o).toJson(QJsonDocument::Indented);
    QFile f(filePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    const qint64 n = f.write(raw);
    f.close();
    return n == raw.size();
}
