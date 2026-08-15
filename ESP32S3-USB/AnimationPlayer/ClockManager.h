// ClockManager.h — 联网校时 + 时间屏幕 + 配网(AP)流程
// 网络配置从 /wifi_config.json 读取（见 NetworkConfig，最多 3 个）：
//   - 无配置 → needsProvisioning()=true（主程序自动开热点配网）
//   - 配置了但全部连不上 → 同样进入配网模式（防止设备失联）
// 配网模式：开热点 AP_SSID（开放网络，无密码），LCD 显示热点信息；
//   上位机新增网络成功后自动退出热点、连接新网络；
//   无人连接配网超过 AP_PROVISION_TIMEOUT_MS → 深睡关机（定时唤醒再试）。
#pragma once

#include <Arduino.h>

class ClockManager {
public:
  bool begin();                  // 连网 + NTP 校时，成功返回 true；无网络/连不上 → 返回 false
  bool enabled() const { return _enabled; }
  bool needsProvisioning() const { return _needsProvisioning; }  // 需要配网（无配置/全部连不上）
  bool isApMode() const { return _apMode; }                      // 当前是否处于配网热点模式
  bool startSoftAP();            // 开启配网热点（开放网络）并画信息屏
  void stopSoftAP();             // 关闭配网热点
  void requestApplyProvisioning();   // 上位机新增网络后调用：稍后尝试连接新网络
  void requestEnterProvisioning();   // 上位机清空网络后调用：稍后进入配网模式
  void requestReconnect();           // 上位机删除当前连接的网络后调用：以剩余配置重新连接
  void drawProvisioningScreen();     // 画配网信息屏（幂等：已画过则跳过）
  void draw();                   // 画日期+时间（白字横排）
  void poll();                   // 周期检查 Wi-Fi 掉线/恢复 + 配网状态机（主循环调用）
  void requestFullRedraw();      // 切回时间屏幕时调用：清空增量重绘缓存，下一帧整屏重画

private:
  struct VisibleAP {
    String  ssid;
    uint8_t bssid[6];
    int8_t  channel;
  };
  void _scanNetworks();                          // 扫描并记录可见网络(ch/BSSID)
  bool _connectWifi(bool quick = false);         // quick=重连用，超时缩短避免卡屏
  bool _syncTime();
  int  _findVisible(const char* ssid) const;     // 返回可见网络索引，找不到返回 -1

  void _applyProvisioning();                     // 退出热点 → 尝试连接已保存网络（成功则恢复正常模式）
  void _enterProvisioning();                     // 进入配网模式（开热点）
  void _reconnectAfterDelete();                  // 删除当前连接网络后：断开并以剩余配置重连（失败进配网模式）

  bool _enabled = false;
  bool _needsProvisioning = false;   // 需要配网（无配置/全部连不上）
  bool _apMode = false;              // 当前处于配网热点模式
  bool _apScreenDrawn = false;       // 配网信息屏是否已画（幂等）
  uint32_t _apStartAt = 0;           // 配网开始时刻（无人连接超时深睡用）
  uint32_t _applyProvAt = 0;         // 稍后尝试连接已保存网络的时刻
  uint32_t _enterProvAt = 0;         // 稍后进入配网模式的时刻
  uint32_t _reconnectAt = 0;         // 稍后以剩余配置重新连接的时刻
  VisibleAP _visible[16];
  uint8_t   _visibleCount = 0;

  // 增量重绘缓存：记录上次画的内容，内容没变就完全不重绘（不闪屏）
  bool _footerDrawn = false;         // 底部小字是否画过（只画一次）
  bool _ipShown = false;             // 是否正在显示 IP 小字（状态变化时才重绘）
  char _lastDate[20] = {0};          // 上次画的日期字符串
  char _lastStatus[48] = {0};        // 上次画的负载状态行（CPU/内存/存储/网络）——文本变化才重绘
  uint16_t _lastStatusW = 0;         // 状态行已画最宽度（擦除区用，防止文本变窄残留旧像素）
  uint32_t _lastStatusAt = 0;       // 上次重算负载时刻（每秒一次，CPU 用 1 秒稳定窗口）

  // 时间增量重绘：8 个槽位(HH:MM:SS)各自独立，只重画变化的那一位——
  // 原先整串 8 个字符一起擦+重画，每秒闪一大片；现在秒个位每秒只重画 1 位
  bool     _timeSlotsReady = false;  // 时间布局是否已测量（首次/整屏重画后重建）
  int16_t  _timeSlotsX[8] = {0};     // 每个槽位中心 x
  uint16_t _timeSlotsW[8] = {0};     // 每个槽位宽（数字=固定单元格宽，冒号=自身宽）
  char     _lastSlot[8] = {0};       // 每位上次画的字符
  int16_t  _timeY = 0;               // 时间行中心 y

  void _layoutTime(const char* time, uint8_t font, int16_t fh);   // 测量并摆放 8 个槽位（整体居中）
  void _drawTimeAll(const char* time, uint8_t font, int16_t fh);  // 首次/整屏后：整行擦一次再逐槽画
  void _drawTimeChar(int i, char ch, uint8_t font);               // 只画单个槽位（不擦）
  void _drawTimeSlot(int i, char ch, uint8_t font, int16_t fh);   // 擦掉该槽位再画新字符

  // ---- 系统负载（时钟屏日期下方一行：CPU/内存/存储/网络）----
  static uint8_t  _cpuLoadPct();          // CPU 使用率（空闲任务运行时间占比，0~100）
  static void     _formatStatus(char* buf, size_t n);   // 组装负载文本

  // ---- Wi-Fi 保活 & 定时校时 ----
  bool     _linkLost = false;       // 当前是否处于掉线状态
  bool     _warnDrawn = false;      // 掉线红点是否已画到屏幕
  uint32_t _lastPollAt = 0;         // 上次检查 Wi-Fi 状态时刻
  uint32_t _lastReconnectAt = 0;    // 上次尝试重连时刻
  uint32_t _nextSyncAt = 0;         // 下次自动校时时刻
  uint8_t  _reconnectCount = 0;     // 连续重连失败次数
};

// 全局实例（在 ClockManager.cpp 中定义）
extern ClockManager clockMgr;
