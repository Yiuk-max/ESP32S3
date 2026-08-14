// SensorPanel.h — 传感器面板（APP_SENSOR 单独模式）
//
// 渲染与上位机 SensorPanelPreview（320x172 逻辑画布）逐像素一致的布局：
//   顶栏 "ESP32 SENSOR PANEL"
//   ┌─────────────┬───────────────────────┐
//   │ CPU LOAD    │ GPU  数值+附加信息      │  ← 右侧三块：名称/数值一行 + 进度条+小折线一行
//   │  65%        │ RAM  …                 │
//   │ 3.9GHz·62°C │ DISK …                │
//   │  ~~~~折线~~~ │                       │
//   └─────────────┴───────────────────────┘
//   底栏 IP（中）/ WIFI 连接状态（右）
//
// 数据来源：上位机周期推送 sensor_batch（每个槽位按 k 键 cpu/gpu/ram/disk 更新，
// 带 v 数值、u 单位、min/max 量程、s 附加信息行）。未出现在 batch 里的槽位视为
// 上位机已取消指派，显示 "--"。
#pragma once

#include <Arduino.h>
#include "config.h"

// ---- 布局常量（与上位机预览一致）----
#define SP_TOP_H      16      // 顶栏高（其下 1px 分隔线）
#define SP_DIV_X      106     // 左右分隔竖线 x（= CPU 面板右边缘）
#define SP_CPU_W      106     // CPU 面板宽
#define SP_SLOT_X     108     // 右侧槽位左边界
#define SP_SLOT_W     212     // 右侧槽位宽（右边缘=320，内容右对齐到 320）
#define SP_SLOT_Y0    20      // 右侧第一个槽位(GPU)顶部 y
#define SP_SLOT_GAP   51      // 右侧槽位行距（RAM=71, DISK=122）
#define SP_SLOT_H     31      // 槽位内容高
#define SP_RIGHT_EDGE 320     // 右侧槽数值右对齐边界（与预览 AlignRight 一致）
#define SP_TAG_RIGHT   314     // 顶栏占位小字/底栏 USB 右对齐边界（与预览一致）
#define SP_BOTTOM_Y   157     // 底栏分隔线 y（底栏高 15）
#define SP_NAME_MAX_CPU  15      // 左 CPU 标题显示名最大字符（6px/字 ≈ 90px，不越过 x=106 分隔线）
#define SP_NAME_MAX_SIDE 12      // 右侧槽名最大字符（≈72px，给右侧数值/附加信息留位）

class SensorPanel {
public:
  void applyBatch(const String& json);   // 解析 sensor_batch，更新 4 槽数据
  void clear();                          // 清空全部槽位（显示 --）
  void draw();                           // 节流增量重绘（只重绘变化的值区域，静态部分不动）
  void requestFullRedraw();              // 切回本模式时调用：下一帧整屏重画

private:
  struct SensorRow {
    bool    valid = false;               // 是否有有效数据（false → 显示 --）
    float   value = 0;
    char    name[20] = {0};              // 显示名（上位机推 n；空则显示默认槽名 CPU LOAD/GPU/RAM/DISK）
    char    unit[4] = {0};               // 单位（UTF-8，≤3 字节，如 % / C / V / GHz）
    float   minV = 0, maxV = 100;
    char    sub[40] = {0};               // 附加信息行（UTF-8，可含 ° ·）
    float   history[SENSOR_HISTORY];     // 折线历史（滚动）
    uint16_t points = 0;
    bool    dirty = false;               // 整槽重绘：名称/单位/量程/有效态变化（清整块再全画）
    bool    valueDirty = false;          // 仅数值/进度条/折线变化：只重绘变化子区域，不闪屏
    int16_t sparkX[SENSOR_HISTORY] = {0}; // 折线上次绘制点（擦旧画新，避免整块填充闪烁）
    int16_t sparkY[SENSOR_HISTORY] = {0};
    uint16_t sparkN = 0;
  };

  SensorRow _rows[4];                    // 0=cpu 1=gpu 2=ram 3=disk
  bool      _fullRedraw = true;
  bool      _bottomDirty = true;         // 底栏需要重绘（首次/整屏重画后为 true）
  bool      _lastWifiOn = false;         // 上次底栏绘制的 WIFI 状态
  String    _lastIp;                     // 上次底栏绘制的 IP 文本

  static int   _slotIndex(const String& key);      // "cpu/gpu/ram/disk" → 0..3，未知 -1
  void  _pushHistory(SensorRow& r);
  void  _formatValue(char* out, size_t n, float v, const char* unit) const;

  void  _drawFrame();                    // 静态框架（顶栏/分隔线/底栏线，仅整屏重画时画一次）
  void  _drawCpu();                      // 左 CPU 大面板（整槽重绘）
  void  _drawCpuValue();                 // 左 CPU：只重绘大字数值/信息行/折线（值变化时）
  void  _drawRight(int i);               // 右侧 GPU/RAM/DISK 一块（整槽重绘）
  void  _drawRightValue(int i);          // 右侧一块：只重绘数值行/进度条/折线（值变化时）
  void  _drawBottomBar(bool wifiOn, const String& ip);  // 底栏（ip/wifi，参数为已缓存状态）
  void  _updateBottomBar();              // 仅当 ip/wifi 状态变化时才重绘底栏
  void  _drawSparkline(int16_t x, int16_t y, int16_t w, int16_t h, SensorRow& r, uint16_t color);
  void  _drawSmallText(int16_t x, int16_t y, const char* s, uint16_t color);       // font1 左上角逐字符（支持 °·）
  void  _drawSmallTextCentered(int16_t cx, int16_t y, const char* s, uint16_t color);
  void  _drawBigText(int16_t cx, int16_t cy, const char* s, uint16_t color);       // font2 大字水平居中
};

// 全局实例（在 SensorPanel.cpp 中定义）
extern SensorPanel sensorPanel;
