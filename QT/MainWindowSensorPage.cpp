// MainWindowSensorPage.cpp — 传感器面板页实现（预览 + 点击指派）
#include "MainWindowSensorPage.h"
#include "SensorPanelPreview.h"

#include "LocalConfig.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QListWidget>
#include <QListWidgetItem>
#include <QComboBox>
#include <QIcon>
#include <QPixmap>
#include <QPainter>
#include <QSignalBlocker>
#include <QShowEvent>
#include <QTimer>

// 文件内小工具 ---------------------------------------------------------------
// 槽位颜色（与预览里各槽的圆点图标一致）
static QColor slotColor(const QString& slot) {
    if (slot == QStringLiteral("cpu"))  return QColor(0x3e, 0xc6, 0xe0);
    if (slot == QStringLiteral("gpu"))  return QColor(0x7d, 0xe3, 0x6c);
    if (slot == QStringLiteral("ram"))  return QColor(0xff, 0xd2, 0x6a);
    if (slot == QStringLiteral("disk")) return QColor(0xff, 0x8a, 0x65);
    return QColor(0x88, 0x88, 0x88);
}

static QIcon slotBulletIcon(const QString& slot) {
    QPixmap pm(12, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(slotColor(slot));
    p.drawEllipse(1, 1, 10, 10);
    p.end();
    return QIcon(pm);
}

// "100.0 °C" → 100.0（解析失败 ok=false）
static double parseNumber(const QString& s, bool& ok) {
    const QString t = s.trimmed();
    int i = 0;
    while (i < t.size() && !t.at(i).isSpace()) i++;
    return t.left(i).toDouble(&ok);
}

// 字节值统一转成 GB 显示
static double toGB(const SensorInfo& s) {
    const QString u = s.unit.toLower();
    if (u.contains(QStringLiteral("gb"))) return s.valueNum;
    if (u.contains(QStringLiteral("mb"))) return s.valueNum / 1024.0;
    if (u.contains(QStringLiteral("tb"))) return s.valueNum * 1024.0;
    if (u.contains(QStringLiteral("b")))  return s.valueNum / (1024.0 * 1024 * 1024);
    return s.valueNum;
}

// ---------------------------------------------------------------
// 构造：UI + 信号
// ---------------------------------------------------------------
MainWindowSensorPage::MainWindowSensorPage(TelemetryClient* client, QWidget* parent)
    : QWidget(parent)
    , m_client(client)
{
    m_fetcher.setParent(this);

    QVBoxLayout* v = new QVBoxLayout(this);
    v->setContentsMargins(14, 10, 14, 14);
    v->setSpacing(8);

    // ---- 顶部：LHM 状态 + 地址 + 刷新 ----
    QHBoxLayout* top = new QHBoxLayout;
    m_lhmDot = new QLabel(this);
    m_lhmDot->setFixedSize(14, 14);
    m_lhmDot->setStyleSheet(QStringLiteral("background:#888888;border-radius:7px;"));
    top->addWidget(m_lhmDot);
    m_lhmState = new QLabel(QStringLiteral("LHM 未连接"), this);
    top->addWidget(m_lhmState);
    top->addSpacing(10);
    top->addWidget(new QLabel(QStringLiteral("LHM 地址:"), this));
    m_urlEdit = new QLineEdit(QStringLiteral("http://localhost:8085/data.json"), this);
    m_urlEdit->setMinimumWidth(260);
    m_urlEdit->setPlaceholderText("http://localhost:8085/data.json");
    top->addWidget(m_urlEdit);
    m_refreshBtn = new QPushButton(QStringLiteral("刷新列表"), this);
    top->addWidget(m_refreshBtn);
    top->addStretch(1);
    v->addLayout(top);

    // ---- 中：左=传感器列表  右=板端预览 ----
    QHBoxLayout* mid = new QHBoxLayout;

    QWidget* left = new QWidget(this);
    QVBoxLayout* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->addWidget(new QLabel(QStringLiteral("全部传感器（先点右侧位置，再点这里指派）"), left));
    m_filterEdit = new QLineEdit(left);
    m_filterEdit->setPlaceholderText(QStringLiteral("搜索传感器…（按名称 / SensorId）"));
    lv->addWidget(m_filterEdit);
    m_sensorList = new QListWidget(left);
    lv->addWidget(m_sensorList, 1);

    QWidget* right = new QWidget(this);
    QVBoxLayout* rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->addWidget(new QLabel(QStringLiteral("板端预览：① 点击选中位置  ② 点左侧列表指派到该位置"), right));
    m_preview = new SensorPanelPreview(right);
    m_preview->setMinimumSize(320, 172);
    rv->addWidget(m_preview, 1);

    mid->addWidget(left, 2);
    mid->addWidget(right, 3);
    v->addLayout(mid, 1);

    // ---- 底：操作按钮 + 周期 + 状态 ----
    QHBoxLayout* bot = new QHBoxLayout;
    m_clearSlotBtn = new QPushButton(QStringLiteral("清空选中位置"), this);
    bot->addWidget(m_clearSlotBtn);
    bot->addSpacing(8);
    bot->addWidget(new QLabel(QStringLiteral("推送周期:"), this));
    m_periodCombo = new QComboBox(this);
    m_periodCombo->addItem(QStringLiteral("0.5 秒"), 500);
    m_periodCombo->addItem(QStringLiteral("1 秒"), 1000);
    m_periodCombo->addItem(QStringLiteral("2 秒"), 2000);
    m_periodCombo->addItem(QStringLiteral("3 秒"), 3000);
    m_periodCombo->addItem(QStringLiteral("5 秒"), 5000);
    m_periodCombo->addItem(QStringLiteral("10 秒"), 10000);
    m_periodCombo->setCurrentIndex(1);   // 默认 1 秒
    bot->addWidget(m_periodCombo);
    bot->addSpacing(12);
    m_applyBtn = new QPushButton(QStringLiteral("应用并开始推送"), this);
    m_applyBtn->setEnabled(false);
    bot->addWidget(m_applyBtn);
    m_stopBtn = new QPushButton(QStringLiteral("停止"), this);
    m_stopBtn->setEnabled(false);
    bot->addWidget(m_stopBtn);
    m_clearPanelBtn = new QPushButton(QStringLiteral("清空板端"), this);
    m_clearPanelBtn->setEnabled(false);
    bot->addWidget(m_clearPanelBtn);
    bot->addStretch(1);
    v->addLayout(bot);

    m_statusLabel = new QLabel(
        QStringLiteral("就绪：先点“刷新列表”采集 LHM 数据，点右侧预览位置后用左侧列表指派；连接板子后可推送"),
        this);
    m_statusLabel->setWordWrap(true);
    v->addWidget(m_statusLabel);

    // ---- 信号 ----
    connect(m_refreshBtn, &QPushButton::clicked, this, &MainWindowSensorPage::onRefreshList);
    connect(m_filterEdit, &QLineEdit::textChanged, this, &MainWindowSensorPage::onFilterChanged);
    connect(m_sensorList, &QListWidget::itemClicked, this, &MainWindowSensorPage::onListItemClicked);
    connect(m_preview, &SensorPanelPreview::slotClicked, this, &MainWindowSensorPage::onPreviewSlotClicked);
    connect(m_clearSlotBtn, &QPushButton::clicked, this, &MainWindowSensorPage::onClearSlot);
    connect(m_applyBtn, &QPushButton::clicked, this, &MainWindowSensorPage::onApplyPush);
    connect(m_stopBtn, &QPushButton::clicked, this, &MainWindowSensorPage::onStopPush);
    connect(m_clearPanelBtn, &QPushButton::clicked, this, &MainWindowSensorPage::onClearPanel);
    connect(m_periodCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindowSensorPage::onPeriodChanged);
    connect(&m_fetcher, &SensorFetcher::sensorsReady, this, &MainWindowSensorPage::onFetchReady);
    connect(&m_fetcher, &SensorFetcher::fetchError,   this, &MainWindowSensorPage::onFetchError);

    loadConfig();
    refreshAllSlots();
    updateBottomBar();

    // 启动后自动拉一次 LHM：打开页面即有默认数据
    QTimer::singleShot(400, this, &MainWindowSensorPage::onRefreshList);
}

// ---------------------------------------------------------------
// 外部状态注入（MainWindow 转达）
// ---------------------------------------------------------------
void MainWindowSensorPage::onClientConnected() {
    updatePushEnabled();
    m_clearPanelBtn->setEnabled(true);
    updateBottomBar();
    updateStatus(QStringLiteral("板子已连接：可“应用并开始推送”；先点预览位置再点列表指派"));
    // 需求1：本次连接标记为“等待自动推流”——若板端是传感器模式且 LHM 数据就绪则自动开始监控
    m_autoPushPending = true;
    if (m_allSensors.isEmpty() && !m_refreshingList)
        onRefreshList();   // 顺带拉一次 LHM，方便上手
}

void MainWindowSensorPage::onClientDisconnected() {
    if (m_pushing) {
        m_fetcher.stop();
        m_pushing = false;
        m_awaitingModeAck = false;
        m_stopBtn->setEnabled(false);
    }
    m_autoPushPending = false;   // 断开：取消待自动推流
    m_autoPushOnPageShow = false; // 断开：取消切页自动推流
    updatePushEnabled();
    m_clearPanelBtn->setEnabled(false);
    updateBottomBar();
    updateStatus(QStringLiteral("板子已断开：LHM 采集与预览仍可用，推送需先连接板子"));
}

void MainWindowSensorPage::onStatusData(const StatusData& s) {
    m_lastStatus = s;
    updateBottomBar();

    // 需求2联动：本上位机在推流，但板端已不在传感器模式（数据源断开 → 板子 5s 超时自动回时钟，
    // 或用户手动切到其它模式）→ 自动停止推送，避免“上位机还在推、板子显示时钟”的脱节状态。
    if (m_pushing && !m_awaitingModeAck && s.mode != QStringLiteral("sensor")) {
        m_fetcher.stop();
        m_pushing = false;
        setPushing(false);
        updateStatus(QStringLiteral("板端已退出传感器模式，已停止推送"), QStringLiteral("#e67e22"));
    }

    // 需求1：本次连接后板端为传感器模式 → 尝试自动开始推流（数据未就绪则等 LHM 拉取完成）
    tryAutoPush();
}

void MainWindowSensorPage::onCommandAcked(const QString& cmd, bool ok) {
    if (cmd == QStringLiteral("set_mode") && m_awaitingModeAck) {
        m_awaitingModeAck = false;
        if (ok) updateStatus(QStringLiteral("已切换传感器模式，推送中…"), QStringLiteral("#2ecc71"));
        else {
            updateStatus(QStringLiteral("板端固件未识别 sensor 模式（需升级固件），数据仍在推送"), QStringLiteral("#e67e22"));
            emit logRequested(QStringLiteral("[传感器] 板端未识别 sensor 模式，当前固件需升级（M1）"));
        }
        return;
    }
    if (cmd == QStringLiteral("sensor_clear")) {
        if (ok) updateStatus(QStringLiteral("板端传感器面板已清空"), QStringLiteral("#2ecc71"));
        else    updateStatus(QStringLiteral("清空失败：板端固件不支持（需升级固件）"), QStringLiteral("#e74c3c"));
        return;
    }
    if (cmd == QStringLiteral("sensor_batch")) {
        if (!ok) updateStatus(QStringLiteral("板端拒绝 sensor_batch（固件需升级）"), QStringLiteral("#e74c3c"));
        return;
    }
}

// ---------------------------------------------------------------
// LHM 拉取
// ---------------------------------------------------------------
void MainWindowSensorPage::onRefreshList() {
    m_fetcher.setUrl(m_urlEdit->text().trimmed());
    m_refreshingList = true;
    saveConfig();   // 顺便记住地址
    updateStatus(QStringLiteral("正在拉取 LHM 数据…"), QStringLiteral("#1f6feb"));
    m_fetcher.fetchOnce();
}

void MainWindowSensorPage::onFilterChanged(const QString& text) {
    const QString t = text.trimmed().toLower();
    for (int i = 0; i < m_sensorList->count(); ++i) {
        QListWidgetItem* it = m_sensorList->item(i);
        const bool match = t.isEmpty()
            || it->text().contains(t, Qt::CaseInsensitive)
            || it->data(Qt::UserRole).toString().contains(t, Qt::CaseInsensitive);
        it->setHidden(!match);
    }
}

void MainWindowSensorPage::onFetchReady(const QList<SensorInfo>& list) {
    m_allSensors = list;
    setLhmState(true);

    const bool defaultsChanged = applyDefaultSlotsIfNeeded();
    // 预览 = 静态快照（照片），仅展示用：只在手动“刷新列表”/启动初始化/首次填默认槽时
    // 填充一次数据；推送周期拉取只更新数据与推送，不刷新预览。
    const bool fillPreview = m_refreshingList || defaultsChanged;
    if (m_refreshingList) {
        m_refreshingList = false;
        rebuildList();
        updateStatus(QStringLiteral("已拉取 %1 个传感器；点预览位置后用左侧列表指派").arg(list.size()),
                     QStringLiteral("#2ecc71"));
    } else if (defaultsChanged) {
        rebuildList();   // 默认指派改变了列表标记
    }

    if (fillPreview) {
        refreshAllSlots();
        updateBottomBar();
    }
    if (m_pushing)
        m_client->sendSensorBatch(currentRows());
    tryAutoPush();   // 需求1：等 LHM 数据就绪后，若板端是传感器模式则自动开始推流
    maybeAutoPushOnPageShow();   // 切页自动推：等 LHM 数据就绪后再补触发一次
}

void MainWindowSensorPage::onFetchError(const QString& message) {
    setLhmState(false);
    updateStatus(QStringLiteral("LHM 拉取失败：%1").arg(message), QStringLiteral("#e74c3c"));
    emit logRequested(QStringLiteral("[传感器] LHM 拉取失败：%1").arg(message));
}

// ---------------------------------------------------------------
// 预览交互 / 指派
// ---------------------------------------------------------------
void MainWindowSensorPage::onPreviewSlotClicked(const QString& slot) {
    m_selectedSlot = slot;
    m_preview->setSelectedSlot(slot);
    const QString cur = m_slotsCfg.value(slot).sensorId;
    updateStatus(cur.isEmpty()
                     ? QStringLiteral("已选中「%1」位置，点左侧列表指派传感器").arg(slotTitle(slot))
                     : QStringLiteral("已选中「%1」位置（当前：%2），点左侧列表可改派")
                           .arg(slotTitle(slot), m_slotsCfg.value(slot).sensorName),
                 QStringLiteral("#1f6feb"));
}

void MainWindowSensorPage::onListItemClicked(QListWidgetItem* item) {
    const QString id = item->data(Qt::UserRole).toString();
    if (m_selectedSlot.isEmpty()) {
        updateStatus(QStringLiteral("请先在右侧预览中点击要指派的位置，再点左侧传感器"), QStringLiteral("#e67e22"));
        return;
    }

    // 再次点击已指派到当前槽位的传感器 = 取消指派（槽位清空，绿色圆圈消失）
    if (m_slotsCfg.value(m_selectedSlot).sensorId == id) {
        const QString nm = m_slotsCfg.value(m_selectedSlot).sensorName;
        clearSlot(m_selectedSlot);   // 清配置/历史/刷新预览/保存/重建列表(去掉图标)
        updateStatus(QStringLiteral("已取消指派：%1 不再显示在 %2").arg(nm, slotTitle(m_selectedSlot)),
                     QStringLiteral("#e67e22"));
        if (m_pushing) m_client->sendSensorBatch(currentRows());
        return;
    }

    for (const SensorInfo& si : m_allSensors) {
        if (si.id == id) {
            const QString oldId = m_slotsCfg.value(m_selectedSlot).sensorId;   // 目标槽旧指派（去图标用）
            // 该传感器若已指派到其它槽位，先解除（一个传感器只显示在一个位置）
            QStringList moveFrom;
            for (auto it = m_slotsCfg.constBegin(); it != m_slotsCfg.constEnd(); ++it)
                if (it.key() != m_selectedSlot && it.value().sensorId == id) moveFrom << it.key();
            for (const QString& t : moveFrom) {
                m_slotsCfg[t] = SlotCfg();
                m_history[t].clear();
                refreshSlot(t);
            }
            assignSensor(m_selectedSlot, si);
            saveConfig();
            refreshSlot(m_selectedSlot);
            if (!oldId.isEmpty()) updateItemMark(oldId);   // 旧指派项的圆圈去掉，不残留
            updateItemMark(id);
            updateStatus(QStringLiteral("已把 %1 指派到 %2").arg(si.text, slotTitle(m_selectedSlot)),
                         QStringLiteral("#2ecc71"));
            if (m_pushing) m_client->sendSensorBatch(currentRows());
            return;
        }
    }
    updateStatus(QStringLiteral("未找到该传感器数据（请先点“刷新列表”）"), QStringLiteral("#e74c3c"));
}

void MainWindowSensorPage::onClearSlot() {
    if (m_selectedSlot.isEmpty()) {
        updateStatus(QStringLiteral("先在右侧预览中点击一个位置"), QStringLiteral("#e67e22"));
        return;
    }
    clearSlot(m_selectedSlot);
    updateStatus(QStringLiteral("已清空「%1」位置").arg(slotTitle(m_selectedSlot)), QStringLiteral("#2ecc71"));
}

// ---------------------------------------------------------------
// 推送控制
// ---------------------------------------------------------------
void MainWindowSensorPage::onApplyPush() {
    m_autoPushPending = false;   // 手动接管推送：取消待自动推流
    m_autoPushOnPageShow = false; // 手动接管：取消切页自动推流
    if (!m_client->isConnected()) {
        updateStatus(QStringLiteral("未连接板子：连接后才能推送"), QStringLiteral("#e74c3c"));
        return;
    }
    if (currentRows().isEmpty()) {
        updateStatus(QStringLiteral("请先在预览中指派至少 1 个位置"), QStringLiteral("#e74c3c"));
        return;
    }
    saveConfig();
    m_awaitingModeAck = true;
    m_client->setDisplayMode(QStringLiteral("sensor"));
    setPushing(true);
    m_fetcher.start(m_periodCombo->currentData().toInt());   // 周期拉取+推送（立即一次）
    updateStatus(QStringLiteral("已开始推送（等待板子切换传感器模式…）"), QStringLiteral("#2ecc71"));
}

void MainWindowSensorPage::onStopPush() {
    m_fetcher.stop();
    m_awaitingModeAck = false;
    m_autoPushPending = false;   // 用户手动停止：不再自动恢复推流
    m_autoPushOnPageShow = false; // 用户手动停止：本次切页不再自动推
    setPushing(false);
    updateStatus(QStringLiteral("已停止推送（板子保留上次显示）"));
}

void MainWindowSensorPage::onClearPanel() {
    if (!m_client->isConnected()) {
        updateStatus(QStringLiteral("未连接板子：无法清空"), QStringLiteral("#e74c3c"));
        return;
    }
    m_client->clearSensorPanel();
    updateStatus(QStringLiteral("已发送清空指令"));
}

void MainWindowSensorPage::onPeriodChanged() {
    saveConfig();
    if (m_pushing)
        m_fetcher.start(m_periodCombo->currentData().toInt());
}

// ---------------------------------------------------------------
// 配置 / 默认指派
// ---------------------------------------------------------------
void MainWindowSensorPage::loadConfig() {
    const LocalConfig::Data d = LocalConfig::load();
    m_urlEdit->setText(d.lhmUrl);
    const int idx = m_periodCombo->findData(d.sensorPushPeriodMs);
    if (idx >= 0) {
        QSignalBlocker b(m_periodCombo);
        m_periodCombo->setCurrentIndex(idx);
    }
    m_slotsCfg.clear();
    for (auto it = d.sensorSlots.constBegin(); it != d.sensorSlots.constEnd(); ++it) {
        SlotCfg cfg;
        cfg.sensorId = it.value().sensorId;
        cfg.sensorName = it.value().sensorName;
        cfg.minV = it.value().minV;
        cfg.maxV = it.value().maxV;
        cfg.unit.clear();
        m_slotsCfg.insert(it.key(), cfg);
    }
}

void MainWindowSensorPage::saveConfig() const {
    LocalConfig::Data d = LocalConfig::load();   // 先读再改，避免覆盖 host/port 等
    d.lhmUrl = m_urlEdit->text().trimmed();
    d.sensorPushPeriodMs = m_periodCombo->currentData().toInt();
    d.sensorSlots.clear();
    for (auto it = m_slotsCfg.constBegin(); it != m_slotsCfg.constEnd(); ++it) {
        LocalConfig::SlotAssignment a;
        a.sensorId = it.value().sensorId;
        a.sensorName = it.value().sensorName;
        a.minV = it.value().minV;
        a.maxV = it.value().maxV;
        d.sensorSlots.insert(it.key(), a);
    }
    LocalConfig::save(d);
}

// 首次拉取：为空槽填常见默认传感器（找不到就留空，用户手动指派）
bool MainWindowSensorPage::applyDefaultSlotsIfNeeded() {
    if (m_defaultsApplied) return false;
    m_defaultsApplied = true;
    bool changed = false;
    const QStringList slotIds = {QStringLiteral("cpu"), QStringLiteral("gpu"),
                                 QStringLiteral("ram"), QStringLiteral("disk")};
    for (const QString& slot : slotIds) {
        if (!m_slotsCfg.value(slot).sensorId.isEmpty()) continue;
        QString defId;
        if (slot == QStringLiteral("cpu")) {
            SensorInfo s = findSensor(QStringLiteral("/intelcpu/0/load/0"));
            if (s.id.isEmpty()) s = findFirstByPattern({QStringLiteral("cpu"), QStringLiteral("load")});
            defId = s.id;
        } else if (slot == QStringLiteral("gpu")) {
            SensorInfo s = findSensor(QStringLiteral("/gpu-nvidia/0/load/0"));
            if (s.id.isEmpty()) s = findFirstByPattern({QStringLiteral("gpu"), QStringLiteral("load")});
            defId = s.id;
        } else if (slot == QStringLiteral("ram")) {
            SensorInfo s = findSensor(QStringLiteral("/ram/load/0"));
            if (s.id.isEmpty()) s = findFirstByPattern({QStringLiteral("ram"), QStringLiteral("load")});
            defId = s.id;
        } else {   // disk：尽力而为
            SensorInfo s = findFirstByPattern({QStringLiteral("storage"), QStringLiteral("load")});
            if (s.id.isEmpty()) s = findFirstByPattern({QStringLiteral("storage"), QStringLiteral("used")});
            defId = s.id;
        }
        if (defId.isEmpty()) continue;
        const SensorInfo si = findSensor(defId);
        assignSensor(slot, si);
        changed = true;
    }
    if (changed) saveConfig();
    return changed;
}

// ---------------------------------------------------------------
// 槽位数据刷新
// ---------------------------------------------------------------
void MainWindowSensorPage::refreshAllSlots() {
    refreshSlot(QStringLiteral("cpu"));
    refreshSlot(QStringLiteral("gpu"));
    refreshSlot(QStringLiteral("ram"));
    refreshSlot(QStringLiteral("disk"));
}

void MainWindowSensorPage::refreshSlot(const QString& slot) {
    const SlotCfg cfg = m_slotsCfg.value(slot);
    SensorPanelPreview::SlotData d;
    d.id = slot;
    // 标题：已指派显示传感器名（按槽位宽度截断，与板端 SP_NAME_MAX_* 一致），未指派显示默认槽名
    if (cfg.sensorId.isEmpty()) {
        d.title = slotTitle(slot);
    } else {
        QString n = cfg.sensorName.simplified();
        if (n.isEmpty()) n = slotTitle(slot);
        const int maxC = (slot == QStringLiteral("cpu")) ? 15 : 12;
        if (n.size() > maxC) n = n.left(maxC);
        d.title = n;
    }
    d.minV = cfg.minV;
    d.maxV = cfg.maxV;
    d.valueText = QStringLiteral("--");
    d.subText = QStringLiteral("--");

    if (!cfg.sensorId.isEmpty()) {
        const SensorInfo si = findSensor(cfg.sensorId);
        if (!si.id.isEmpty()) {
            d.valid = true;
            d.value = si.valueNum;
            d.valueText = formatValue(si.valueNum, si.unit);
            d.subText = deriveSubText(slot, cfg);
        }
    }

    // 静态快照：显示内容没变 → 不更新预览、不追加折线历史（拿到一次数据后静态保持）
    const SensorPanelPreview::SlotData prev = m_preview->slotData(slot);
    if (prev.title == d.title && prev.valueText == d.valueText && prev.subText == d.subText
        && prev.valid == d.valid && prev.minV == d.minV && prev.maxV == d.maxV
        && qFuzzyCompare(prev.value, d.value)) {
        return;
    }

    QVector<double>& h = m_history[slot];
    if (d.valid) {
        h.append(d.value);
        if (h.size() > 240) h.remove(0, h.size() - 240);
    } else if (h.isEmpty()) {
        h.append(d.minV);   // 占位：让折线有底
    }
    d.history = h;
    m_preview->setSlotData(d);
}

// 自动派生附加信息行（按 LHM 常见 ID 模式，找不到显示 --，差不多即可）
QString MainWindowSensorPage::deriveSubText(const QString& slot, const SlotCfg& cfg) const {
    if (slot == QStringLiteral("cpu")) {
        SensorInfo clock = findSensor(QStringLiteral("/intelcpu/0/clock/0"));
        if (clock.id.isEmpty()) clock = findFirstByPattern({QStringLiteral("clock")});
        SensorInfo temp = findSensor(QStringLiteral("/intelcpu/0/temperature/0"));
        if (temp.id.isEmpty()) temp = findFirstByPattern({QStringLiteral("temperature")});

        QString g;
        if (!clock.id.isEmpty()) {
            if (clock.unit.contains(QStringLiteral("MHz"), Qt::CaseInsensitive))
                g = QStringLiteral("%1 GHz").arg(clock.valueNum / 1000.0, 0, 'f', 1);
            else if (clock.unit.contains(QStringLiteral("GHz"), Qt::CaseInsensitive))
                g = QStringLiteral("%1 GHz").arg(clock.valueNum, 0, 'f', 1);
            else
                g = QStringLiteral("%1").arg(formatValue(clock.valueNum, clock.unit));
        } else {
            g = QStringLiteral("--");
        }
        QString c;
        if (!temp.id.isEmpty()) c = QStringLiteral("%1°C").arg(temp.valueNum, 0, 'f', 0);
        else c = QStringLiteral("--");
        return g + QStringLiteral(" · ") + c;
    }
    if (slot == QStringLiteral("gpu")) {
        SensorInfo power = findFirstByPattern({QStringLiteral("power")});
        if (power.id.isEmpty()) return QStringLiteral("--");
        if (power.unit.contains(QStringLiteral("mW"), Qt::CaseInsensitive))
            return QStringLiteral("%1 W").arg(power.valueNum / 1000.0, 0, 'f', 1);
        if (power.unit.contains(QStringLiteral("W")))
            return QStringLiteral("%1 W").arg(power.valueNum, 0, 'f', 1);
        return formatValue(power.valueNum, power.unit);
    }
    if (slot == QStringLiteral("ram")) {
        SensorInfo used = findFirstByPattern({QStringLiteral("ram"), QStringLiteral("used")});
        SensorInfo avail = findFirstByPattern({QStringLiteral("ram"), QStringLiteral("available")});
        if (used.id.isEmpty() || avail.id.isEmpty()) return QStringLiteral("--");
        const double u = toGB(used), t = u + toGB(avail);
        return QStringLiteral("%1/%2GB").arg(u, 0, 'f', 1).arg(t, 0, 'f', 0);
    }
    if (slot == QStringLiteral("disk")) {
        SensorInfo used = findFirstByPattern({QStringLiteral("storage"), QStringLiteral("used")});
        SensorInfo free = findFirstByPattern({QStringLiteral("storage"), QStringLiteral("free")});
        if (used.id.isEmpty()) return QStringLiteral("--");
        const double u = toGB(used);
        const double t = u + (free.id.isEmpty() ? 0.0 : toGB(free));
        return QStringLiteral("%1/%2GB").arg(u, 0, 'f', 0).arg(t, 0, 'f', 0);
    }
    return QStringLiteral("--");
}

void MainWindowSensorPage::updateBottomBar() {
    // 右下角 WIFI 状态以板端是否有有效 IP 为准（未联网时 local_ip 为 0.0.0.0）
    const QString ip = (m_client->isConnected() && m_lastStatus.valid) ? m_lastStatus.localIp : QString();
    const bool wifi = !ip.isEmpty() && ip != QStringLiteral("0.0.0.0");
    m_preview->setStatusBar(wifi ? ip : QStringLiteral("--"), wifi);
}

// ---------------------------------------------------------------
// 指派 / 列表
// ---------------------------------------------------------------
void MainWindowSensorPage::assignSensor(const QString& slot, const SensorInfo& si) {
    SlotCfg cfg;
    cfg.sensorId = si.id;
    cfg.sensorName = si.text.trimmed();
    cfg.unit = si.unit;
    fillSlotDefaults(cfg, si);
    m_slotsCfg.insert(slot, cfg);
    m_history[slot].clear();
}

void MainWindowSensorPage::clearSlot(const QString& slot) {
    m_slotsCfg[slot] = SlotCfg();   // 重置为默认量程、无指派
    m_history[slot].clear();
    refreshSlot(slot);
    saveConfig();
    rebuildList();
}

void MainWindowSensorPage::fillSlotDefaults(SlotCfg& cfg, const SensorInfo& si) const {
    // 显示名清洗 + 截断（与板端规则一致）
    QString clean;
    for (const QChar& c : cfg.sensorName) {
        const ushort u = c.unicode();
        clean += (u < 0x20 || u == '"' || u == ',' || u == '{' || u == '}') ? QChar(' ') : c;
    }
    cfg.sensorName = clean.simplified();
    if (cfg.sensorName.size() > 19) cfg.sensorName = cfg.sensorName.left(19);

    cfg.unit = si.unit;
    if (cfg.unit.size() > 3) cfg.unit = cfg.unit.left(3);

    cfg.minV = 0;
    if (cfg.unit == QStringLiteral("%")) {
        cfg.maxV = 100;
    } else if (cfg.unit.contains(QStringLiteral("C")) || cfg.unit.contains(QStringLiteral("F"))) {
        cfg.maxV = 105;   // 温度
    } else {
        cfg.maxV = 100;
        if (!si.maxValue.isEmpty()) {   // 其它：参考 LHM Max 字段
            bool ok = false;
            const double mv = parseNumber(si.maxValue, ok);
            if (ok && mv > 0 && mv <= 100000) cfg.maxV = mv;
        }
    }
}

void MainWindowSensorPage::rebuildList() {
    m_sensorList->clear();
    m_idToItem.clear();
    for (const SensorInfo& si : m_allSensors) {
        QString text = si.text;
        if (!si.value.isEmpty()) text += QStringLiteral("   ") + si.value;
        QListWidgetItem* it = new QListWidgetItem(text, m_sensorList);
        it->setData(Qt::UserRole, si.id);
        it->setToolTip(si.id);
        m_idToItem.insert(si.id, it);
        // 已指派标记
        for (auto sit = m_slotsCfg.constBegin(); sit != m_slotsCfg.constEnd(); ++sit) {
            if (sit.value().sensorId == si.id) {
                it->setIcon(slotBulletIcon(sit.key()));
                it->setToolTip(QStringLiteral("%1\n已指派到 %2").arg(si.id, slotTitle(sit.key())));
                break;
            }
        }
    }
    onFilterChanged(m_filterEdit->text());
}

void MainWindowSensorPage::updateItemMark(const QString& sensorId) {
    QListWidgetItem* it = m_idToItem.value(sensorId);
    if (!it) return;
    for (auto sit = m_slotsCfg.constBegin(); sit != m_slotsCfg.constEnd(); ++sit) {
        if (sit.value().sensorId == sensorId) {
            it->setIcon(slotBulletIcon(sit.key()));
            it->setToolTip(QStringLiteral("%1\n已指派到 %2").arg(sensorId, slotTitle(sit.key())));
            return;
        }
    }
    it->setIcon(QIcon());
}

QList<SensorRowItem> MainWindowSensorPage::currentRows() const {
    QList<SensorRowItem> rows;
    const QStringList slotIds = {QStringLiteral("cpu"), QStringLiteral("gpu"),
                                 QStringLiteral("ram"), QStringLiteral("disk")};
    for (const QString& slot : slotIds) {
        const SlotCfg cfg = m_slotsCfg.value(slot);
        if (cfg.sensorId.isEmpty()) continue;
        const SensorInfo si = findSensor(cfg.sensorId);
        if (si.id.isEmpty()) continue;      // 传感器暂不可用：不推送，板端该槽显示 --
        SensorRowItem r;
        r.key = slot;                       // 槽位键：板端按此定位，缺槽位不错位
        r.name = cfg.sensorName;
        r.value = si.valueNum;
        // 配置重载后 cfg.unit 可能为空，回退到 LHM 实时单位
        r.unit = cfg.unit.isEmpty() ? si.unit : cfg.unit;
        r.minV = cfg.minV;
        r.maxV = cfg.maxV;
        // 附加信息行（CPU 槽显示在数值下方，右侧槽显示在数值后）
        QString sub = deriveSubText(slot, cfg);
        // 板端极简 JSON 解析的防御性清洗：去掉会破坏 items 数组/字符串边界的字符
        for (QChar& ch : sub) {
            const ushort u = ch.unicode();
            if (u == '"' || u == '{' || u == '}' || u == '[' || u == ']') ch = QLatin1Char(' ');
        }
        r.sub = sub.simplified();
        rows.append(r);
    }
    return rows;
}

QString MainWindowSensorPage::formatValue(double v, const QString& unit) const {
    QString num = (v == static_cast<double>(qint64(v)))
                      ? QString::number(static_cast<qint64>(v))
                      : QString::number(v, 'f', 1);
    if (unit == QStringLiteral("%")) return num + QStringLiteral("%");
    return unit.isEmpty() ? num : num + QStringLiteral(" ") + unit;
}

QString MainWindowSensorPage::slotTitle(const QString& slot) {
    if (slot == QStringLiteral("cpu"))  return QStringLiteral("CPU LOAD");
    if (slot == QStringLiteral("gpu"))  return QStringLiteral("GPU");
    if (slot == QStringLiteral("ram"))  return QStringLiteral("RAM");
    if (slot == QStringLiteral("disk")) return QStringLiteral("DISK");
    return slot;
}

// ---------------------------------------------------------------
// 查找 / 状态
// ---------------------------------------------------------------
SensorInfo MainWindowSensorPage::findSensor(const QString& id) const {
    for (const SensorInfo& si : m_allSensors)
        if (si.id == id) return si;
    return SensorInfo();
}

SensorInfo MainWindowSensorPage::findFirstByPattern(const QStringList& subs) const {
    for (const SensorInfo& si : m_allSensors) {
        bool all = true;
        for (const QString& sub : subs)
            if (!si.id.contains(sub, Qt::CaseInsensitive)) { all = false; break; }
        if (all) return si;
    }
    return SensorInfo();
}

void MainWindowSensorPage::updatePushEnabled() {
    m_applyBtn->setEnabled(!m_pushing && m_client->isConnected());
}

void MainWindowSensorPage::setPushing(bool pushing) {
    m_pushing = pushing;
    m_applyBtn->setEnabled(!pushing && m_client->isConnected());
    m_stopBtn->setEnabled(pushing);
}

// 需求1：板端处于传感器模式且 LHM 数据就绪 → 自动开始推流（本次连接后触发一次）。
// 数据未就绪（LHM 还没拉到/还没指派）则保持待推，onFetchReady 拉完数据后重试。
void MainWindowSensorPage::tryAutoPush() {
    if (!m_autoPushPending) return;                       // 非本次连接的自动推流场景
    if (m_pushing || m_awaitingModeAck) return;           // 已在推送 / 等待板子 ack
    if (!m_client->isConnected()) return;
    if (m_lastStatus.mode != QStringLiteral("sensor")) return;  // 板端当前不是传感器模式
    if (currentRows().isEmpty()) return;                  // 还没指派任何传感器（等 LHM 数据）
    m_autoPushPending = false;                            // 条件齐备：触发一次自动推流
    onApplyPush();
}

// 切到本页自动推流：QTabWidget 换页到本页时触发（用户切到“传感器面板”页）。
// 已连接板子且有指派数据 → 直接自动开始推送（onApplyPush 内部会发 set_mode sensor 切换并周期推送）。
// 数据未就绪（LHM 还没拉到/还没指派）则保持待推，onFetchReady 拉完数据后自动补触发。
void MainWindowSensorPage::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    m_autoPushOnPageShow = true;
    maybeAutoPushOnPageShow();
}

void MainWindowSensorPage::maybeAutoPushOnPageShow() {
    if (!m_autoPushOnPageShow) return;                    // 非切页自动推流场景
    if (m_pushing || m_awaitingModeAck) return;           // 已在推送 / 等待板子 ack
    if (!m_client->isConnected()) {                       // 未连接板子：放弃本次自动推（连接后走 onClientConnected 逻辑）
        m_autoPushOnPageShow = false;
        return;
    }
    if (currentRows().isEmpty()) return;                  // 还没指派任何传感器（等 LHM 数据）
    m_autoPushOnPageShow = false;                         // 条件齐备：自动开始推流一次
    onApplyPush();
}

void MainWindowSensorPage::setLhmState(bool ok) {
    m_lhmDot->setStyleSheet(ok
        ? QStringLiteral("background:#2ecc71;border-radius:7px;")
        : QStringLiteral("background:#e74c3c;border-radius:7px;"));
    m_lhmState->setText(ok ? QStringLiteral("LHM 已连接") : QStringLiteral("LHM 连接失败"));
}

void MainWindowSensorPage::updateStatus(const QString& text, const QString& color) {
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(color.isEmpty() ? QString()
                                                 : QStringLiteral("color:%1;").arg(color));
    emit logRequested(QStringLiteral("[传感器] %1").arg(text));
}
