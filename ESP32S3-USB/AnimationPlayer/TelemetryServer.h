// TelemetryServer.h — TCP + JSON 遥测 + 表情包文件管理服务（Qt 上位机用）
// 协议：上位机连接后发送一行 JSON（\n 结尾），板子返回一行 JSON；
//       除状态/控制外，还支持把 gif_prepare.py 处理好的表情包上传到 SD 卡
//       （put_file_start → 裸字节 → put_file 完成 ack）。
#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <SD.h>

class TelemetryServer {
public:
  void begin(uint16_t port = 9999);   // WiFi 已连接后调用一次
  void handle();                      // 主循环每轮调用（非阻塞）
  bool hasClient() const { return _client && _client.connected(); }  // 是否有上位机连接（_client 为 mutable，可在 const 里调用）
  // 正在上传：收单个文件(_receiving) 或 上传会话中(文件间隙等待 ack / 最后 reload)。
  // 主循环据此暂停动画推进，直到 reload 完成才恢复
  bool isUploading() const { return _receiving || _uploadActive; }
  // 正在执行表情包文件操作（上传/删除/重命名/刷新）：主循环暂停画面绘制
  bool isBusy() const { return _busy; }
  // 开机至今累计网络流量（字节，收发合计）——时钟屏“网络”负载显示用
  uint64_t trafficBytes() const { return _totalTx + _totalRx; }
  // 最近一次收到上位机 sensor_batch 的时刻(ms)：传感器面板 5s 无数据自动回时间屏幕用
  uint32_t lastSensorDataMs() const { return _lastSensorBatchMs; }

  // 全屏文字提示：文件操作开始/结束时调用。
  // 注意：删除/重命名/刷新是同步操作（单次 handle() 里完成，期间 loop 无法运行），
  // 所以提示必须在 showBusy() 里就地画上屏幕；主循环只在 isBusy() 时让出 CPU。
  void showBusy(const char* msg);
  void hideBusy();

private:
  void _handleCommand(const String& line);
  void _sendStatus();
  void _sendLine(const String& s);
  String _extractParam(const String& line, const char* key);   // 从 JSON 里取 "key":"value" 的 value
  void _ack(const String& cmd, bool ok);                       // 回复指令处理结果

  // ---- 表情包文件管理（Qt“表情包管理”页用）----
  void _sendWifiConfig();                        // get_wifi_config（配网页）
  void _listAnims();                             // get_anim_list
  void _startPutFile(const String& path, uint32_t size);  // put_file_start → 随后收裸字节
  void _sendFile(const String& path);            // get_file → 先回 file 头再发裸字节
  void _deleteAnim(const String& name);          // del_anim
  void _renameAnim(const String& oldName, const String& newName);  // rename_anim

  uint16_t   _port = 9999;
  WiFiServer _server;
  mutable WiFiClient _client;   // 3.3.x NetworkClient::connected() 非 const，故 mutable
  IPAddress  _lastIp;           // 上次记录的 STA IP，变化时重建服务端
  String     _rxBuf;

  // 接收文件（put_file）状态：_receiving=true 时 handle() 只收裸字节写 SD
  bool     _receiving = false;
  bool     _uploadActive = false;  // 上传会话中(首个 put_file_start → 最后 reload 完成)
  bool     _busy = false;          // 表情包文件操作中（全屏文字提示，完成后自动恢复画面）
  String   _busyMsg;               // 当前提示文案（英文，LCD 无中文字库）
  uint32_t _uploadLastAct = 0;     // 上传会话最近活动时刻(ms)，异常中断后用于空闲超时清理
  File     _recvFile;
  String   _recvPath;    // 最终文件名（如 /gifs/xx/frames/0000.png）
  String   _recvPart;    // 临时文件名（如 /gifs/xx/frames/0000.png.part）
  uint32_t _recvRemaining = 0;
  uint32_t _recvDeadline = 0;   // 接收无数据超时点（30s 自动放弃，防卡死）

  uint32_t _lastSensorBatchMs = 0;  // 最近一次收到 sensor_batch 的时刻(ms)
  uint32_t _lastRateAt = 0;   // 上次速率统计时刻（每次 get_status 时折算并重置）
  uint32_t _windowTx = 0;     // 本窗口发送字节数（板→上位机）
  uint32_t _windowRx = 0;     // 本窗口接收字节数（上位机→板）
  uint32_t _uploadBps = 0;    // 上行速率（板→上位机）
  uint32_t _downloadBps = 0;  // 下行速率（上位机→板）
  uint64_t _totalTx = 0;      // 开机累计发送字节（板→上位机，含 NTP/遥测/文件下发）
  uint64_t _totalRx = 0;      // 开机累计接收字节（上位机→板）
};

// 全局实例（在 TelemetryServer.cpp 中定义）
extern TelemetryServer telemetry;
