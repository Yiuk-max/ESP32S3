// ClockManager.cpp
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "ClockManager.h"
#include "config.h"
#include "LCDManager.h"
#include "TelemetryServer.h"

ClockManager clockMgr;   // 全局实例定义

// ---------------------------------------------------------------------------
// WiFi 连接失败时打印原因码（排查用：密码错 / 信号弱 / 设备满 一眼分辨）
// ---------------------------------------------------------------------------
static void wifiDisconnectCb(arduino_event_id_t event, arduino_event_info_t info) {
  uint8_t r = info.wifi_sta_disconnected.reason;
  const char* msg = "未知";
  switch (r) {
    case 201:  msg = "找不到该网络(SSID 不存在)";       break;
    case 15:   msg = "4次握手超时(最常见=密码错误)";    break;
    case 17:   msg = "MIC 校验失败(密码错误)";          break;
    case 6:
    case 202:  msg = "认证失败(密码错误/设备被拒)";     break;
    case 4:    msg = "认证次数过多(可能被 AP 拉黑)";    break;
    case 203:  msg = "关联失败(AP 拒绝/设备数满)";      break;
    case 200:  msg = "信标超时(信号太弱)";              break;
    case 2:    msg = "认证过期";                        break;
    case 205:  msg = "连接失败";                        break;
  }
  Serial.printf("[Clock] Wi-Fi 失败 reason=%d (%s)\n", r, msg);
}

// ---------------------------------------------------------------------------
// 开机扫描附近 Wi-Fi 并打印到串口（排查用：确认 ESP32 能看见哪些网络）
// ---------------------------------------------------------------------------
void ClockManager::_scanNetworks() {
  Serial.println("[Clock] 扫描附近 Wi-Fi（约2~3秒）...");
  _visibleCount = 0;

  int16_t n = WiFi.scanNetworks();
  if (n <= 0) {
    Serial.println("[Clock]   （没扫到任何网络）");
    return;
  }

  for (int16_t i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() > 0 && _visibleCount < 16) {
      VisibleAP& ap = _visible[_visibleCount++];
      ap.ssid = ssid;
      ap.channel = (int8_t)WiFi.channel(i);
      memcpy(ap.bssid, WiFi.BSSID(i), 6);
    }
    uint8_t* b = WiFi.BSSID(i);
    String enc;
    switch (WiFi.encryptionType(i)) {
      case WIFI_AUTH_OPEN:     enc = "开放"; break;
      case WIFI_AUTH_WEP:      enc = "WEP";  break;
      case WIFI_AUTH_WPA_PSK:  enc = "WPA";  break;
      case WIFI_AUTH_WPA2_PSK: enc = "WPA2"; break;
      default:                 enc = "其他"; break;
    }
    Serial.printf("[Clock]   %-22s ch=%d rssi=%ddBm [%s] mac=%02X%02X%02X%02X%02X%02X\n",
                  ssid.c_str(), WiFi.channel(i), WiFi.RSSI(i), enc.c_str(),
                  b[0], b[1], b[2], b[3], b[4], b[5]);
  }
  WiFi.scanDelete();
}

// 忽略首尾空格匹配：目标 SSID 与扫描到的网络名都去掉首尾空格再比较
// （有些热点 SSID 带了空格，如 "Yiuk "，直接精确匹配会找不到）
int ClockManager::_findVisible(const char* ssid) const {
  if (!ssid || !*ssid) return -1;
  String target(ssid);
  target.trim();
  for (uint8_t i = 0; i < _visibleCount; i++) {
    String scanSSID = _visible[i].ssid;
    scanSSID.trim();
    if (scanSSID == target) return i;
  }
  return -1;
}

// ---------------------------------------------------------------------------
// 按优先级尝试连接 Wi-Fi，任一成功即返回 true
// 改进：扫描里没有的网络直接跳过（如 5GHz/热点没开），省掉无谓等待
// ---------------------------------------------------------------------------
bool ClockManager::_connectWifi(bool quick) {
  // 纯 STA 模式：只作为客户端连接 config.h 里配置的网络
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);   // 关闭 modem 睡眠：避免漏掉探测/关联响应导致“扫描得到却连不上”
  WiFi.disconnect();
  // 掉线原因打印回调只注册一次（否则多次重连会堆积一堆回调）
  static bool eventRegistered = false;
  if (!eventRegistered) {
    WiFi.onEvent(wifiDisconnectCb, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    eventRegistered = true;
  }
  delay(100);

  // 连接顺序：WIFI_SSID_1 → WIFI_SSID_2（config.h 里已定义的才参与）
  // quick=运行中重连：用更短超时，避免长时间卡住时钟画面
  struct Cred { const char* ssid; const char* pass; uint32_t timeout; };
  Cred creds[2];
  uint8_t n = 0;
  creds[n++] = { WIFI_SSID_1, WIFI_PASS_1, quick ? (uint32_t)1500 : (uint32_t)WIFI_TIMEOUT_1 };
#ifdef WIFI_SSID_2
  creds[n++] = { WIFI_SSID_2, WIFI_PASS_2, quick ? (uint32_t)1500 : (uint32_t)WIFI_TIMEOUT_2 };
#endif

    for (uint8_t i = 0; i < n; i++) {
    const char* target = creds[i].ssid;
    const char* pass   = creds[i].pass;

        int vi = _findVisible(target);
    if (vi >= 0) {
      // 用扫描到的真实SSID（含空格等）+ 信道 + BSSID 直接关联，绕开全信道探测
      target = _visible[vi].ssid.c_str();
      Serial.printf("[Clock] 尝试连接 [%s] (ch%d, 指定BSSID)...\n",
                    target, _visible[vi].channel);
      WiFi.begin(target, pass, _visible[vi].channel, _visible[vi].bssid);
    } else {
      // 扫描里没有这个网络（热点没开/不在范围）：直接跳过，省掉全信道探测的无谓等待。
      // 因此 -YIUK- 没开时会立刻接着连手机热点 Yiuk，而不是干等超时
      Serial.printf("[Clock] 扫描不到 [%s]，跳过\n", target);
      continue;
    }

    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - t0) < creds[i].timeout) {
      delay(200);
    }
    if (WiFi.status() == WL_CONNECTED) {
      Serial.printf("[Clock] 已连接 %s, IP=%s\n",
                    target, WiFi.localIP().toString().c_str());
      return true;
    }

    // 失败后完整复位 WiFi，避免上一次失败残留影响下一次连接
    WiFi.disconnect();
    WiFi.mode(WIFI_OFF);
    delay(120);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    delay(120);
  }
  Serial.println("[Clock] 所有网络都连不上，时间屏幕暂不启用");
  return false;
}

// ---------------------------------------------------------------------------
// NTP 校时（东八区），最多等 5s
// ---------------------------------------------------------------------------
bool ClockManager::_syncTime() {
  configTime(TZ_OFFSET_SEC, 0, NTP_SERVER1, NTP_SERVER2, "pool.ntp.org");

  // 首次校时（开机时 RTC 还是 1970）：必须等到时间变成 2023 年以后才算成功
  if (time(nullptr) < 1700000000) {
    for (int i = 0; i < 25; i++) {
      delay(200);
      if (time(nullptr) > 1700000000) {   // 已同步到 2023 年后，说明校时成功
        Serial.println("[Clock] NTP 校时成功");
        return true;
      }
    }
    Serial.println("[Clock] NTP 校时失败");
    return false;
  }

  // 运行中定时/恢复校时：系统时间本来就有效（>2023），
  // 直接等 1.5s 让 NTP 响应落地、RTC 被校正即可（无需再等年份跳变）
  delay(1500);
  Serial.println("[Clock] NTP 重新校时完成");
  return true;
}

bool ClockManager::begin() {
  _enabled = false;
  _scanNetworks();         // 先扫描一次，串口可看到附近网络，方便排查
  if (!_connectWifi()) return false;
  if (!_syncTime()) return false;
  _enabled = true;
  _nextSyncAt = millis() + NTP_RESYNC_MS;   // 每 NTP_RESYNC_MS 自动重新校时一次
  Serial.println("[Clock] 时间屏幕模式已启用");
  return true;
}

// ---------------------------------------------------------------------------
// 周期保活：每 WIFI_POLL_MS 检查一次网络
//   · 掉线 → 屏幕右上角亮红点，并每隔几秒尝试重连（重连成功后自动重新校时）
//   · 在线 → 每 NTP_RESYNC_MS 自动重新校时，防止长时间漂移
// 主循环每轮调用即可（内部自己节流，不阻塞，除重连的几秒外）
// ---------------------------------------------------------------------------
void ClockManager::poll() {
  if (!_enabled) return;                    // 没联网/时间模式没启用则不检测
  uint32_t now = millis();
  if (now - _lastPollAt < WIFI_POLL_MS) return;
  _lastPollAt = now;

  // ---------- 网络在线 ----------
  if (WiFi.status() == WL_CONNECTED) {
    if (_linkLost) {                        // 刚恢复连接
      _linkLost = false;
      _reconnectCount = 0;
      if (_syncTime()) _nextSyncAt = millis() + NTP_RESYNC_MS;
      Serial.println("[Clock] Wi-Fi 已恢复，重新校时");
    } else if (now >= _nextSyncAt) {        // 定时重新校时
      _nextSyncAt = now + NTP_RESYNC_MS;    // 无论成败都顺延，避免每 2s 重试
      if (_syncTime()) {
        Serial.println("[Clock] 定时重新校时成功");
      } else {
        Serial.println("[Clock] 定时校时失败，下个周期再试");
      }
    }
    return;
  }

  // ---------- 掉线 ----------
  if (!_linkLost) {
    _linkLost = true;
    Serial.println("[Clock] ⚠ Wi-Fi 掉线！屏幕右上角亮红点，时间不再校时");
  }

  // 连续失败到上限：退避 WIFI_RETRY_BACKOFF 后再重新开始尝试
  if (_reconnectCount >= WIFI_RECONNECT_MAX) {
    if (now - _lastReconnectAt >= WIFI_RETRY_BACKOFF) {
      _reconnectCount = 0;
    }
    return;
  }
  if (now - _lastReconnectAt < WIFI_RECONNECT_GAP) return;   // 重连节流

  _lastReconnectAt = now;
  _reconnectCount++;
  _scanNetworks();   // 重连前重新扫描，拿最新信道/BSSID（手机热点重启后 MAC 会变）
  Serial.printf("[Clock] 尝试重连 Wi-Fi (%d/%d)...\n", _reconnectCount, WIFI_RECONNECT_MAX);
  if (_connectWifi(true)) {
    _linkLost = false;
    _reconnectCount = 0;
    if (_syncTime()) _nextSyncAt = millis() + NTP_RESYNC_MS;
    Serial.println("[Clock] Wi-Fi 重连成功，已重新校时");
  }
}

// ---------------------------------------------------------------------------
// 切换回时间屏幕时调用：清空增量重绘缓存，下一帧整屏重画
// （表情包画面把整屏刷过后，日期/星期/水印才能重新画回来）
// ---------------------------------------------------------------------------
void ClockManager::requestFullRedraw() {
  _footerDrawn = false;
  _lastDate[0] = '\0';
  _lastTime[0] = '\0';
  _ipShown = false;
  _warnDrawn = false;
}

// ---------------------------------------------------------------------------
// 画日期+时间：白字横排，日期一行、时间一行（竖屏 172x320 居中）
// ---------------------------------------------------------------------------
void ClockManager::draw() {
  if (!_enabled) return;

  time_t t = time(nullptr);
  struct tm tm;
  localtime_r(&t, &tm);
  if (tm.tm_year < 124) return;        // 时间未同步时不画

  // 横屏布局（比例定位，换旋转方向也不跑偏）：上=日期，中=大号七段数码时间，下=品牌小字
  int16_t h = lcd.height();

    // 首次显示：整屏清一次（清掉开机文字）；底部水印行先画上，
    // 下面会根据是否显示 IP 再整行重绘（"Yiuk"  <->  "Yiuk  <IP>"）
    if (!_footerDrawn) {
      _footerDrawn = true;
      lcd.fillScreen(FRAME_BG_RGB565);
      _lastDate[0] = '\0';
      _lastTime[0] = '\0';
      _ipShown = false;                                   // 强制下方先画一次底部行
      lcd.drawTextCentered("Yiuk", h - 12, 1, TFT_DARKGREY);
    }

  // 日期：只在年月日/星期变化时重绘（一般一天一次）
  char dateBuf[20];
  static const char* wd[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
  snprintf(dateBuf, sizeof dateBuf, "%04d-%02d-%02d  %s",
           tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, wd[tm.tm_wday]);
  if (strcmp(dateBuf, _lastDate) != 0) {
    memcpy(_lastDate, dateBuf, sizeof _lastDate);
    lcd.drawTextCentered(dateBuf, h / 5, 2, TFT_WHITE);        // 只重绘日期区域
  }

  // 时间：只在秒数变化时重绘时间区域（每秒一次，不碰整屏）
  char timeBuf[12];
  snprintf(timeBuf, sizeof timeBuf, "%02d:%02d:%02d",
           tm.tm_hour, tm.tm_min, tm.tm_sec);
  if (strcmp(timeBuf, _lastTime) != 0) {
    memcpy(_lastTime, timeBuf, sizeof _lastTime);
    lcd.drawTextCentered(timeBuf, h * 2 / 3, 1, TFT_WHITE, 7); // 只重绘时间区域
  }

    // 掉线提示：右上角小红点（只在掉线/恢复那一刻画/擦一次，不反复刷屏）
  if (_linkLost && !_warnDrawn) {
    _warnDrawn = true;
    lcd.fillCircle(lcd.width() - 10, 10, 5, TFT_RED);
  } else if (!_linkLost && _warnDrawn) {
    _warnDrawn = false;
    lcd.fillCircle(lcd.width() - 10, 10, 5, FRAME_BG_RGB565);
  }

    // 底部一行：品牌水印 Yiuk 与 IP 同一行（联网但还没连上位机时显示
  // "Yiuk  <IP>"，上位机连上后只留 "Yiuk"）。只在状态变化时整行重绘，不闪屏。
    bool showIp = (WiFi.status() == WL_CONNECTED) && !telemetry.hasClient();
  if (showIp != _ipShown) {
    _ipShown = showIp;
    // 文字以 h-12 为中心、高 8px，顶到 h-16；必须从 h-18 开始擦才能盖住顶部 2 行
    lcd.fillRect(0, h - 18, lcd.width(), 16, FRAME_BG_RGB565);   // 先擦掉整行
    String footer = "Yiuk";
    if (showIp) footer += "  " + WiFi.localIP().toString();
    lcd.drawTextCentered(footer.c_str(), h - 12, 1, TFT_DARKGREY);
  }
}
