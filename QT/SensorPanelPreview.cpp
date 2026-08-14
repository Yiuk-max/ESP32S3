// SensorPanelPreview.cpp — 板端传感器面板预览绘制实现
#include "SensorPanelPreview.h"

#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QFont>
#include <QPen>
#include <QBrush>
#include <QtGlobal>

// 配色（RGB565 对应值已标注，板端写死即可对上）
const QColor SensorPanelPreview::COLOR_BG(0x0a, 0x0a, 0x0c);       // 0x0000
const QColor SensorPanelPreview::COLOR_BAR_BG(0x1e, 0x1e, 0x26);   // 0x2108
const QColor SensorPanelPreview::COLOR_LINE(0x26, 0x26, 0x2e);     // 0x294A
const QColor SensorPanelPreview::COLOR_TEXT(0xd8, 0xd8, 0xe0);     // 0xFFFF
const QColor SensorPanelPreview::COLOR_DIM(0x6a, 0x6a, 0x72);      // 0x7BEF
const QColor SensorPanelPreview::COLOR_ACCENT(0x3e, 0xc6, 0xe0);   // 0x07FF 青
const QColor SensorPanelPreview::COLOR_GREEN(0x7d, 0xe3, 0x6c);    // 0x7FE0 淡绿

// 逻辑画布 = 板子屏幕 320x172
static constexpr double LOGICAL_W = 320.0;
static constexpr double LOGICAL_H = 172.0;

SensorPanelPreview::SensorPanelPreview(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(320, 172);           // 至少 1:1 可见
    setMouseTracking(true);             // 悬停改手型
    setCursor(Qt::ArrowCursor);
}

// ---------------------------------------------------------------
// 缩放 / 坐标换算
// ---------------------------------------------------------------
double SensorPanelPreview::scale() const {
    const double s = qMin(width() / LOGICAL_W, height() / LOGICAL_H);
    return s > 0.01 ? s : 1.0;
}

QRectF SensorPanelPreview::canvasRect() const {
    const double s = scale();
    const double w = LOGICAL_W * s;
    const double h = LOGICAL_H * s;
    return QRectF((width() - w) / 2.0, (height() - h) / 2.0, w, h);
}

// 槽位逻辑坐标（320x172 空间）
QRectF SensorPanelPreview::slotRect(const QString& id) {
    if (id == QStringLiteral("cpu"))  return QRectF(0, 16, 106, 142);
    if (id == QStringLiteral("gpu"))  return QRectF(108, 20, 212, 32);
    if (id == QStringLiteral("ram"))  return QRectF(108, 71, 212, 32);
    if (id == QStringLiteral("disk")) return QRectF(108, 122, 212, 32);
    return QRectF();
}

// ---------------------------------------------------------------
// 对外接口
// ---------------------------------------------------------------
void SensorPanelPreview::setSlotData(const SlotData& d) {
    if (d.id.isEmpty()) return;
    // 静态快照：显示内容没变 → 不重绘（数据静止时预览完全不动，零开销）
    const SlotData prev = m_slots.value(d.id);
    const bool same = prev.title == d.title
        && prev.valueText == d.valueText
        && prev.subText == d.subText
        && prev.valid == d.valid
        && prev.minV == d.minV
        && prev.maxV == d.maxV
        && qFuzzyCompare(prev.value, d.value);
    m_slots.insert(d.id, d);          // 缓存最新（含 history，下次变化时用）
    if (!same) update();
}

SensorPanelPreview::SlotData SensorPanelPreview::slotData(const QString& id) const {
    return m_slots.value(id);
}

void SensorPanelPreview::setStatusBar(const QString& ip, bool wifiConnected) {
    if (m_ip == ip && m_wifi == wifiConnected) return;   // 没变不重绘
    m_ip = ip;
    m_wifi = wifiConnected;
    update();
}

void SensorPanelPreview::setSelectedSlot(const QString& id) {
    if (m_selected == id) return;                        // 没变不重绘
    m_selected = id;
    update();
}

// ---------------------------------------------------------------
// 鼠标交互
// ---------------------------------------------------------------
void SensorPanelPreview::mousePressEvent(QMouseEvent* e) {
    const QRectF cr = canvasRect();
    const double s = scale();
    if (s > 0.01) {
        const QPointF lp = (e->pos() - cr.topLeft()) / s;
        static const QStringList ids = {QStringLiteral("cpu"), QStringLiteral("gpu"),
                                        QStringLiteral("ram"), QStringLiteral("disk")};
        for (const QString& id : ids) {
            if (slotRect(id).contains(lp)) {
                emit slotClicked(id);
                break;
            }
        }
    }
    QWidget::mousePressEvent(e);
}

void SensorPanelPreview::mouseMoveEvent(QMouseEvent* e) {
    const QRectF cr = canvasRect();
    const double s = scale();
    bool over = false;
    if (s > 0.01) {
        const QPointF lp = (e->pos() - cr.topLeft()) / s;
        static const QStringList ids = {QStringLiteral("cpu"), QStringLiteral("gpu"),
                                        QStringLiteral("ram"), QStringLiteral("disk")};
        for (const QString& id : ids) {
            if (slotRect(id).contains(lp)) { over = true; break; }
        }
    }
    setCursor(over ? Qt::PointingHandCursor : Qt::ArrowCursor);
    QWidget::mouseMoveEvent(e);
}

// ---------------------------------------------------------------
// 绘制
// ---------------------------------------------------------------
void SensorPanelPreview::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(0x00, 0x00, 0x00));

    const double s = scale();
    const QRectF cr = canvasRect();
    if (s <= 0.01) return;

    p.save();
    p.translate(cr.topLeft());
    p.scale(s, s);
    p.setRenderHint(QPainter::Antialiasing, true);

    // 屏幕底色 + 边框
    p.fillRect(QRectF(0, 0, LOGICAL_W, LOGICAL_H), COLOR_BG);
    p.setPen(QPen(QColor(0x33, 0x33, 0x3a), 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(0.5, 0.5, LOGICAL_W - 1, LOGICAL_H - 1));

    drawTopBar(p);

    // 左/右分隔细竖线
    p.fillRect(QRectF(106, 16, 1, 142), COLOR_LINE);

    drawSlotHighlight(p, QStringLiteral("cpu"));
    drawSlotHighlight(p, QStringLiteral("gpu"));
    drawSlotHighlight(p, QStringLiteral("ram"));
    drawSlotHighlight(p, QStringLiteral("disk"));

    drawCpuSlot(p, m_slots.value(QStringLiteral("cpu")));
    drawRightSlot(p, m_slots.value(QStringLiteral("gpu")),  slotRect(QStringLiteral("gpu")));
    drawRightSlot(p, m_slots.value(QStringLiteral("ram")),  slotRect(QStringLiteral("ram")));
    drawRightSlot(p, m_slots.value(QStringLiteral("disk")), slotRect(QStringLiteral("disk")));

    drawBottomBar(p);
    p.restore();
}

static void setPainterFont(QPainter& p, int pixelSize, bool bold = false) {
    QFont f = p.font();
    f.setPixelSize(pixelSize);
    f.setBold(bold);
    p.setFont(f);
}

void SensorPanelPreview::drawTopBar(QPainter& p) {
    p.fillRect(QRectF(0, 0, LOGICAL_W, 16), QColor(0x10, 0x10, 0x14));
    p.fillRect(QRectF(0, 15, LOGICAL_W, 1), COLOR_LINE);
    setPainterFont(p, 8);
    p.setPen(COLOR_DIM);
    p.drawText(QRectF(6, 2, 200, 11), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("ESP32 SENSOR PANEL"));
}

void SensorPanelPreview::drawBottomBar(QPainter& p) {
    p.fillRect(QRectF(0, 157, LOGICAL_W, 15), QColor(0x0a, 0x0a, 0x0c));
    p.fillRect(QRectF(0, 157, LOGICAL_W, 1), COLOR_LINE);
    setPainterFont(p, 8);
    // IP 居中
    p.setPen(COLOR_DIM);
    p.drawText(QRectF(110, 159, 100, 11), Qt::AlignCenter,
               m_ip);
    // 右：WIFI 连接状态（已联网时淡绿）
    setPainterFont(p, 8, true);
    p.setPen(m_wifi ? COLOR_GREEN : QColor(0x4a, 0x4a, 0x52));
    p.drawText(QRectF(LOGICAL_W - 130, 159, 124, 11), Qt::AlignRight | Qt::AlignVCenter,
               m_wifi ? QStringLiteral("WIFI CONNECTED") : QStringLiteral("WIFI DISCONNECTED"));
}

void SensorPanelPreview::drawSlotHighlight(QPainter& p, const QString& id) {
    if (m_selected != id) return;
    const QRectF r = slotRect(id);
    p.setPen(QPen(COLOR_ACCENT, 1.0));
    p.setBrush(QColor(62, 198, 224, 22));
    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
}

// CPU 大面板：标题 / 大字 / 信息行 / 底部折线
void SensorPanelPreview::drawCpuSlot(QPainter& p, const SlotData& d) {
    const QRectF r = slotRect(QStringLiteral("cpu"));

    // 标题（已指派时显示传感器名，否则默认 CPU LOAD）
    setPainterFont(p, 9, true);
    p.setPen(COLOR_ACCENT);
    p.drawText(QRectF(r.left() + 6, 20, 94, 11), Qt::AlignLeft | Qt::AlignVCenter,
               d.title);

    // 大字数值
    setPainterFont(p, 32, true);
    p.setPen(COLOR_TEXT);
    p.drawText(QRectF(r.left(), 28, 106, 62), Qt::AlignCenter, d.valueText);

    // 信息行
    setPainterFont(p, 8);
    p.setPen(d.valid ? COLOR_DIM : COLOR_DIM);
    p.drawText(QRectF(r.left(), 92, 106, 13), Qt::AlignCenter, d.subText);

    // 底部折线
    drawSparkline(p, QRectF(6, 112, 94, 38), d.history, d.minV, d.maxV, COLOR_ACCENT);
}

// 右侧三块：名称/数值 一行 + 进度条(末端小趋势线) 一行
void SensorPanelPreview::drawRightSlot(QPainter& p, const SlotData& d, const QRectF& r) {
    // 第一行：名称在左，数值+附加信息在右
    setPainterFont(p, 10, true);
    p.setPen(COLOR_TEXT);
    p.drawText(QRectF(r.left(), r.top(), r.width() * 0.4, 15), Qt::AlignLeft | Qt::AlignVCenter,
               d.title);

    setPainterFont(p, 10);
    p.setPen(COLOR_TEXT);
    p.drawText(QRectF(r.left() + r.width() * 0.4, r.top(), r.width() * 0.6, 15),
               Qt::AlignRight | Qt::AlignVCenter,
               d.valid ? (d.valueText + QStringLiteral("   ") + d.subText) : QStringLiteral("--"));

    // 第二行：进度条 + 末端小趋势线
    const double ratio = d.valid && d.maxV > d.minV
                             ? (d.value - d.minV) / (d.maxV - d.minV)
                             : 0.0;
    const QRectF bar(r.left(), r.top() + 19, r.width() - 48, 3);
    drawProgressBar(p, bar, ratio, COLOR_ACCENT);
    drawSparkline(p, QRectF(r.right() - 42, r.top() + 14, 42, 12),
                  d.history, d.minV, d.maxV, COLOR_ACCENT);
}

void SensorPanelPreview::drawProgressBar(QPainter& p, const QRectF& bar, double ratio, const QColor& color) {
    p.fillRect(bar, COLOR_BAR_BG);
    if (ratio > 0.0) {
        QRectF fill = bar;
        fill.setWidth(bar.width() * qBound(0.0, ratio, 1.0));
        p.fillRect(fill, color);
    }
}

void SensorPanelPreview::drawSparkline(QPainter& p, const QRectF& r, const QVector<double>& hist,
                                       double minV, double maxV, const QColor& color) {
    p.fillRect(r, QColor(0x14, 0x14, 0x18));
    if (hist.size() < 2) return;
    const double lo = qMin(minV, maxV);
    const double hi = qMax(minV, maxV);
    const double span = (hi - lo) > 0.0001 ? (hi - lo) : 1.0;
    const int n = hist.size();
    QPainterPath path;
    for (int i = 0; i < n; ++i) {
        const double v = qBound(lo, hist[i], hi);
        const double x = r.left() + r.width() * i / (n - 1);
        const double y = r.bottom() - (v - lo) / span * r.height();
        if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
    }
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(color, 1.0));
    p.drawPath(path);
}
