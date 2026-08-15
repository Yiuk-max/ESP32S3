// MainWindowSensorPage.h — 传感器面板页
// 交互：① 点右侧预览中的位置选中槽位 → ② 点左侧传感器列表指派到该位置。
// 右侧 SensorPanelPreview 与板端屏幕（320x172）同布局、同配色，所见即所得。
// LHM 数据在后台周期拉取，实时刷新预览；连接板子后可按周期推送 sensor_batch。
#pragma once

#include <QWidget>
#include <QList>
#include <QString>
#include <QStringList>
#include <QHash>
#include <QMap>
#include <QVector>

#include "SensorFetcher.h"
#include "TelemetryClient.h"

class QLineEdit;
class QPushButton;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QComboBox;
class QShowEvent;
class SensorPanelPreview;

class MainWindowSensorPage : public QWidget {
    Q_OBJECT
public:
    explicit MainWindowSensorPage(TelemetryClient* client, QWidget* parent = nullptr);

    // MainWindow 转达：连接状态 / 最新板端状态 / 控制指令 ack
    void onClientConnected();
    void onClientDisconnected();
    void onStatusData(const StatusData& s);
    void onCommandAcked(const QString& cmd, bool ok);

signals:
    void toastRequested(const QString& text, bool error);
    void logRequested(const QString& line);

protected:
    // 切到本页（QTabWidget 换页）时触发：已连接板子则自动开始推送
    void showEvent(QShowEvent* event) override;

private slots:
    void onRefreshList();
    void onFilterChanged(const QString& text);
    void onFetchReady(const QList<SensorInfo>& list);
    void onFetchError(const QString& message);
    void onPreviewSlotClicked(const QString& slot);
    void onListItemClicked(QListWidgetItem* item);
    void onClearSlot();
    void onApplyPush();
    void onStopPush();
    void onClearPanel();
    void onPeriodChanged();

private:
    // 一个槽的指派配置（本地持久化）
    struct SlotCfg {
        QString sensorId;    // 空 = 未指派
        QString sensorName;  // 清洗/截断后的显示名（推送用）
        QString unit;        // 上次取到的单位
        double  minV = 0;
        double  maxV = 100;
    };

    void loadConfig();
    void saveConfig() const;
    bool applyDefaultSlotsIfNeeded();           // 首次拉取时为空槽填常见默认传感器
    SensorInfo findSensor(const QString& id) const;              // 精确匹配
    SensorInfo findFirstByPattern(const QStringList& subs) const; // id 含全部子串
    void assignSensor(const QString& slot, const SensorInfo& si);
    void clearSlot(const QString& slot);
    void fillSlotDefaults(SlotCfg& cfg, const SensorInfo& si) const;
    QString deriveSubText(const QString& slot, const SlotCfg& cfg) const;
    void refreshSlot(const QString& slot);      // 用最新 LHM 值刷新一个槽
    void refreshAllSlots();
    void updateBottomBar();                     // IP / WIFI 状态栏
    void rebuildList();                          // 重建可指派列表（含已指派标记）
    void updateItemMark(const QString& sensorId); // 更新单个列表项的已指派图标
    QList<SensorRowItem> currentRows() const;    // 推送用（4 槽按序）
    QString formatValue(double v, const QString& unit) const;
    static QString slotTitle(const QString& slot);

    void setLhmState(bool ok);
    void updateStatus(const QString& text, const QString& color = QString());
    void setPushing(bool pushing);
    void updatePushEnabled();
    void tryAutoPush();                  // 板端为传感器模式且数据就绪时自动开始推流（本次连接后一次）
    void maybeAutoPushOnPageShow();      // 切到本页自动推流：已连接且数据就绪则直接开始推送

    TelemetryClient* m_client = nullptr;
    SensorFetcher    m_fetcher;

    // ---- UI ----
    QLabel*        m_lhmDot = nullptr;
    QLabel*        m_lhmState = nullptr;
    QLineEdit*     m_urlEdit = nullptr;
    QPushButton*   m_refreshBtn = nullptr;
    QLineEdit*     m_filterEdit = nullptr;
    QListWidget*   m_sensorList = nullptr;
    SensorPanelPreview* m_preview = nullptr;
    QComboBox*     m_periodCombo = nullptr;
    QPushButton*   m_applyBtn = nullptr;
    QPushButton*   m_stopBtn = nullptr;
    QPushButton*   m_clearPanelBtn = nullptr;
    QPushButton*   m_clearSlotBtn = nullptr;
    QLabel*        m_statusLabel = nullptr;

    // ---- 状态 ----
    QList<SensorInfo> m_allSensors;              // 最近一次拉取的完整表
    QMap<QString, SlotCfg> m_slotsCfg;           // cpu/gpu/ram/disk → 指派
    QHash<QString, QVector<double>> m_history;   // 槽 → 历史（折线图）
    QHash<QString, QListWidgetItem*> m_idToItem; // 传感器 id → 列表项
    QString m_selectedSlot;                      // 预览中选中的槽
    bool m_defaultsApplied = false;              // 默认指派是否已尝试
    bool m_refreshingList = false;               // 本次拉取用于重建列表
    StatusData m_lastStatus;                     // 最新板端状态（底部栏）
    bool m_pushing = false;
    bool m_awaitingModeAck = false;
    bool m_autoPushPending = false;      // 本次连接后待自动推流（板端 sensor 模式 + 数据就绪时触发一次）
    bool m_autoPushOnPageShow = false;   // 切到本页后待自动推流（已连接 + 数据就绪时触发一次）
};
