// AIConfig.cpp
#include <Arduino.h>
#include <SD.h>

#include "AIConfig.h"

AIConfig aiConfig;

#define AI_CONFIG_PATH "/ai_config.json"
#define AI_CONFIG_TMP  "/ai_config.json.tmp"

// ---------------------------------------------------------------------------
// 极简 JSON 字符串转义/还原（人格提示词可能含引号/换行，不能裸拼接）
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

// 读取 "key":"value" 的字符串值并还原转义；key 不存在返回 false
static bool extractString(const String& line, const char* key, String& out) {
  String k = String("\"") + key + "\"";
  int i = line.indexOf(k);
  if (i < 0) return false;
  int c = line.indexOf(':', i);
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

// 读取裸值 "key":true/false/123 → 读到 , 或 } 为止
static String extractBare(const String& line, const char* key) {
  String k = String("\"") + key + "\"";
  int i = line.indexOf(k);
  if (i < 0) return "";
  int c = line.indexOf(':', i);
  if (c < 0) return "";
  int a = c + 1;
  while (a < (int)line.length() && (line[a] == ' ' || line[a] == '\t')) a++;
  int b = a;
  while (b < (int)line.length() && line[b] != ',' && line[b] != '}' && line[b] != '\n') b++;
  return line.substring(a, b);
}

// ---------------------------------------------------------------------------
// 原子写文件：先 .tmp 再改名（FAT 改名到已存在目标会失败，先删旧）
// ---------------------------------------------------------------------------
static void writeFile(const String& content) {
  File f = SD.open(AI_CONFIG_TMP, FILE_WRITE);
  if (!f) {
    Serial.println("[AI] 写入配置失败（无法打开临时文件）");
    return;
  }
  f.print(content);
  f.close();

  SD.remove(AI_CONFIG_PATH);
  if (SD.rename(AI_CONFIG_TMP, AI_CONFIG_PATH)) {
    Serial.println("[AI] 已保存 /ai_config.json");
  } else {
    Serial.println("[AI] 保存失败（改名错误）");
  }
}

// ---------------------------------------------------------------------------
// 初始化：SD 初始化后调用。不存在 → 写默认；存在 → 解析应用到 aiConfig
// ---------------------------------------------------------------------------
void aiConfigInit() {
  File f = SD.open(AI_CONFIG_PATH, FILE_READ);
  if (!f) {
    aiConfigSave();
    Serial.println("[AI] 未找到配置文件，已创建默认 /ai_config.json");
    return;
  }
  String content = f.readString();
  f.close();

  String s;
  String v;

  if (extractString(content, "vendor", s) && s.length()) aiConfig.vendor = s;
  if (extractString(content, "base_url", s) && s.length()) aiConfig.baseUrl = s;
  if (extractString(content, "model", s) && s.length()) aiConfig.model = s;
  if (extractString(content, "api_key", s) && s.length()) aiConfig.apiKey = s;
  if (extractString(content, "system_prompt", s)) aiConfig.systemPrompt = s;

  v = extractBare(content, "enabled");
  if (v == "true")  aiConfig.enabled = true;
  if (v == "false") aiConfig.enabled = false;

  Serial.printf("[AI] 已加载配置: enabled=%d, vendor=%s, model=%s, api_key=%s\n",
                aiConfig.enabled, aiConfig.vendor.c_str(), aiConfig.model.c_str(),
                aiConfig.apiKey.length() ? "已设置" : "未设置");
}

// ---------------------------------------------------------------------------
// 保存：上位机 set_ai_config 后调用，写回 /ai_config.json
// ---------------------------------------------------------------------------
void aiConfigSave() {
  String j = "{\"enabled\":";
  j += aiConfig.enabled ? "true" : "false";
  j += ",\"vendor\":\"" + jsonEscape(aiConfig.vendor) + "\"";
  j += ",\"base_url\":\"" + jsonEscape(aiConfig.baseUrl) + "\"";
  j += ",\"model\":\"" + jsonEscape(aiConfig.model) + "\"";
  j += ",\"api_key\":\"" + jsonEscape(aiConfig.apiKey) + "\"";
  j += ",\"system_prompt\":\"" + jsonEscape(aiConfig.systemPrompt) + "\"}";
  writeFile(j);
}

// ---------------------------------------------------------------------------
// 解析 set_ai_config：{"cmd":"set_ai_config","enabled":..,"vendor":"..",
//                      "base_url":"..","model":"..","api_key":".."(可选),"system_prompt":".."}
// api_key 字段缺失或为空 → 保留原 key（上位机没改就不传）
// ---------------------------------------------------------------------------
bool aiConfigApplyFromJson(const String& line) {
  String v = extractBare(line, "enabled");
  if (v == "true")  aiConfig.enabled = true;
  if (v == "false") aiConfig.enabled = false;

  String s;
  if (extractString(line, "vendor", s) && s.length()) aiConfig.vendor = s;
  if (extractString(line, "base_url", s) && s.length()) aiConfig.baseUrl = s;
  if (extractString(line, "model", s) && s.length()) aiConfig.model = s;

  if (extractString(line, "api_key", s)) {
    if (s.length()) aiConfig.apiKey = s;   // 空 → 保留原 key
  }

  if (extractString(line, "system_prompt", s)) {
    aiConfig.systemPrompt = s;             // 可为空（清空人格）
  }

  aiConfigSave();
  return true;
}

// ---------------------------------------------------------------------------
// get_ai_config 的 config 段（回传明文 api_key：Key 存板子，上位机聊天页直接使用；
// 同时保留 api_key_set/api_key_masked 供“设置 → AI 设置”页显示掩码状态）
// ---------------------------------------------------------------------------
String aiConfigToJson() {
  String j = "{\"enabled\":";
  j += aiConfig.enabled ? "true" : "false";
  j += ",\"vendor\":\"" + jsonEscape(aiConfig.vendor) + "\"";
  j += ",\"base_url\":\"" + jsonEscape(aiConfig.baseUrl) + "\"";
  j += ",\"model\":\"" + jsonEscape(aiConfig.model) + "\"";
  j += ",\"api_key\":\"" + jsonEscape(aiConfig.apiKey) + "\"";   // 明文
  j += ",\"api_key_set\":";
  j += aiConfig.apiKey.length() ? "true" : "false";
  j += ",\"api_key_masked\":\"";
  if (aiConfig.apiKey.length() == 0) {
    j += "";
  } else if (aiConfig.apiKey.length() <= 8) {
    j += "****";
  } else {
    j += jsonEscape(aiConfig.apiKey.substring(0, 4) + "****" +
                    aiConfig.apiKey.substring(aiConfig.apiKey.length() - 4));
  }
  j += "\",\"system_prompt\":\"" + jsonEscape(aiConfig.systemPrompt) + "\"}";
  return j;
}
