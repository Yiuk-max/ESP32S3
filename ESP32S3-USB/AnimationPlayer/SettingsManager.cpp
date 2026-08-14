// SettingsManager.cpp
#include <Arduino.h>
#include <SD.h>

#include "SettingsManager.h"
#include "AppControl.h"

// 配置文件路径（SD 根目录）
#define CONFIG_PATH "/config.json"
#define CONFIG_TMP  "/config.json.tmp"

// ---------------------------------------------------------------------------
// 极简 JSON 取值（与 TelemetryServer::_extractParam 同一思路）：
// 只处理 {"key":"value"} 这种扁平格式，够配置文件用，不引第三方库。
// ---------------------------------------------------------------------------
static String jsonValue(const String& line, const char* key) {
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

// ---------------------------------------------------------------------------
// 原子写文件：先写 .tmp，再改名成正式名——避免写一半断电留下损坏的配置
// ---------------------------------------------------------------------------
static void writeConfig(const String& content) {
  File f = SD.open(CONFIG_TMP, FILE_WRITE);
  if (!f) {
    Serial.println("[Settings] 写入配置失败（无法打开临时文件）");
    return;
  }
  f.print(content);
  f.close();

  SD.remove(CONFIG_PATH);                          // FAT 改名到已存在文件会失败，先删旧
  if (SD.rename(CONFIG_TMP, CONFIG_PATH)) {
    Serial.println("[Settings] 已保存 /config.json");
  } else {
    Serial.println("[Settings] 保存失败（改名错误）");
  }
}

static const char* modeToStr(AppMode m) {
  switch (m) {
    case APP_EMOJI:  return "emoji";
    case APP_CLOCK:  return "clock";
    case APP_SENSOR: return "sensor";
    default:         return "auto";
  }
}

static const char* ledToStr(LedStyle s) {
  switch (s) {
    case LED_RAINBOW:    return "rainbow";
    case LED_WHITE_FADE: return "white_fade";
    case LED_OFF:        return "off";
    default:             return "default";
  }
}

// ---------------------------------------------------------------------------
// 初始化：系统启动时调用（需在 SD 初始化之后）
//   1) /config.json 不存在 → 创建新文件，填默认参数
//   2) 存在 → 读取解析，应用到 appControl；非法值回退默认并写回纠正
// ---------------------------------------------------------------------------
void settingsInit() {
  File f = SD.open(CONFIG_PATH, FILE_READ);
  if (!f) {
    // 没有配置文件：创建一个新的，填默认参数（默认显示模式=时间屏幕）
    writeConfig(String("{\"mode\":\"clock\",\"led\":\"default\",\"brightness\":") +
                String(LCD_BRIGHTNESS) + "}");
    Serial.println("[Settings] 未找到配置文件，已创建默认 /config.json");
    return;   // appControl 默认值本就是 clock/default，无需再改
  }

  String content = f.readString();
  f.close();

  // ---- 显示模式 ----
  String mode = jsonValue(content, "mode");
  if      (mode == "emoji")  appControl.mode = APP_EMOJI;
  else if (mode == "clock")  appControl.mode = APP_CLOCK;
  else if (mode == "sensor") appControl.mode = APP_SENSOR;
  else if (mode == "auto")   appControl.mode = APP_AUTO;
  else {
    Serial.println("[Settings] 配置里 mode 非法，回退默认");
    appControl.mode = APP_CLOCK;   // 新默认 = 时间屏幕
    settingsSave();                              // 用默认值修正文件
  }

  // ---- 灯效 ----
  String led = jsonValue(content, "led");
  if      (led == "rainbow")    appControl.ledStyle = LED_RAINBOW;
  else if (led == "white_fade") appControl.ledStyle = LED_WHITE_FADE;
  else if (led == "off")        appControl.ledStyle = LED_OFF;
  else if (led == "default")    appControl.ledStyle = LED_DEFAULT;
  else {
    Serial.println("[Settings] 配置里 led 非法，回退默认");
    appControl.ledStyle = LED_DEFAULT;
    settingsSave();
  }

  // ---- 背光亮度（旧配置无该字段则回退默认）----
  String br = jsonValue(content, "brightness");
  int v = br.toInt();
  if (br.length() && v >= 0 && v <= 255) {
    appControl.brightness = (uint8_t)v;
  } else {
    Serial.println("[Settings] 配置里 brightness 非法/缺失，回退默认");
    appControl.brightness = LCD_BRIGHTNESS;
    settingsSave();
  }

  Serial.printf("[Settings] 已加载配置: mode=%s, led=%s, brightness=%u\n",
                modeToStr(appControl.mode), ledToStr(appControl.ledStyle),
                appControl.brightness);
}

// ---------------------------------------------------------------------------
// 保存：上位机通过 set_mode / set_led / set_brightness 修改参数后调用，写回配置文件
// ---------------------------------------------------------------------------
void settingsSave() {
  String j = String("{\"mode\":\"") + modeToStr(appControl.mode) +
             "\",\"led\":\"" + ledToStr(appControl.ledStyle) +
             "\",\"brightness\":" + String(appControl.brightness) + "}";
  writeConfig(j);
}
