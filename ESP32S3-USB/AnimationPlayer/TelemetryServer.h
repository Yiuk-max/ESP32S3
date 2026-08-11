// TelemetryServer.h — TCP + JSON 遥测服务（Qt 上位机用）
// 协议：上位机连接后发送 {"cmd":"get_status"}（一行一个 JSON，\n 结尾），
//       板子返回一行 type=status 的状态 JSON
//       （board 基本状态 / memory 内存 / storage 存储 / network 网络速率）。
#pragma once

#include <Arduino.h>
#include <WiFi.h>

class TelemetryServer {
public:
  void begin(uint16_t port = 9999);   // WiFi 已连接后调用一次
  void handle();                      // 主循环每轮调用（非阻塞）

private:
  void _handleCommand(const String& line);
  void _sendStatus();
  void _sendLine(const String& s);
  String _extractParam(const String& line, const char* key);   // 从 JSON 里取 "key":"value" 的 value
  void _ack(const String& cmd, bool ok);                       // 回复指令处理结果

  uint16_t   _port = 9999;
  WiFiServer _server;
  WiFiClient _client;
  String     _rxBuf;

  uint32_t _lastRateAt = 0;   // 速率统计窗口起点
  uint32_t _windowTx = 0;     // 本窗口发送字节数（板→上位机）
  uint32_t _windowRx = 0;     // 本窗口接收字节数（上位机→板）
  uint32_t _uploadBps = 0;    // 上行速率（板→上位机）
  uint32_t _downloadBps = 0;  // 下行速率（上位机→板）
};

// 全局实例（在 TelemetryServer.cpp 中定义）
extern TelemetryServer telemetry;
