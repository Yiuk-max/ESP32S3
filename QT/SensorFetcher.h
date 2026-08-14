// SensorFetcher.h — LHM（Libre Hardware Monitor）数据采集
// 直连 http://localhost:8085/data.json（HTTP + JSON 树形结构），
// 递归解析所有带 SensorId 的叶子节点，供“传感器面板”页列表 / 推送使用。
// 与 open-sensor-panel 的 main.py::walk() 同一思路（Value 按首个空格拆 数值/单位）。
#pragma once

#include <QObject>
#include <QList>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QJsonObject;

// 一个 LHM 传感器（叶子节点）
struct SensorInfo {
    QString id;          // SensorId，如 /intelcpu/0/load/0
    QString text;        // 显示名，如 "CPU Total"
    QString value;       // 原始值字符串，如 "42 %" / "81.0 °C"
    QString unit;        // 单位，如 "%" / "°C" / "V"（空 = 无单位）
    double  valueNum = 0; // 解析出的数值
    QString minValue;    // LHM Min 原始字符串（如 "0.705 V"），供默认量程参考
    QString maxValue;    // LHM Max 原始字符串（如 "100.0 °C"），供默认量程参考
};

class SensorFetcher : public QObject {
    Q_OBJECT
public:
    explicit SensorFetcher(QObject* parent = nullptr);
    ~SensorFetcher() override;

    void setUrl(const QString& url);   // 例：http://localhost:8085/data.json
    void fetchOnce();                  // 拉一次最新数据
    void start(int periodMs);          // 周期自动拉取（periodMs<=0 等效 stop），立即先拉一次
    void stop();

signals:
    void sensorsReady(const QList<SensorInfo>& list);   // 拉取成功
    void fetchError(const QString& message);            // 拉取失败

private slots:
    void onReplyFinished();

private:
    void walkNode(const QJsonObject& node, QList<SensorInfo>& out);
    void parseValue(const QString& raw, double& num, QString& unit);  // "42 %" → 42 / "%"

    QNetworkAccessManager* m_nam = nullptr;
    QTimer* m_timer = nullptr;
    QString m_url = QStringLiteral("http://localhost:8085/data.json");
    bool    m_fetching = false;   // 上一请求未完成时跳过新请求，防止堆积
};
