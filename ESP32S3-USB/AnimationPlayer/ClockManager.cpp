// ClockManager.cpp
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include <freertos/FreeRTOS.h>     // uxTaskGetSystemState：CPU 负载统计
#include <freertos/task.h>

#include "ClockManager.h"
#include "config.h"
#include "LCDManager.h"
#include "TelemetryServer.h"
#include "NetworkConfig.h"
#include "WebProvisioner.h"

#include <esp_sleep.h>   // 配网超时无人连接 → 深睡关机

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
  // 纯 STA 模式：只作为客户端连接 /wifi_config.json 里配置的网络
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

  // 连接顺序 = /wifi_config.json 里的配置顺序（wifiConfigs[0] → ...）
  // quick=运行中重连：用更短超时，避免长时间卡住时钟画面
  struct Cred { const char* ssid; const char* pass; uint32_t timeout; };
  Cred creds[WIFI_CONFIG_MAX];
  uint8_t n = 0;
  for (int i = 0; i < wifiConfigCount && i < WIFI_CONFIG_MAX; i++) {
    if (wifiConfigs[i].ssid.length() == 0) continue;
    creds[n].ssid    = wifiConfigs[i].ssid.c_str();
    creds[n].pass    = wifiConfigs[i].pass.c_str();
    creds[n].timeout = quick ? (uint32_t)1500 : (uint32_t)WIFI_CONNECT_TIMEOUT;
    n++;
  }
  if (n == 0) {
    Serial.println("[Clock] 没有可用的网络配置");
    return false;
  }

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
  _needsProvisioning = false;
  _apMode = false;
  _apScreenDrawn = false;
  _applyProvAt = 0;
  _enterProvAt = 0;

  // 没有网络配置 → 不尝试连接，直接进入配网模式
  if (wifiConfigCount == 0) {
    _needsProvisioning = true;
    Serial.println("[Clock] 无网络配置，需要配网");
    return false;
  }

  _scanNetworks();         // 先扫描一次，串口可看到附近网络，方便排查
  if (!_connectWifi()) {
    _needsProvisioning = true;   // 配置了但全部连不上 → 也进配网模式（防止设备失联）
    Serial.println("[Clock] 所有网络都连不上，需要配网");
    return false;
  }
  if (!_syncTime()) {
    Serial.println("[Clock] 已联网但 NTP 校时失败（时间屏幕暂不启用）");
    return false;
  }
  _enabled = true;
  _nextSyncAt = millis() + NTP_RESYNC_MS;   // 每 NTP_RESYNC_MS 自动重新校时一次
  Serial.println("[Clock] 时间屏幕模式已启用");
  return true;
}

// ---------------------------------------------------------------------------
// 配网(AP)模式：无网络配置/全部连不上时自动开启的热点，供上位机远程配网
// ---------------------------------------------------------------------------
bool ClockManager::startSoftAP() {
  _apMode = true;
  _enabled = false;
  _needsProvisioning = false;
  _apScreenDrawn = false;
  _apStartAt = millis();

  WiFi.mode(WIFI_AP);
  delay(100);
  bool ok = WiFi.softAP(AP_SSID);          // 开放网络，无密码
  Serial.printf("[Clock] 配网热点已开启: SSID=%s IP=%s %s\n",
                AP_SSID, WiFi.softAPIP().toString().c_str(), ok ? "" : "(开启失败)");
  drawProvisioningScreen();
  webProv.begin();          // 开配网网页（手机/电脑浏览器，captive portal）
  return ok;
}

void ClockManager::stopSoftAP() {
  if (!_apMode) return;
  _apMode = false;
  _apScreenDrawn = false;
  webProv.stop();           // 关配网网页（退出热点前先停服务）
  WiFi.softAPdisconnect(true);
  delay(100);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  delay(100);
}

void ClockManager::requestApplyProvisioning() {
  _applyProvAt = millis() + 300;   // 稍等让 ack 发出后再切换网络
}

void ClockManager::requestEnterProvisioning() {
  _enterProvAt = millis() + 300;
}

void ClockManager::requestReconnect() {
  _reconnectAt = millis() + 300;   // 稍等让 ack 发出后再切换网络
}

// 画配网信息屏（幂等：已画过则跳过；整屏被清后由主循环重新调用补画）
void ClockManager::drawProvisioningScreen() {
  if (_apScreenDrawn) return;
  _apScreenDrawn = true;
  const int16_t h = lcd.height();
  lcd.fillScreen(FRAME_BG_RGB565);
  lcd.drawTextCentered("SETUP MODE", h / 4, 2, TFT_WHITE);
  lcd.drawTextCentered(("AP: " + String(AP_SSID)).c_str(), h * 2 / 5, 1, TFT_DARKGREY);
  lcd.drawTextCentered("open network, no password", h / 2, 1, TFT_DARKGREY);
  lcd.drawTextCentered("Browser: 192.168.4.1", h * 3 / 5, 1, TFT_WHITE);
  lcd.drawTextCentered("or PC app (same IP)", h * 7 / 10, 1, TFT_DARKGREY);
}

// 配网成功：退出热点，尝试连接已保存的网络；失败则重新开热点
void ClockManager::_applyProvisioning() {
  stopSoftAP();
  Serial.println("[Clock] 尝试连接已保存的网络...");
  _scanNetworks();
  if (_connectWifi(true)) {
    _needsProvisioning = false;
    _enabled = false;                    // 先关掉时间屏幕，校时成功再开
    if (_syncTime()) {
      _enabled = true;
      _nextSyncAt = millis() + NTP_RESYNC_MS;
      Serial.printf("[Clock] 配网成功: IP=%s\n", WiFi.localIP().toString().c_str());
    } else {
      Serial.println("[Clock] 已联网但校时失败（时间屏幕暂不可用）");
    }
  } else {
    Serial.println("[Clock] 新网络连不上，重新进入配网模式");
    startSoftAP();
  }
}

// 上位机清空网络配置后：进入配网模式
void ClockManager::_enterProvisioning() {
  WiFi.disconnect();
  WiFi.mode(WIFI_OFF);
  delay(120);
  startSoftAP();
}

// 上位机删除当前连接的网络后：断开并以剩余配置重新连接；
// 剩余网络也连不上 → 直接进配网模式（防止设备失联）
void ClockManager::_reconnectAfterDelete() {
  Serial.println("[Clock] 已删除当前连接的网络，正在重连剩余网络...");
  if (WiFi.status() == WL_CONNECTED) {
    WiFi.disconnect();
    WiFi.mode(WIFI_OFF);
    delay(120);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    delay(120);
  }
  _scanNetworks();
  if (_connectWifi(true)) {
    _linkLost = false;
    _reconnectCount = 0;
    if (_syncTime()) _nextSyncAt = millis() + NTP_RESYNC_MS;
  } else {
    Serial.println("[Clock] 剩余网络连不上，进入配网模式");
    startSoftAP();
  }
}

// ---------------------------------------------------------------------------
// 周期保活：每 WIFI_POLL_MS 检查一次网络
//   · 掉线 → 屏幕右上角亮红点，并每隔几秒尝试重连（重连成功后自动重新校时）
//   · 在线 → 每 NTP_RESYNC_MS 自动重新校时，防止长时间漂移
// 主循环每轮调用即可（内部自己节流，不阻塞，除重连的几秒外）
// ---------------------------------------------------------------------------
void ClockManager::poll() {
  uint32_t now = millis();

  // ---- 配网流程：上位机触发/超时的延迟动作（等 ack 发出后再切换网络）----
  if (_applyProvAt && now >= _applyProvAt) { _applyProvAt = 0; _applyProvisioning(); }
  if (_enterProvAt && now >= _enterProvAt) { _enterProvAt = 0; _enterProvisioning(); }
  if (_reconnectAt && now >= _reconnectAt) { _reconnectAt = 0; _reconnectAfterDelete(); }

  // ---- 配网(AP)模式：无人连接超时 → 深睡关机（节能，定时唤醒再试）----
  if (_apMode) {
    if (telemetry.hasClient() || webProv.hasClient()) {
      _apStartAt = now;                      // 有客户端在操作（上位机/浏览器）→ 续期不关机
    } else if (now - _apStartAt >= AP_PROVISION_TIMEOUT_MS) {
      Serial.println("[Clock] 配网超时无人连接，进入深睡关机（定时唤醒后再试）");
      WiFi.mode(WIFI_OFF);
      esp_sleep_enable_timer_wakeup((uint64_t)AP_SLEEP_WAKE_MS * 1000ULL);
      esp_deep_sleep_start();                // 不会返回；唤醒后从 setup() 重新开始
    }
    return;
  }

  if (!_enabled) return;                    // 没联网/时间模式没启用则不检测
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
  _lastStatus[0] = '\0';            // 负载状态行：整屏重画后重新写一次
  _lastStatusW = 0;                 // 字宽缓存清零
  _lastStatusAt = 0;                // 重算门清零：切回来立即重算一次
  _timeSlotsReady = false;          // 强制下一帧重测时间布局并整行重画
  _ipShown = false;
  _warnDrawn = false;
}

// ---------------------------------------------------------------------------
// 时间分槽重绘：8 个槽位 (HH:MM:SS) 各自独立，只重画变化的那一位。
// 关键点：数字用固定单元格宽（取最宽数字），冒号用自身宽——
// 这样擦任意槽位都保证干净（不会残留更宽旧数字的边缘像素）。
// ---------------------------------------------------------------------------
void ClockManager::_layoutTime(const char* time, uint8_t font, int16_t fh) {
  (void)fh;
  // 最宽数字作为数字槽的固定宽度
  uint16_t digitW = 0;
  for (char c = '0'; c <= '9'; c++) {
    char s[2] = { c, 0 };
    uint16_t w = lcd.textWidth(s, 1, font);
    if (w > digitW) digitW = w;
  }
  char col[2] = { ':', 0 };
  uint16_t colonW = lcd.textWidth(col, 1, font);

  uint16_t total = 6 * digitW + 2 * colonW;
  int16_t left = (lcd.width() - (int16_t)total) / 2;

  int16_t x = left;
  for (int i = 0; i < 8; i++) {
    _timeSlotsW[i] = (i == 2 || i == 5) ? colonW : digitW;   // 冒号槽 vs 数字槽
    _timeSlotsX[i] = x + _timeSlotsW[i] / 2;
    x += _timeSlotsW[i];
  }
  for (int i = 0; i < 8; i++) _lastSlot[i] = 0;   // 强制下一遍全部重画
}

void ClockManager::_drawTimeChar(int i, char ch, uint8_t font) {
  char s[2] = { ch, 0 };
  lcd.drawTextAt(s, _timeSlotsX[i], _timeY, 1, TFT_WHITE, font);
  _lastSlot[i] = ch;
}

// 擦掉单个槽位（固定宽+边距），再画新字符——每次重绘面积只有 1 个数字/冒号
void ClockManager::_drawTimeSlot(int i, char ch, uint8_t font, int16_t fh) {
  lcd.fillRect(_timeSlotsX[i] - (int16_t)_timeSlotsW[i] / 2 - 2,
               _timeY - fh / 2 - 2,
               _timeSlotsW[i] + 4, fh + 4, FRAME_BG_RGB565);
  _drawTimeChar(i, ch, font);
}

// 首次/整屏重画：整行区域擦一次，再逐槽画
void ClockManager::_drawTimeAll(const char* time, uint8_t font, int16_t fh) {
  int16_t left  = _timeSlotsX[0] - (int16_t)_timeSlotsW[0] / 2 - 2;
  int16_t right = _timeSlotsX[7] + (int16_t)_timeSlotsW[7] / 2 + 2;
  lcd.fillRect(left, _timeY - fh / 2 - 2, right - left, fh + 4, FRAME_BG_RGB565);
  for (int i = 0; i < 8; i++) _drawTimeChar(i, time[i], font);
}

// ---------------------------------------------------------------------------
// 系统负载（时钟屏日期下方一行）：CPU / 内存 / 存储 / 网络
// ---------------------------------------------------------------------------
// CPU 使用率：uxTaskGetSystemState 汇总所有任务运行时间，空闲任务(IDLE/IDLE1)
// 运行时间占比即 CPU 空闲率，100-空闲率=负载。用相邻两次采样差值计算。
uint8_t ClockManager::_cpuLoadPct() {
  static uint32_t prevIdle = 0, prevTotal = 0;
  TaskStatus_t tasks[24];
  uint32_t total = 0;   // 3rd arg is configRUN_TIME_COUNTER_TYPE (= uint32_t here), NOT UBaseType_t
  UBaseType_t n = uxTaskGetSystemState(tasks, 24, &total);
  uint32_t idle = 0;
  for (UBaseType_t i = 0; i < n; i++) {
    if (strncmp(tasks[i].pcTaskName, "IDLE", 4) == 0) {
      idle += (uint32_t)tasks[i].ulRunTimeCounter;
    }
  }
  uint32_t dIdle  = idle - prevIdle;      // uint32 差值，天然处理回绕
  uint32_t dTotal = total - prevTotal;
  prevIdle  = idle;
  prevTotal = total;
  if (dTotal == 0) return 0;
  uint32_t busy = (dTotal > dIdle) ? (dTotal - dIdle) : 0;
  return (uint8_t)(((uint64_t)busy * 100) / dTotal);
}

// 组装负载文本：CPU%（1 秒窗口的真实值）、可用 RAM（16K 粒度，稳定）、SD 剩余空间、累计网络流量。
// 各指标文本变化不频繁，整行只在文本变化时重绘（不闪屏）。
// 字节数压成紧凑单位：→"xxxK" / "x.xM" / "x.xG"（各指标共用，过大不会撑宽一行）。
// 统一用 1024 进制（与上位机 formatBytes、Windows 文件管理器一致）：
// 之前用十进制(÷1e9)导致同一张卡板端显示 15.6G、上位机显示 14.55 GB，数值对不上。
static void compactBytes(char* out, size_t n, uint64_t bytes) {
  if (bytes >= (1024ULL * 1024 * 1024)) snprintf(out, n, "%.1fG", (float)bytes / 1073741824.0f);
  else if (bytes >= (1024ULL * 1024))   snprintf(out, n, "%.1fM", (float)bytes / 1048576.0f);
  else if (bytes >= 1024ULL)            snprintf(out, n, "%.0fK", (float)bytes / 1024.0f);
  else                                  snprintf(out, n, "%lluB", (unsigned long long)bytes);
}

void ClockManager::_formatStatus(char* buf, size_t n) {
  uint32_t cpu = _cpuLoadPct();          // 直接显示真实值 0~100：空闲时小于 5%也能看到、播放/上传时跳动
  if (cpu > 100) cpu = 100;

  uint32_t heapK = (ESP.getFreeHeap() / 1024u + 8u) / 16u * 16u;      // 可用 RAM，16K 粒度，避免频繁变化
  char ramS[10];
  snprintf(ramS, sizeof ramS, "%uK", heapK);

  uint64_t sdTotal = SD.totalBytes();
  uint64_t sdUsed  = SD.usedBytes();
  // FAT 下 usedBytes 可能返回 0：此时剩余按整卡容量处理（反正显示不变）
  uint64_t sdFree  = (sdUsed > 0 && sdUsed < sdTotal) ? (sdTotal - sdUsed) : sdTotal;
  char sdS[10];
  compactBytes(sdS, sizeof sdS, sdFree);

  char netS[10];
  compactBytes(netS, sizeof netS, telemetry.trafficBytes());   // 累计收发合计

  snprintf(buf, n, "CPU %u%% RAM %s SD %s NET %s", cpu, ramS, sdS, netS);
}

// ---------------------------------------------------------------------------
// 画时间+日期+负载：白字横排，上=时间，中=日期+星期，下=负载，最下=品牌小字
// ---------------------------------------------------------------------------
void ClockManager::draw() {
  if (!_enabled) return;

  time_t t = time(nullptr);
  struct tm tm;
  localtime_r(&t, &tm);
  if (tm.tm_year < 124) return;        // 时间未同步时不画

  // 横屏布局（比例定位，换旋转方向也不跑偏）：上=大号七段数码时间，中=日期+星期，
  // 日期下方=系统负载（CPU/内存/存储/网络），最下=品牌小字
  int16_t h = lcd.height();

    // 首次显示：整屏清一次（清掉开机文字）；底部水印行先画上，
    // 下面会根据是否显示 IP 再整行重绘（"Yiuk"  <->  "Yiuk  <IP>"）
    if (!_footerDrawn) {
      _footerDrawn = true;
      lcd.fillScreen(FRAME_BG_RGB565);
      _lastDate[0] = '\0';
      _timeSlotsReady = false;                            // 整屏已清，强制重测时间布局
      _ipShown = false;                                   // 强制下方先画一次底部行
      lcd.drawTextCentered("Yiuk", h - 12, 1, TFT_DARKGREY);
    }

  // 日期+星期：在时间下方，只在年月日/星期变化时重绘（一般一天一次）
  char dateBuf[20];
  static const char* wd[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
  snprintf(dateBuf, sizeof dateBuf, "%04d-%02d-%02d  %s",
           tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, wd[tm.tm_wday]);
  if (strcmp(dateBuf, _lastDate) != 0) {
    memcpy(_lastDate, dateBuf, sizeof _lastDate);
    lcd.drawTextCentered(dateBuf, h / 2, 2, TFT_WHITE);        // 只重绘日期区域
  }

  // 系统负载：CPU/内存/存储/网络（收发合计）——灰色小字，只在文本变化时重绘。
  // 每秒最多重算一次（CPU 用 1 秒稳定窗口，避免每帧噪声）。
  // 擦除区取 max(上次宽,本次宽)，文本变窄也不会残留旧像素。
  uint32_t sNow = millis();
  if (sNow - _lastStatusAt >= 1000) {
    _lastStatusAt = sNow;
    char statusBuf[48];
    _formatStatus(statusBuf, sizeof statusBuf);
    if (strcmp(statusBuf, _lastStatus) != 0) {
      Serial.println("[Clock] 负载: " + String(statusBuf));   // 变化时打印（串口可验证实时性）
      memcpy(_lastStatus, statusBuf, sizeof _lastStatus);
      uint16_t sw = lcd.textWidth(statusBuf, 1, 2);
      if (sw > _lastStatusW) _lastStatusW = sw;
      const int16_t sy  = h * 3 / 4;      // 日期与水印之间的位置
      const int16_t sfh = 16;             // font2 size1 字高
      int16_t cx = lcd.width() / 2;
      lcd.fillRect(cx - _lastStatusW / 2 - 2, sy - sfh / 2 - 2,
                   _lastStatusW + 4, sfh + 4, FRAME_BG_RGB565);
      lcd.drawTextAt(statusBuf, cx, sy, 1, TFT_DARKGREY, 2);
    }
  }

    // 时间：8 个槽位(HH:MM:SS)独立重绘，只画变化的那一位——
    // 原来每秒把整串擦掉重画（约 260px 宽一大片），现在秒个位每秒只擦画 1 位
  char timeBuf[12];
  snprintf(timeBuf, sizeof timeBuf, "%02d:%02d:%02d",
           tm.tm_hour, tm.tm_min, tm.tm_sec);
  const uint8_t T_FONT = 7;          // 7 段数码
  const int16_t T_FH = 48;           // font7 size1 字高
  int16_t ty = h / 4;                // 时间移到屏幕上方
  if (!_timeSlotsReady || ty != _timeY) {
    _timeY = ty;
    _layoutTime(timeBuf, T_FONT, T_FH);
    _drawTimeAll(timeBuf, T_FONT, T_FH);
    _timeSlotsReady = true;              // 关键：布局+首画完成，之后才走增量分支
  } else {
    for (int i = 0; i < 8; i++) {
      if (timeBuf[i] != _lastSlot[i]) {
        _drawTimeSlot(i, timeBuf[i], T_FONT, T_FH);
      }
    }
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
