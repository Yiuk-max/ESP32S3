// ClockManager.h — 联网校时 + 时间屏幕
// 按优先级连接热点/家庭 Wi-Fi，成功后 NTP 校时；
// 全部失败则时间屏幕模式不启用（enabled() 返回 false）。
#pragma once

#include <Arduino.h>

class ClockManager {
public:
  bool begin();                  // 连网 + NTP 校时，成功返回 true
  bool enabled() const { return _enabled; }
  void draw();                   // 画日期+时间（白字横排）
  void poll();                   // 周期检查 Wi-Fi 掉线/恢复 + 定时重新校时（主循环调用）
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

  bool _enabled = false;
  VisibleAP _visible[16];
  uint8_t   _visibleCount = 0;

  // 增量重绘缓存：记录上次画的内容，内容没变就完全不重绘（不闪屏）
  bool _footerDrawn = false;         // 底部小字是否画过（只画一次）
  bool _ipShown = false;             // 是否正在显示 IP 小字（状态变化时才重绘）
  char _lastDate[20] = {0};          // 上次画的日期字符串
  char _lastTime[12] = {0};          // 上次画的时间字符串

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
