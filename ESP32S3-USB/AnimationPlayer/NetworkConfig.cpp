// NetworkConfig.cpp — 网络配置持久化实现
#include <Arduino.h>
#include <SD.h>

#include "NetworkConfig.h"

WifiCred wifiConfigs[WIFI_CONFIG_MAX];
int      wifiConfigCount = 0;

#define WIFI_CONFIG_PATH "/wifi_config.json"
#define WIFI_CONFIG_TMP  "/wifi_config.json.tmp"

// ---------------------------------------------------------------------------
// JSON 字符串转义/还原（密码可能含引号/反斜杠等）
// ---------------------------------------------------------------------------
static String jsonEscape(const String& s) {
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
      default:
        if ((unsigned char)c < 0x20) {
          char buf[8];
          snprintf(buf, sizeof buf, "\\u%04x", (unsigned char)c);
          out += buf;
        } else {
          out += c;             // 含中文等 UTF-8 多字节，原样保留
        }
    }
  }
  return out;
}

// 从 start 起的 ":" 之后取一个引号字符串值（还原转义）；找不到返回 false
static bool nextQuoted(const String& line, int start, String& out) {
  int c = line.indexOf(':', start);
  if (c < 0) return false;
  int a = c + 1;
  while (a < (int)line.length() && (line[a] == ' ' || line[a] == '\t')) a++;
  if (a >= (int)line.length() || line[a] != '"') return false;
  a++;
  out = "";
  while (a < (int)line.length()) {
    char ch = line[a++];
    if (ch == '"') return true;
    if (ch == '\\' && a < (int)line.length()) {
      char e = line[a++];
      switch (e) {
        case 'n':  out += '\n'; break;
        case 'r':  out += '\r'; break;
        case 't':  out += '\t'; break;
        case '"':  out += '"';  break;
        case '\\': out += '\\'; break;
        default:   out += '\\'; out += e; break;
      }
    } else {
      out += ch;
    }
  }
  return true;   // 没读到闭合引号也返回已收集内容（防御）
}

// ---------------------------------------------------------------------------
// 原子写文件：先 .tmp 再改名（FAT 改名到已存在目标会失败，先删旧）
// ---------------------------------------------------------------------------
static void writeFile(const String& content) {
  File f = SD.open(WIFI_CONFIG_TMP, FILE_WRITE);
  if (!f) {
    Serial.println("[Net] 写入配置失败（无法打开临时文件）");
    return;
  }
  f.print(content);
  f.close();

  SD.remove(WIFI_CONFIG_PATH);
  if (SD.rename(WIFI_CONFIG_TMP, WIFI_CONFIG_PATH)) {
    Serial.println("[Net] 已保存 /wifi_config.json");
  } else {
    Serial.println("[Net] 保存失败（改名错误）");
  }
}

// ---------------------------------------------------------------------------
// 初始化：SD 初始化后调用
//   不存在 → 用 config.h 的 WIFI_DEFAULT_*（非空）创建，仅首次；
//   存在   → 解析 {"networks":[{"ssid":..,"pass":..},...]} 到 wifiConfigs[]
// ---------------------------------------------------------------------------
void wifiConfigInit() {
  wifiConfigCount = 0;
  for (int i = 0; i < WIFI_CONFIG_MAX; i++) {
    wifiConfigs[i].ssid = "";
    wifiConfigs[i].pass = "";
  }

  File f = SD.open(WIFI_CONFIG_PATH, FILE_READ);
  if (!f) {
    // 首次创建：用开发/出厂默认填充（仅第一次；之后一切以文件为准）
#ifdef WIFI_DEFAULT_SSID_1
    if (strlen(WIFI_DEFAULT_SSID_1) > 0 && wifiConfigCount < WIFI_CONFIG_MAX) {
      wifiConfigs[wifiConfigCount].ssid = WIFI_DEFAULT_SSID_1;
      wifiConfigs[wifiConfigCount].pass = WIFI_DEFAULT_PASS_1;
      wifiConfigCount++;
    }
#endif
#ifdef WIFI_DEFAULT_SSID_2
    if (strlen(WIFI_DEFAULT_SSID_2) > 0 && wifiConfigCount < WIFI_CONFIG_MAX) {
      wifiConfigs[wifiConfigCount].ssid = WIFI_DEFAULT_SSID_2;
      wifiConfigs[wifiConfigCount].pass = WIFI_DEFAULT_PASS_2;
      wifiConfigCount++;
    }
#endif
    wifiConfigSave();
    Serial.printf("[Net] 未找到配置文件，已用默认创建（%d 个网络）\n", wifiConfigCount);
    return;
  }

  String content = f.readString();
  f.close();

  // 逐组解析 {"ssid":..,"pass":..}（文件内顺序 = 连接优先级）
  int pos = 0;
  while (pos < (int)content.length() && wifiConfigCount < WIFI_CONFIG_MAX) {
    int si = content.indexOf("\"ssid\"", pos);
    if (si < 0) break;
    String ssid;
    nextQuoted(content, si + 6, ssid);
    int pi = content.indexOf("\"pass\"", si + 6);
    if (pi < 0) break;
    String pass;
    nextQuoted(content, pi + 6, pass);
    if (ssid.length() > 0) {
      wifiConfigs[wifiConfigCount].ssid = ssid;
      wifiConfigs[wifiConfigCount].pass = pass;
      wifiConfigCount++;
      Serial.printf("[Net] 已加载网络: %s\n", ssid.c_str());
    }
    pos = si + 6;   // 继续找下一组
  }
  Serial.printf("[Net] 共 %d 个网络配置\n", wifiConfigCount);
}

// ---------------------------------------------------------------------------
// 保存：上位机 add/clear 后调用，写回 /wifi_config.json
// ---------------------------------------------------------------------------
void wifiConfigSave() {
  String j = "{\"networks\":[";
  for (int i = 0; i < wifiConfigCount; i++) {
    if (i) j += ",";
    j += "{\"ssid\":\"" + jsonEscape(wifiConfigs[i].ssid) +
         "\",\"pass\":\"" + jsonEscape(wifiConfigs[i].pass) + "\"}";
  }
  j += "]}";
  writeFile(j);
}

// ---------------------------------------------------------------------------
// 添加/更新一个网络（同名 SSID 覆盖密码）；超过上限返回 false
// ---------------------------------------------------------------------------
bool wifiConfigAdd(const String& ssid, const String& pass) {
  String s = ssid;
  s.trim();
  if (s.length() == 0 || s.length() > 32) return false;   // SSID 空/超长非法
  if (pass.length() > 63) return false;                   // WPA2 密码最多 63 字节

  for (int i = 0; i < wifiConfigCount; i++) {
    if (wifiConfigs[i].ssid == s) {   // 已存在：更新密码
      wifiConfigs[i].pass = pass;
      wifiConfigSave();
      return true;
    }
  }
  if (wifiConfigCount >= WIFI_CONFIG_MAX) return false;   // 已满（最多 3 个）
  wifiConfigs[wifiConfigCount].ssid = s;
  wifiConfigs[wifiConfigCount].pass = pass;
  wifiConfigCount++;
  wifiConfigSave();
  return true;
}

// ---------------------------------------------------------------------------
// 清空全部（上位机“清除网络配置”后调用；清除后 ClockManager 会进入配网模式）
// ---------------------------------------------------------------------------
void wifiConfigClear() {
  wifiConfigCount = 0;
  for (int i = 0; i < WIFI_CONFIG_MAX; i++) {
    wifiConfigs[i].ssid = "";
    wifiConfigs[i].pass = "";
  }
  wifiConfigSave();
}

// ---------------------------------------------------------------------------
// 删除指定 SSID 的网络配置（配网页每行“删除”按钮）；返回 true 表示确实删掉了
// ---------------------------------------------------------------------------
bool wifiConfigRemove(const String& ssid) {
  String s = ssid;
  s.trim();
  if (s.length() == 0) return false;
  for (int i = 0; i < wifiConfigCount; i++) {
    if (wifiConfigs[i].ssid == s) {
      // 数组前移（保持剩余配置顺序 = 连接优先级）
      for (int j = i; j < wifiConfigCount - 1; j++) {
        wifiConfigs[j].ssid = wifiConfigs[j + 1].ssid;
        wifiConfigs[j].pass = wifiConfigs[j + 1].pass;
      }
      wifiConfigCount--;
      wifiConfigs[wifiConfigCount].ssid = "";
      wifiConfigs[wifiConfigCount].pass = "";
      wifiConfigSave();
      return true;
    }
  }
  return false;
}
