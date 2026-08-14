// SensorPanelPreview.h — 板端传感器面板的实时预览（WYSIWYG）
// 自绘控件：按板子屏幕 320x172 的逻辑画布渲染，等比缩放居中显示。
// 默认布局（与板端 M1 固件保持一致）：
//   ┌──────────────────────────────────────────┐
//   │ 顶部状态栏                                 │
//   ├──────────┬───────────────────────────────┤
//   │ CPU LOAD │ GPU     77%  2.1W             │
//   │   65%    │ ▓▓▓▓▓▓▓▓░░░░░░░ + 小趋势线     │
//   │ 3.9GHz·62│ RAM     50%  16.1/32GB        │
//   │ 折线图    │ ▓▓▓▓▓▓░░░░░░░░░ + 小趋势线     │
//   │          │ DISK    41%  238/512GB        │
//   │          │ ▓▓▓▓▓▓░░░░░░░░░ + 小趋势线     │
//   ├──────────────────────────────────────────┤
//   │       192.168.1.100        WIFI 绿       │
//   └──────────────────────────────────────────┘
// 四个内容槽（cpu/gpu/ram/disk）可点击选中，发出 slotClicked 供页面指派传感器。
#pragma once

#include <QWidget>
#include <QMap>
#include <QString>
#include <QVector>
#include <QColor>

class QPainter;
class QMouseEvent;
class QResizeEvent;
class QPaintEvent;

class SensorPanelPreview : public QWidget {
    Q_OBJECT
public:
    // 一个内容槽的当前显示数据
    struct SlotData {
        QString id;            // "cpu" / "gpu" / "ram" / "disk"
        QString title;         // "CPU LOAD" / "GPU" ...
        double  value = 0;     // 当前数值（进度条/折线用）
        double  minV = 0;      // 量程下限
        double  maxV = 100;    // 量程上限
        QString valueText;     // 大字显示文本，如 "65%"
        QString subText;       // 附加信息行，如 "3.9 GHz · 62°C"
        QVector<double> history; // 历史（折线图），最新在末尾
        bool valid = false;    // 是否已指派并取到值
    };

    explicit SensorPanelPreview(QWidget* parent = nullptr);

    void setSlotData(const SlotData& d);                 // 更新一个槽（显示内容没变则不重绘）
    SlotData slotData(const QString& id) const;          // 读取当前槽数据（静态快照去重用）
    void setStatusBar(const QString& ip, bool wifiConnected);  // 底栏 IP + WIFI 连接状态（没变不重绘）
    void setSelectedSlot(const QString& id);             // 高亮选中的槽（空 = 取消，没变不重绘）

signals:
    void slotClicked(const QString& id);                 // 点中某个槽

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;

private:
    static QRectF slotRect(const QString& id);           // 320x172 逻辑坐标
    double scale() const;                                // 缩放系数
    QRectF canvasRect() const;                           // 居中后的画布区域
    void drawTopBar(QPainter&);
    void drawBottomBar(QPainter&);
    void drawCpuSlot(QPainter&, const SlotData&);
    void drawRightSlot(QPainter&, const SlotData&, const QRectF& rect);
    void drawSlotHighlight(QPainter&, const QString& id);
    void drawProgressBar(QPainter&, const QRectF& bar, double ratio, const QColor& color);
    void drawSparkline(QPainter&, const QRectF& r, const QVector<double>& hist,
                       double minV, double maxV, const QColor& color);

    QMap<QString, SlotData> m_slots;   // 固定四键 cpu/gpu/ram/disk
    QString m_selected;                // 当前选中槽
    QString m_ip = QStringLiteral("--");
    bool    m_wifi = false;            // WIFI 是否已联网（底栏右下角）

    // ---- 配色（与板端 M1 固件 RGB565 对应，写固件时照抄） ----
    static const QColor COLOR_BG;         // 背景 0x0000
    static const QColor COLOR_BAR_BG;     // 进度条底
    static const QColor COLOR_LINE;       // 分隔线
    static const QColor COLOR_TEXT;       // 主文字
    static const QColor COLOR_DIM;        // 次要文字
    static const QColor COLOR_ACCENT;     // 强调色（标题/进度条/折线）
    static const QColor COLOR_GREEN;      // WIFI 淡绿
};
