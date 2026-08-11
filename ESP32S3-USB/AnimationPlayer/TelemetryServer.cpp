// TelemetryServer.cpp
#include <Arduino.h>
#include <time.h>

#include "TelemetryServer.h"
#include "config.h"
#include "SDManager.h"
#include "AppControl.h"

TelemetryServer telemetry;   // 全局实例定义

// ---------------------------------------------------------------------------
// 启动 TCP 遥测服务（需在 WiFi 已连接后调用）
// ---------------------------------------------------------------------------
void TelemetryServer::begin(uint16_t port) {
  _port = port;
  _server.begin(port);
  Serial.printf("[Telemetry] TCP 遥测服务已启动, 端口=%u\n", port);
}

// ---------------------------------------------------------------------------
// 主循环每轮调用：接受客户端 / 读命令 / 回复 / 统计速率（全非阻塞）
// ---------------------------------------------------------------------------
void TelemetryServer::handle() {
  // 网络掉线：断开客户端、不接收新连接（WiFi 恢复后服务自动继续工作）
  if (WiFi.status() != WL_CONNECTED) {
    if (_client) {
      _client.stop();
      _client = WiFiClient();
    }
    return;
  }

  // 接受新客户端（同时只服务一个）
  if (!_client || !_client.connected()) {
    if (_client) _client.stop();
    _client = _server.available();
    if (_client) {
      _client.setNoDelay(true);
      Serial.printf("[Telemetry] 客户端接入: %s\n",
                    _client.remoteIP().toString().c_str());
    }
  }
  if (!_client || !_client.connected()) return;

  // 读取命令：按 \n 分行，每行一个 JSON
  while (_client.available()) {
    char c = _client.read();
    _windowRx++;
    if (c == '\n') {
      _rxBuf.trim();
      if (_rxBuf.length()) _handleCommand(_rxBuf);
      _rxBuf = "";
    } else if (_rxBuf.length() < 256) {
      _rxBuf += c;                     // 防止异常大包
    }
  }

  // 每秒统计一次上/下行速率（基于遥测连接自身流量）
  uint32_t now = millis();
  if (now - _lastRateAt >= 1000) {
    uint32_t dt = now - _lastRateAt;
    if (dt == 0) dt = 1;
    _uploadBps   = (uint32_t)((uint64_t)_windowTx * 1000u / dt);
    _downloadBps = (uint32_t)((uint64_t)_windowRx * 1000u / dt);
    _windowTx = _windowRx = 0;
    _lastRateAt = now;
  }
}

// ---------------------------------------------------------------------------
// 极简 JSON 解析（避免引入 ArduinoJson 依赖）：
// 支持 {"cmd":"get_status"} 与 {"cmd":"set_mode","mode":"auto"} 这类扁平格式。
// ---------------------------------------------------------------------------
String TelemetryServer::_extractParam(const String& line, const char* key) {
  String k = String("\"") + key + "\"";
  int i = line.indexOf(k);
  if (i < 0) return "";
  int c = line.indexOf(':', i);
  int a = line.indexOf('"', c);
  int b = line.indexOf('"', a + 1);
  if (c < 0 || a < 0 || b <= a) return "";
  return line.substring(a + 1, b);
}

void TelemetryServer::_ack(const String& cmd, bool ok) {
  String j = "{\"type\":\"ack\",\"cmd\":\"" + cmd + "\",\"ok\":";
  j += ok ? "true" : "false";
  j += "}";
  _sendLine(j);
}

void TelemetryServer::_handleCommand(const String& line) {
  String cmd = _extractParam(line, "cmd");
  cmd.trim();

  if (cmd == "get_status") {
    _sendStatus();
  } else if (cmd == "ping") {
    _sendLine("{\"type\":\"pong\"}");
  } else if (cmd == "set_mode") {          // 显示模式：auto / emoji / clock
    String mode = _extractParam(line, "mode");
    if (mode == "auto")  { appControl.mode = APP_AUTO;  appControl.modeChanged = true; _ack("set_mode", true); }
    else if (mode == "emoji") { appControl.mode = APP_EMOJI; appControl.modeChanged = true; _ack("set_mode", true); }
    else if (mode == "clock") { appControl.mode = APP_CLOCK; appControl.modeChanged = true; _ack("set_mode", true); }
    else _ack("set_mode", false);
  } else if (cmd == "set_led") {          // 灯效：default / rainbow / white_fade / off
    String style = _extractParam(line, "style");
    if (style == "default")     { appControl.ledStyle = LED_DEFAULT;    appControl.ledChanged = true; _ack("set_led", true); }
    else if (style == "rainbow") { appControl.ledStyle = LED_RAINBOW;    appControl.ledChanged = true; _ack("set_led", true); }
    else if (style == "white_fade") { appControl.ledStyle = LED_WHITE_FADE; appControl.ledChanged = true; _ack("set_led", true); }
    else if (style == "off")   { appControl.ledStyle = LED_OFF;        appControl.ledChanged = true; _ack("set_led", true); }
    else _ack("set_led", false);
  } else {
    _ack("unknown", false);
  }
}

// ---------------------------------------------------------------------------
// 组装并发送状态 JSON（与上位机 TelemetryClient 的 StatusData 一一对应）
// ---------------------------------------------------------------------------
void TelemetryServer::_sendStatus() {
  if (!_client || !_client.connected()) return;

  String j;
  j.reserve(512);
  j += "{\"type\":\"status\",\"ts\":";
  j += String((long)time(nullptr));

  // ---- board：基本状态 ----
  j += ",\"board\":{\"chip\":\"";
  j += String(ESP.getChipModel());
  j += "\",\"cores\":";
  j += String(ESP.getChipCores());
  j += ",\"freq\":";
  j += String(ESP.getCpuFreqMHz());
  j += ",\"fw\":\"";
  j += FW_VERSION;
  j += "\",\"mode\":\"";
  switch (appControl.mode) {           // 当前显示模式
    case APP_EMOJI: j += "emoji"; break;
    case APP_CLOCK: j += "clock"; break;
    default:        j += "auto";  break;
  }
  j += "\",\"led\":\"";
  switch (appControl.ledStyle) {       // 当前灯效
    case LED_RAINBOW:    j += "rainbow";    break;
    case LED_WHITE_FADE: j += "white_fade"; break;
    case LED_OFF:        j += "off";        break;
    default:             j += "default";    break;
  }
  j += "\",\"uptime_ms\":";
  j += String((unsigned long)millis());
  j += ",\"local_ip\":\"";
  j += WiFi.localIP().toString();
  j += "\"}";

  // ---- memory：内存使用 ----
  j += ",\"memory\":{\"heap_total\":";
  j += String(ESP.getHeapSize());
  j += ",\"heap_free\":";
  j += String(ESP.getFreeHeap());
  j += ",\"heap_min_free\":";
  j += String(ESP.getMinFreeHeap());
  j += ",\"psram_total\":";
  j += String(ESP.getPsramSize());
  j += ",\"psram_free\":";
  j += String(ESP.getFreePsram());
  j += "}";

  // ---- storage：SD 卡使用（FAT 下 usedBytes 部分内核返回 0，按 0 处理）----
  uint64_t sdTotal = SD.totalBytes();
  uint64_t sdUsed  = SD.usedBytes();
  j += ",\"storage\":{\"ready\":";
  j += (sdTotal > 0) ? "true" : "false";
  j += ",\"total\":";
  j += String(sdTotal);
  j += ",\"used\":";
  j += String(sdUsed);
  j += "}";

  // ---- network：网络使用 ----
  j += ",\"network\":{\"connected\":";
  j += (WiFi.status() == WL_CONNECTED) ? "true" : "false";
  j += ",\"rssi\":";
  j += String(WiFi.RSSI());
  j += ",\"upload_bps\":";
  j += String(_uploadBps);      // 板→上位机
  j += ",\"download_bps\":";
  j += String(_downloadBps);    // 上位机→板
  j += "}}";

  _sendLine(j);
}

void TelemetryServer::_sendLine(const String& s) {
  if (!_client || !_client.connected()) return;
  _client.print(s);
  _client.print('\n');
  _windowTx += s.length() + 1;
}
