// TelemetryServer.cpp
#include <Arduino.h>
#include <time.h>

#include "TelemetryServer.h"
#include "config.h"
#include "SDManager.h"
#include "AppControl.h"
#include "AnimationManager.h"
#include "SettingsManager.h"
#include "AIConfig.h"
#include "LCDManager.h"
#include "SensorPanel.h"
#include "NetworkConfig.h"
#include "ClockManager.h"

TelemetryServer telemetry;   // 全局实例定义

// 当前有效 IP：配网(AP)模式返回热点 IP，否则返回 STA IP
static IPAddress effIP() {
  return (WiFi.getMode() & WIFI_AP) ? WiFi.softAPIP() : WiFi.localIP();
}

// JSON 字符串转义（网络名/密码可能含引号等；读取用 _extractParam 已支持，写回需转义）
static String jsonEscapeStr(const String& s) {
  String out;
  out.reserve(s.length() + 8);
  for (unsigned i = 0; i < s.length(); i++) {
    char c = s[i];
    switch (c) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n";  break;
      case '\r': out += "\\r";  break;
      case '\t': out += "\\t";  break;
      default:   out += c;      break;
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// 启动 TCP 遥测服务（需在 WiFi 已连接后调用）
// ---------------------------------------------------------------------------
void TelemetryServer::begin(uint16_t port) {
  _port = port;
  _lastIp = effIP();           // 配网(AP)模式 = 热点 IP
  _server.begin(port);
  Serial.printf("[Telemetry] TCP 遥测服务已启动, 端口=%u IP=%s\n", port, _lastIp.toString().c_str());
}

// ---------------------------------------------------------------------------
// 主循环每轮调用：接受客户端 / 读命令 / 回复 / 统计速率（全非阻塞）
// ---------------------------------------------------------------------------
void TelemetryServer::handle() {
  // 网络掉线：断开客户端、不接收新连接（WiFi 恢复后服务自动继续工作）。
  // 配网(AP)模式下 STA 未连接，但服务端照常工作（上位机连热点配网）
  if (!(WiFi.getMode() & WIFI_AP) && WiFi.status() != WL_CONNECTED) {
    if (_uploadActive) _uploadActive = false;
    if (_busy) hideBusy();           // 掉线中途的文件操作中止，恢复画面
    if (_client) {
      _client.stop();
      _client = WiFiClient();
    }
    return;
  }

  // 服务端健康检查：以下情况必须重建监听 socket——
  // 1) IP 变了（电脑热点→手机热点，或热点重启重新分配 IP）；
  // 2) 重连失败时 _connectWifi 会 WiFi.mode(WIFI_OFF)，销毁网卡连带监听 socket 一起失效，
  //    此时即使重连回同一网络(IP 相同)，服务端也不再监听，需要重建。
  // 否则上位机按屏幕上的新 IP 也连不上（端口无人监听）。
  IPAddress ip = effIP();
  if (!_server || ip != _lastIp) {
    _lastIp = ip;
    _server.end();                    // 关闭旧监听 socket（幂等）
    _server.begin(_port);             // 重新监听（通配地址=绑定所有网卡）
    Serial.printf("[Telemetry] IP=%s, 服务端已重启 (port %u)\n",
                  ip.toString().c_str(), _port);
  }

  // 接受新客户端（同时只服务一个）
  if (!_client || !_client.connected()) {
    if (_receiving) {                       // 传输中途断线：删掉半截 .part 文件并清理状态
      if (_recvFile) _recvFile.close();
      _recvFile = File();
      if (_recvPart.length()) { SD.remove(_recvPart); Serial.println("[Telemetry] 已删除半截文件: " + _recvPart); }
      _recvPart = "";
      _receiving = false;
      Serial.println("[Telemetry] 客户端断开，放弃未完成的文件接收");
    }
    _uploadActive = false;                    // 上传会话结束
    if (_busy) hideBusy();                    // 文件操作被中断，恢复画面
    if (_client) _client.stop();
    _client = _server.available();
    if (_client) {
      _client.setNoDelay(true);
      Serial.printf("[Telemetry] 客户端接入: %s\n",
                    _client.remoteIP().toString().c_str());
    }
  }
  if (!_client || !_client.connected()) return;

  // 上传会话空闲保护：文件之间等待 ack 的间隙很短；若客户端异常中断且没断连
  // （比如上位机中止上传但不关连接），超过 3s 没有新数据则结束“上传中”，恢复画面
  if (_uploadActive && !_receiving && millis() - _uploadLastAct > 3000) {
    _uploadActive = false;
    if (_busy) hideBusy();                    // 上传会话异常闲置，结束提示恢复画面
  }

  // ---- 接收文件裸字节模式（put_file 的数据流，不解析 JSON 行）----
  if (_receiving) {
    if (millis() >= _recvDeadline) {        // 无数据超时：放弃并删掉半截 .part 文件
      if (_recvFile) _recvFile.close();
      _recvFile = File();
      if (_recvPart.length()) { SD.remove(_recvPart); Serial.println("[Telemetry] 已删除半截文件: " + _recvPart); }
      _recvPart = "";
      _receiving = false;
      _uploadActive = false;                  // 上传会话结束
      if (_busy) hideBusy();                  // 接收失败，恢复画面
      Serial.println("[Telemetry] 文件接收超时，已放弃: " + _recvPath);
      _ack("put_file", false);
      return;
    }
    while (_client.available() && _recvRemaining > 0) {
      uint8_t buf[1024];
      size_t want = _recvRemaining < sizeof(buf) ? _recvRemaining : sizeof(buf);
      int n = _client.read(buf, want);
      if (n <= 0) break;
      if (_recvFile) _recvFile.write(buf, n);
      _recvRemaining -= n;
      _recvDeadline = millis() + 30000;     // 每收到数据就顺延超时
      _uploadLastAct = millis();            // 顺延上传会话空闲计时
      _windowRx += n;
      _totalRx   += n;                       // 累计网络流量（时钟屏负载显示用）
    }
    if (_recvRemaining == 0) {
      if (_recvFile) _recvFile.close();
      _recvFile = File();
      _receiving = false;
      // 原子生效：先写 .part，收全后改名成正式名——半截文件永远不会用正式名出现。
      // FATFS 重命名到已存在文件会失败，故改名前置删旧文件（重复上传同名动画时）
      bool renamed = false;
      if (_recvPart.length()) {
        SD.remove(_recvPath);
        renamed = SD.rename(_recvPart.c_str(), _recvPath.c_str());
      }
      if (renamed) {
        _recvPart = "";
        Serial.println("[Telemetry] 文件接收完成: " + _recvPath);
        _ack("put_file", true);
      } else {
        if (_recvPart.length()) SD.remove(_recvPart);
        _recvPart = "";
        Serial.println("[Telemetry] 改名失败，已删临时文件");
        _ack("put_file", false);
      }
    }
    return;
  }

  // 读取命令：按 \n 分行，每行一个 JSON
  while (_client.available()) {
    char c = _client.read();
    _windowRx++;
    _totalRx++;                              // 累计网络流量
    if (c == '\n') {
      _rxBuf.trim();
      if (_rxBuf.length()) _handleCommand(_rxBuf);
      _rxBuf = "";
    } else if (_rxBuf.length() < 1024) {
      _rxBuf += c;                     // 防止异常大包（AI 配置含人格提示词，给到 1KB）
    }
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
  if (c < 0) return "";
  int a = c + 1;
  while (a < (int)line.length() && (line[a] == ' ' || line[a] == '\t')) a++;  // 跳过空白
  if (a >= (int)line.length()) return "";
  if (line[a] == '"') {                       // 字符串值 "key":"value"
    int b = line.indexOf('"', a + 1);
    if (b <= a) return "";
    return line.substring(a + 1, b);
  }
  int b = a;                                  // 数字/裸值 "key":123 → 读到 , 或 } 为止
  while (b < (int)line.length() && line[b] != ',' && line[b] != '}' && line[b] != '\n') b++;
  return line.substring(a, b);
}

void TelemetryServer::_ack(const String& cmd, bool ok) {
  String j = "{\"type\":\"ack\",\"cmd\":\"" + cmd + "\",\"ok\":";
  j += ok ? "true" : "false";
  j += "}";
  _sendLine(j);
}

// 网络配置列表（配网页用）：{"type":"wifi_config","count":N,"ap_mode":bool,
//                           "networks":[{"ssid":..,"pass":..},...]}
void TelemetryServer::_sendWifiConfig() {
  String j = "{\"type\":\"wifi_config\",\"count\":";
  j += String(wifiConfigCount);
  j += ",\"ap_mode\":";
  j += clockMgr.isApMode() ? "true" : "false";
  j += ",\"networks\":[";
  for (int i = 0; i < wifiConfigCount; i++) {
    if (i) j += ",";
    j += "{\"ssid\":\"" + jsonEscapeStr(wifiConfigs[i].ssid) +
         "\",\"pass\":\"" + jsonEscapeStr(wifiConfigs[i].pass) + "\"}";
  }
  j += "]}";
  _sendLine(j);
}

// 全屏文字提示“正在上传/删除/重命名...”（同步操作期间 loop 无法运行，必须就地画）。
// 用英文：TFT_eSPI 默认字库只有 ASCII，中文会显示乱码。
void TelemetryServer::showBusy(const char* msg) {
  _busy = true;
  _busyMsg = msg;
  lcd.fillScreen(FRAME_BG_RGB565);
  lcd.drawTextCentered(msg, lcd.height() / 2, 2, TFT_WHITE);
  Serial.println("[Telemetry] 文件操作: " + String(msg));
}

// 操作完成/中断：清除提示。画面随后由动画 update() 自动重画（begin() 已重置首帧标志）；
// 传感器面板是增量绘制，showBusy 整屏清黑会把静态框架也清掉，故主动请求整屏重画。
void TelemetryServer::hideBusy() {
  if (!_busy) return;
  _busy = false;
  _busyMsg = "";
  lcd.fillScreen(FRAME_BG_RGB565);
  if (appControl.mode == APP_SENSOR) sensorPanel.requestFullRedraw();
}

static void cleanStaleParts();   // 清理残留 .part 半截文件（定义在文件下方，先声明）

void TelemetryServer::_handleCommand(const String& line) {
  String cmd = _extractParam(line, "cmd");
  cmd.trim();

  if (cmd == "get_status") {
    _sendStatus();
  } else if (cmd == "ping") {
    _sendLine("{\"type\":\"pong\"}");
  } else if (cmd == "set_mode") {          // 显示模式：auto / emoji / clock / sensor
    String mode = _extractParam(line, "mode");
    if (mode == "auto")  { appControl.mode = APP_AUTO;  appControl.modeChanged = true; settingsSave(); _ack("set_mode", true); }
    else if (mode == "emoji") { appControl.mode = APP_EMOJI; appControl.modeChanged = true; settingsSave(); _ack("set_mode", true); }
    else if (mode == "clock") { appControl.mode = APP_CLOCK; appControl.modeChanged = true; settingsSave(); _ack("set_mode", true); }
    else if (mode == "sensor") { appControl.mode = APP_SENSOR; appControl.modeChanged = true; settingsSave(); _lastSensorBatchMs = millis();  // 切到传感器面板瞬间开始计时（上位机先 set_mode 再推数据，留 5s 宽限期）
                                 _ack("set_mode", true); }
    else _ack("set_mode", false);
  } else if (cmd == "sensor_batch") {     // 传感器面板数据（上位机周期推送，4 槽按 k 键更新）
    sensorPanel.applyBatch(line);
    _lastSensorBatchMs = millis();        // 记录最近一次收到电脑数据（5s 无数据自动回时钟用）
    _ack("sensor_batch", true);
  } else if (cmd == "sensor_clear") {     // 清空板端传感器面板（恢复默认显示模式由上位机另发 set_mode）
    sensorPanel.clear();
    _ack("sensor_clear", true);
  } else if (cmd == "set_led") {          // 灯效：default / rainbow / white_fade / off
    String style = _extractParam(line, "style");
    if (style == "default")     { appControl.ledStyle = LED_DEFAULT;    appControl.ledChanged = true; settingsSave(); _ack("set_led", true); }
    else if (style == "rainbow") { appControl.ledStyle = LED_RAINBOW;    appControl.ledChanged = true; settingsSave(); _ack("set_led", true); }
    else if (style == "white_fade") { appControl.ledStyle = LED_WHITE_FADE; appControl.ledChanged = true; settingsSave(); _ack("set_led", true); }
    else if (style == "off")   { appControl.ledStyle = LED_OFF;        appControl.ledChanged = true; settingsSave(); _ack("set_led", true); }
    else _ack("set_led", false);
  } else if (cmd == "set_brightness") {  // 背光亮度 0~255（调低可降发热，立即生效并持久化）
    int v = _extractParam(line, "level").toInt();
    if (v < 0)   v = 0;
    if (v > 255) v = 255;
    appControl.brightness = (uint8_t)v;
    lcd.setBrightness(appControl.brightness);
    settingsSave();
    _ack("set_brightness", true);
  } else if (cmd == "get_anim_list") {   // 列出板端动画（/gifs 下含 manifest.txt 的目录）
    _listAnims();
  } else if (cmd == "play_anim") {      // 立即播放指定动画（AI function_calling / 上位机“播放”按钮）
    String name = _extractParam(line, "name");
    if (name.length() > 0 && animMgr.playByName(name)) {
      // 临时播放：不改 appControl.mode（保持“原模式”），播满 TEMP_EMOJI_PLAY_MS 后
      // 由主循环自动切回原模式；播放期间再次触发 → playByName 切新动画 + 重新计时
      animMgr.lockPlayback = true;      // 锁住当前动画：10s 内播完不轮换到下一个
      appControl.tempEmojiActive = true;
      appControl.tempEmojiEndMs  = millis() + TEMP_EMOJI_PLAY_MS;
      _ack("play_anim", true);
    } else {
      _ack("play_anim", false);
    }
  } else if (cmd == "put_file_start") {  // 开始接收一个文件（随后发 size 字节裸数据）
    _startPutFile(_extractParam(line, "path"),
                  (uint32_t)_extractParam(line, "size").toInt());
  } else if (cmd == "get_file") {        // 下发一个文件给上位机（预览第一帧用）
    _sendFile(_extractParam(line, "path"));
  } else if (cmd == "del_anim") {        // 删除一个动画目录
    _deleteAnim(_extractParam(line, "name"));
  } else if (cmd == "rename_anim") {     // 重命名动画目录（改文件夹名）
    _renameAnim(_extractParam(line, "old"), _extractParam(line, "new"));
  } else if (cmd == "reload_anims") {    // 重新扫描 /gifs（上传/删除后调用）
    showBusy("UPDATING...");             // 清残留+重扫可能耗时，先盖全屏提示
    cleanStaleParts();                   // 先清掉残留的半截 .part 文件
    animMgr.begin();
    _uploadActive = false;               // 上传会话结束
    hideBusy();                          // 完成后恢复画面（动画自动重画）
    _ack("reload_anims", true);
  } else if (cmd == "get_wifi_config") {   // 读板端网络配置列表（配网页用）
    _sendWifiConfig();
  } else if (cmd == "add_wifi_config") {   // 新增/更新一个网络（最多 3 个；配网模式下成功后自动连接）
    String ssid = _extractParam(line, "ssid");
    String pass = _extractParam(line, "pass");
    bool ok = wifiConfigAdd(ssid, pass);
    _ack("add_wifi_config", ok);
    if (ok && clockMgr.isApMode()) {
      clockMgr.requestApplyProvisioning();  // 配网模式：稍后退出热点并尝试连接新网络
    }
  } else if (cmd == "clear_wifi_config") { // 清空全部网络配置 → 稍后进入配网模式
    wifiConfigClear();
    _ack("clear_wifi_config", true);
    if (!clockMgr.isApMode()) clockMgr.requestEnterProvisioning();
  } else if (cmd == "remove_wifi_config") { // 删除一个网络（配网页每行“删除”按钮）
    String ssid = _extractParam(line, "ssid");
    bool ok = wifiConfigRemove(ssid);
    _ack("remove_wifi_config", ok);
    if (ok && !clockMgr.isApMode()) {
      if (wifiConfigCount == 0) {
        clockMgr.requestEnterProvisioning();   // 删光 → 进配网模式（设备不失联）
      } else {
        // 删的是当前连接的网络 → 断开并以剩余配置重新连接
        String cur = WiFi.SSID();
        cur.trim();
        String s = ssid;
        s.trim();
        if (cur == s) clockMgr.requestReconnect();
      }
    }
  } else if (cmd == "get_ai_config") {  // 读 AI 基础配置（key 只回掩码）
    _sendLine("{\"type\":\"ai_config\",\"config\":" + aiConfigToJson() + "}");
  } else if (cmd == "set_ai_config") {  // 写 AI 基础配置（api_key 为空=保留原 key）
    bool ok = aiConfigApplyFromJson(line);
    _ack("set_ai_config", ok);
  } else {
    _ack("unknown", false);
  }
}

// ---------------------------------------------------------------------------
// 表情包文件管理实现
// ---------------------------------------------------------------------------

// 逐级创建父目录（SD.mkdir 只创建最后一级，需从根往下建）
static bool ensureDirs(const String& path) {
  int pos = 0;
  while ((pos = path.indexOf('/', pos + 1)) >= 0) {
    String dir = path.substring(0, pos);
    if (dir.length() > 0 && !SD.exists(dir)) {
      if (!SD.mkdir(dir)) return false;
    }
  }
  return true;
}

// 递归清理 /gifs 下残留的 *.part 半截文件（掉电/中断上传遗留，不可能是合法文件）
static void cleanStaleParts() {
  String parts[32];
  int n = 0;
  File root = SD.open(ANIM_ROOT_DIR);
  if (!root) return;
  for (File e = root.openNextFile(); e; e = root.openNextFile()) {
    String child = String(e.name());
    if (!child.startsWith("/")) child = String(ANIM_ROOT_DIR) + "/" + child;
    if (e.isDirectory()) {
      // 子目录（frames/）里的 *.part
      String subParts[16];
      int sn = 0;
      File sf = SD.open(child);
      if (sf) {
        for (File f = sf.openNextFile(); f; f = sf.openNextFile()) {
          String fc = String(f.name());
          if (!fc.startsWith("/")) fc = child + "/" + fc;
          if (fc.endsWith(".part") && sn < 16) subParts[sn++] = fc;
          f.close();
        }
        sf.close();
      }
      for (int i = 0; i < sn; i++) { SD.remove(subParts[i]); Serial.println("[Telemetry] 清理残留: " + subParts[i]); delay(10); }
    } else if (child.endsWith(".part") && n < 32) {
      parts[n++] = child;
    }
    e.close();
    delay(10);                           // 清理可能遍历大量文件，必须真阻塞 ≥1 个 tick(10ms) 让空闲任务跑起来喂看门狗；
                                         // delay(1) 在 100Hz tick 下是 vTaskDelay(0)，不阻塞，等于没喂
  }
  root.close();
  for (int i = 0; i < n; i++) { SD.remove(parts[i]); Serial.println("[Telemetry] 清理残留: " + parts[i]); delay(10); }
}

// 递归删除目录（含子目录/文件）——先收集子项再删，
// 避免迭代中删除破坏 FAT 目录迭代（会崩溃/重启）
static void rmDirRecursive(const String& path) {
  File root = SD.open(path);
  if (!root) return;
  String children[32];
  int n = 0;
  for (File e = root.openNextFile(); e; e = root.openNextFile()) {
    String child = String(e.name());
    if (!child.startsWith("/")) child = path + "/" + child;   // name() 只返回名字时补全路径
    if (n < 32) children[n++] = child;
    e.close();
    delay(10);                           // 大批量删除耗时，必须真阻塞 ≥1 个 tick 让空闲任务喂看门狗（delay(1) 不阻塞无效）
  }
  root.close();
  for (int i = 0; i < n; i++) {
    File c = SD.open(children[i]);
    bool isDir = c && c.isDirectory();
    if (c) c.close();
    if (isDir) rmDirRecursive(children[i]);
    else SD.remove(children[i]);
    delay(10);
  }
  SD.rmdir(path);
}

void TelemetryServer::_listAnims() {
  String out = "{\"type\":\"anim_list\",\"anims\":[";
  File root = SD.open(ANIM_ROOT_DIR);
  if (root && root.isDirectory()) {
    bool first = true;
    for (File e = root.openNextFile(); e; e = root.openNextFile()) {
      delay(10);                       // 大目录扫描耗时长，必须真阻塞 ≥1 个 tick 让空闲任务喂看门狗
      if (e.isDirectory()) {
        String p = String(e.name());
        if (!p.startsWith("/")) p = String(ANIM_ROOT_DIR) + "/" + p;  // 补全完整路径
        if (!SD.exists(p + "/manifest.txt")) { e.close(); continue; }  // 只列真正含 manifest 的动画
        int slash = p.lastIndexOf('/');              // 取文件夹名（不含路径）
        String nm = p.substring(slash + 1);
        if (!first) out += ",";
        first = false;
        out += "\"" + nm + "\"";
      }
      e.close();
    }
    root.close();
  }
  out += "]}";
  _sendLine(out);
}

void TelemetryServer::_startPutFile(const String& path, uint32_t size) {
  if (_receiving)                                     { Serial.println("[Telemetry] 拒绝 put_file_start: 正在接收其他文件"); _ack("put_file_start", false); return; }
  if (!path.startsWith("/gifs/"))                    { Serial.println("[Telemetry] 拒绝 put_file_start: 路径非 /gifs/ 开头: " + path); _ack("put_file_start", false); return; }
  if (path.indexOf("..") >= 0)                       { Serial.println("[Telemetry] 拒绝 put_file_start: 路径含 .. : " + path); _ack("put_file_start", false); return; }
  if (size == 0 || size > 2 * 1024 * 1024)            { Serial.printf("[Telemetry] 拒绝 put_file_start: 大小非法 %u\n", size); _ack("put_file_start", false); return; }
  if (!_busy) showBusy("UPLOADING...");  // 首个文件开始就盖提示，直到 reload 完成
  if (!ensureDirs(path))                              { if (_busy) hideBusy(); Serial.println("[Telemetry] 拒绝 put_file_start: 建目录失败: " + path); _ack("put_file_start", false); return; }

  String part = path + ".part";
  SD.remove(part);                       // 清掉上次残留的半截文件
  _recvFile = SD.open(part, FILE_WRITE);
  if (!_recvFile) {
    if (_busy) hideBusy();
    Serial.println("[Telemetry] 打开写入失败: " + part);
    _ack("put_file_start", false);
    return;
  }
  _recvPath = path;
  _recvPart = part;
  _recvRemaining = size;
  _recvDeadline = millis() + 30000;
  _receiving = true;
  _uploadActive = true;                   // 上传会话开始：提示持续显示到 reload 完成
  _uploadLastAct = millis();
  _ack("put_file_start", true);
}

void TelemetryServer::_sendFile(const String& path) {
  if (!path.startsWith("/gifs/") || path.indexOf("..") >= 0) { _ack("get_file", false); return; }

  File f = SD.open(path, FILE_READ);
  if (!f) {
    _ack("get_file", false);
    return;
  }
  size_t sz = f.size();
  if (sz == 0 || sz > 2 * 1024 * 1024) {
    f.close();
    _ack("get_file", false);
    return;
  }

  String h = "{\"type\":\"file\",\"path\":\"" + path + "\",\"size\":" + String((uint32_t)sz) + "}";
  _sendLine(h);                       // 先发文件头（含大小），上位机按 size 收裸字节
  uint8_t buf[512];
  while (f.available()) {
    int n = f.read(buf, sizeof buf);
    if (n <= 0) break;
    _client.write(buf, n);
    _windowTx += n;
    _totalTx   += n;                         // 累计网络流量
  }
  f.close();
}

void TelemetryServer::_deleteAnim(const String& name) {
  if (name.length() == 0 || name.indexOf('/') >= 0 || name.indexOf('\\') >= 0 || name.indexOf("..") >= 0) {
    _ack("del_anim", false);
    return;
  }
  String path = String(ANIM_ROOT_DIR) + "/" + name;
  if (!SD.exists(path)) {
    _ack("del_anim", false);
    return;
  }
  showBusy("DELETING...");            // 删除可能耗时，先盖全屏提示
  rmDirRecursive(path);
  animMgr.begin();                    // 删除后重新扫描
  hideBusy();                         // 完成后恢复画面（动画自动重画）
  _ack("del_anim", true);
}

// 重命名动画目录：/gifs/<old> → /gifs/<new>（仅同目录内改名，不跨目录）
// 名称允许中文等 UTF-8 字符（SD 上本来就有中文文件夹名且能正常播放），
// 只拒绝路径分隔符/FAT 非法字符/控制字符，避免路径穿越或生成坏名字。
void TelemetryServer::_renameAnim(const String& oldName, const String& newName) {
  auto validName = [](const String& n) {
    if (n.length() == 0 || n.length() > 64) return false;   // 按 UTF-8 字节数限制（中文≈3字节/字）
    if (n == "." || n == "..") return false;
    if (n.endsWith(".") || n.endsWith(" ")) return false;  // Windows/FAT 尾部规则
    for (unsigned i = 0; i < n.length(); i++) {
      char c = n[i];
      if ((unsigned char)c < 0x20) return false;            // 控制字符
      if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
          c == '"' || c == '<' || c == '>' || c == '|') return false;  // FAT 非法字符
    }
    return true;
  };
  if (!validName(oldName) || !validName(newName)) {
    _ack("rename_anim", false);
    return;
  }
  String src = String(ANIM_ROOT_DIR) + "/" + oldName;
  String dst = String(ANIM_ROOT_DIR) + "/" + newName;
  if (!SD.exists(src) || SD.exists(dst)) {
    _ack("rename_anim", false);       // 源不存在 / 目标已存在（重名）
    return;
  }
  showBusy("RENAMING...");            // 重命名+重扫可能耗时，先盖全屏提示
  uint32_t t0 = millis();
  Serial.println("[Telemetry] rename: start " + src + " -> " + dst);
  if (!SD.rename(src.c_str(), dst.c_str())) {
    Serial.println("[Telemetry] rename FAILED (" + String(millis() - t0) + "ms): " + src + " -> " + dst);
    hideBusy();
    _ack("rename_anim", false);
    return;
  }
  Serial.println("[Telemetry] rename ok (" + String(millis() - t0) + "ms): " + src + " -> " + dst);
  t0 = millis();
  animMgr.begin();                    // 路径已变，重新扫描
  // 栈水位：若剩余栈极小(<~200字)说明 rename 调用链把 loopTask 栈快压爆了（栈溢出也会重启）
  Serial.printf("[Telemetry] begin() done (%lums), loop stack left=%lu words\n",
                (unsigned long)(millis() - t0),
                (unsigned long)uxTaskGetStackHighWaterMark(nullptr));
  hideBusy();                         // 完成后恢复画面（动画自动重画）
  _ack("rename_anim", true);
}

// ---------------------------------------------------------------------------
// 组装并发送状态 JSON（与上位机 TelemetryClient 的 StatusData 一一对应）
// ---------------------------------------------------------------------------
void TelemetryServer::_sendStatus() {
  if (!_client || !_client.connected()) return;

  // 网络速率：按“距上次统计的时长”实时折算（自适应用户设置的刷新频率）。
  // 之前用固定 1s 内部 tick：刷新间隔 >1s 时，get_status 响应里带的永远是
  // “上一个空窗口”的速率 → 上位机面板上下行恒显示 0。
  // 改为收到 get_status 时按实际间隔算平均（窗口含上次响应以来的全部流量），
  // 任何刷新频率下都能反映最近一轮遥测连接的真实负载。
  uint32_t now = millis();
  uint32_t dt = now - _lastRateAt;
  if (dt == 0) dt = 1;
  _uploadBps   = (uint32_t)((uint64_t)_windowTx * 1000u / dt);
  _downloadBps = (uint32_t)((uint64_t)_windowRx * 1000u / dt);
  _windowTx = _windowRx = 0;
  _lastRateAt = now;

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
    case APP_EMOJI:  j += "emoji"; break;
    case APP_CLOCK:  j += "clock"; break;
    case APP_SENSOR: j += "sensor"; break;
    default:         j += "auto";  break;
  }
  j += "\",\"led\":\"";
  switch (appControl.ledStyle) {       // 当前灯效
    case LED_RAINBOW:    j += "rainbow";    break;
    case LED_WHITE_FADE: j += "white_fade"; break;
    case LED_OFF:        j += "off";        break;
    default:             j += "default";    break;
  }
  j += "\",\"brightness\":";
  j += String(appControl.brightness);
  j += ",\"uptime_ms\":";
  j += String((unsigned long)millis());
  j += ",\"local_ip\":\"";
  j += effIP().toString();
  j += "\",\"ap\":";
  j += (WiFi.getMode() & WIFI_AP) ? "true" : "false";
  j += "}";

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
  _totalTx   += s.length() + 1;              // 累计网络流量
}
