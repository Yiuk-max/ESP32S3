// SensorPanel.cpp
#include <WiFi.h>

#include "SensorPanel.h"
#include "LCDManager.h"

SensorPanel sensorPanel;   // 全局实例定义

static int smallTextWidth(const char* s);   // 前置声明（小号文字宽度，含 °· 自绘图元）

// 截断显示名到 maxChars（GLCD font1 6px/字）。ASCII 名直接截断；
// 若 len 落在 UTF-8 多字节序列中间，回退到上一个字符起点，避免半个汉字/°。
static void capName(char* out, size_t n, const char* src, int maxChars) {
  int len = 0;
  while (len < maxChars && src[len] && len < (int)n - 1) len++;
  while (len > 0 && (src[len] & 0xC0) == 0x80) len--;
  memcpy(out, src, len);
  out[len] = 0;
}

// ---------------------------------------------------------------------------
// 槽位键 → 索引
// ---------------------------------------------------------------------------
int SensorPanel::_slotIndex(const String& key) {
  if (key == "cpu")  return 0;
  if (key == "gpu")  return 1;
  if (key == "ram")  return 2;
  if (key == "disk") return 3;
  return -1;
}

// 从一段 JSON 对象文本里取 "key":value（字符串或裸数字），与 TelemetryServer 同思路
static bool extractKeyFrom(const String& seg, const char* key, String& out) {
  String k = String("\"") + key + "\"";
  int i = seg.indexOf(k);
  if (i < 0) return false;
  int c = seg.indexOf(':', i);
  if (c < 0) return false;
  int a = c + 1;
  while (a < (int)seg.length() && (seg[a] == ' ' || seg[a] == '\t')) a++;
  if (a >= (int)seg.length()) return false;
  if (seg[a] == '"') {                          // 字符串值 "key":"value"
    int b = seg.indexOf('"', a + 1);
    if (b <= a) return false;
    out = seg.substring(a + 1, b);
    return true;
  }
  int b = a;                                    // 数字/裸值 → 读到 , 或 } 为止
  while (b < (int)seg.length() && seg[b] != ',' && seg[b] != '}' && seg[b] != '\n') b++;
  out = seg.substring(a, b);
  return true;
}

// ---------------------------------------------------------------------------
// 解析上位机 sensor_batch：
//   {"cmd":"sensor_batch","items":[
//     {"k":"cpu","v":65.0,"u":"%","min":0,"max":100,"s":"3.9 GHz · 62°C","n":"CPU Core #1 Load"},
//     ... ]}
// 槽位按 k 键映射；本次 batch 未出现的槽位 = 上位机取消指派 → 清空
// ---------------------------------------------------------------------------
void SensorPanel::applyBatch(const String& json) {
  int i = json.indexOf("\"items\"");
  if (i < 0) return;
  int c = json.indexOf(':', i);
  if (c < 0) return;
  int a = json.indexOf('[', c);
  if (a < 0) return;
  int b = json.lastIndexOf(']');       // items 数组结尾（取最后一个 ]，防 s 里出现 ]）
  if (b <= a) return;

  bool seen[4] = {false, false, false, false};
  String arr = json.substring(a + 1, b);

  int pos = 0;
  while (pos < (int)arr.length()) {
    int ob = arr.indexOf('{', pos);
    if (ob < 0) break;
    int oe = arr.indexOf('}', ob);
    if (oe < 0) break;
    String seg = arr.substring(ob + 1, oe);

    String key, val, unit, minS, maxS, sub, name;
    extractKeyFrom(seg, "k", key);
    extractKeyFrom(seg, "v", val);
    extractKeyFrom(seg, "u", unit);
    extractKeyFrom(seg, "min", minS);
    extractKeyFrom(seg, "max", maxS);
    extractKeyFrom(seg, "s", sub);
    extractKeyFrom(seg, "n", name);

    int idx = _slotIndex(key);
    if (idx >= 0 && val.length() > 0) {
      SensorRow& r = _rows[idx];
      r.valid = true;
      r.value = val.toFloat();
      r.unit[0] = 0;                                // 先清空，防止上次的残留
      strncpy(r.unit, unit.c_str(), sizeof(r.unit) - 1);
      r.unit[sizeof(r.unit) - 1] = 0;
      r.name[0] = 0;
      strncpy(r.name, name.c_str(), sizeof(r.name) - 1);
      r.name[sizeof(r.name) - 1] = 0;
      r.minV = minS.toFloat();
      r.maxV = maxS.toFloat();
      if (r.maxV <= r.minV) r.maxV = r.minV + 1;     // 防除零（进度条/折线）
      r.sub[0] = 0;
      strncpy(r.sub, sub.c_str(), sizeof(r.sub) - 1);
      r.sub[sizeof(r.sub) - 1] = 0;
      _pushHistory(r);
      r.dirty = true;
      seen[idx] = true;
    }
    pos = oe + 1;
  }

  // 未出现在 batch 里的槽位 = 上位机已取消指派 → 清空显示
  for (int k = 0; k < 4; k++) {
    if (!seen[k] && (_rows[k].valid || _rows[k].points > 0)) {
      _rows[k] = SensorRow();
      _rows[k].dirty = true;
    }
  }
}

// ---------------------------------------------------------------------------
// 清空全部槽位（sensor_clear 指令）
// ---------------------------------------------------------------------------
void SensorPanel::clear() {
  for (int k = 0; k < 4; k++) {
    if (_rows[k].valid || _rows[k].points > 0) {
      _rows[k] = SensorRow();
      _rows[k].dirty = true;
    }
  }
}

// ---------------------------------------------------------------------------
// 历史推进（滚动窗口 SENSOR_HISTORY 点）
// ---------------------------------------------------------------------------
void SensorPanel::_pushHistory(SensorRow& r) {
  if (r.points < SENSOR_HISTORY) {
    r.history[r.points++] = r.value;
  } else {
    memmove(r.history, r.history + 1, (SENSOR_HISTORY - 1) * sizeof(float));
    r.history[SENSOR_HISTORY - 1] = r.value;
  }
}

// 数值格式化，与上位机 formatValue 一致：
//   %  → 整数百分比 "65%"；否则整数不带小数 / 非整数 1 位小数，再拼 " 单位"
void SensorPanel::_formatValue(char* out, size_t n, float v, const char* unit) const {
  if (strcmp(unit, "%") == 0) {
    snprintf(out, n, "%.0f%%", v);
    return;
  }
  if (fabsf(v - roundf(v)) < 0.05f) snprintf(out, n, "%.0f", v);
  else snprintf(out, n, "%.1f", v);
  if (unit && *unit) {
    size_t len = strlen(out);
    if (len + 1 < n) { out[len++] = ' '; out[len] = 0; }
    strncat(out, unit, n - strlen(out) - 1);
  }
}

// ---------------------------------------------------------------------------
// 重绘入口：主循环每 SENSOR_UPDATE_MS 调用一次
//   - 整屏重画（切回本模式/首次）：画框架 + 全部槽位
//   - 增量：只重画 dirty 槽位 + 底栏（ip/wifi 每帧刷新）
// ---------------------------------------------------------------------------
void SensorPanel::draw() {
  if (_fullRedraw) {
    _fullRedraw = false;
    lcd.fillScreen(SENSOR_BG_RGB565);
    _drawFrame();
    for (int k = 0; k < 4; k++) _rows[k].dirty = true;
  }

  for (int k = 0; k < 4; k++) {
    if (_rows[k].dirty) {
      _rows[k].dirty = false;
      if (k == 0) _drawCpu();
      else        _drawRight(k);
    }
  }
  _drawBottomBar();   // 便宜：每帧刷新 ip/wifi 状态
}

void SensorPanel::requestFullRedraw() {
  _fullRedraw = true;
}

// ---------------------------------------------------------------------------
// 静态框架：顶栏 / 左右分隔线 / 底栏分隔线（只在整屏重画时画一次）
// ---------------------------------------------------------------------------
void SensorPanel::_drawFrame() {
  // 顶栏
  lcd.fillRect(0, 0, lcd.width(), SP_TOP_H, SENSOR_TOP_BG_RGB565);
  lcd.drawLine(0, SP_TOP_H - 1, lcd.width() - 1, SP_TOP_H - 1, SENSOR_LINE_RGB565);
  lcd.drawTextTopLeft("ESP32 SENSOR PANEL", 6, 4, 1, SENSOR_DIM_RGB565, 1);

  // 左右分隔竖线（CPU 面板与右侧三块之间）
  lcd.drawLine(SP_DIV_X, SP_TOP_H, SP_DIV_X, SP_BOTTOM_Y - 1, SENSOR_LINE_RGB565);

  // 底栏分隔线
  lcd.drawLine(0, SP_BOTTOM_Y, lcd.width() - 1, SP_BOTTOM_Y, SENSOR_LINE_RGB565);
}

// ---------------------------------------------------------------------------
// 左 CPU 大面板：标题 / 大字数值 / 信息行 / 底部折线
// ---------------------------------------------------------------------------
void SensorPanel::_drawCpu() {
  SensorRow& r = _rows[0];
  // 清掉整块旧内容（含上次标题/大字/折线）
  lcd.fillRect(0, SP_TOP_H, SP_CPU_W, SP_BOTTOM_Y - SP_TOP_H, SENSOR_BG_RGB565);

  // 标题（已指派时显示上位机推的传感器名，未指派/未到数据显示默认 CPU LOAD）
  char title[20];
  capName(title, sizeof title, r.name[0] ? r.name : "CPU LOAD", SP_NAME_MAX_CPU);
  lcd.drawTextTopLeft(title, 6, 21, 1, SENSOR_ACCENT_RGB565, 1);

  // 大字数值（font2 12pt ×2 ≈ 32px 高，垂直中心 y=59）
  char vtxt[16];
  if (r.valid) _formatValue(vtxt, sizeof vtxt, r.value, r.unit);
  else strcpy(vtxt, "--");
  _drawBigText(SP_CPU_W / 2, 59, vtxt, SENSOR_TEXT_RGB565);

  // 信息行（附加信息，支持 ° ·）
  _drawSmallTextCentered(SP_CPU_W / 2, 95, r.valid ? r.sub : "--", SENSOR_DIM_RGB565);

  // 底部折线
  _drawSparkline(6, 112, 94, 38, r, SENSOR_ACCENT_RGB565);
}

// ---------------------------------------------------------------------------
// 右侧一块：名称/数值 一行 + 进度条(末端小趋势线) 一行
// ---------------------------------------------------------------------------
void SensorPanel::_drawRight(int i) {
  static const char* names[4] = { "CPU LOAD", "GPU", "RAM", "DISK" };
  SensorRow& r = _rows[i];
  const int16_t top = SP_SLOT_Y0 + (i - 1) * SP_SLOT_GAP;   // i=1,2,3 → 20/71/122

  // 清掉该槽旧内容
  lcd.fillRect(SP_SLOT_X, top, SP_SLOT_W, SP_SLOT_H + 2, SENSOR_BG_RGB565);

  // 第一行：名称在左（已指派显示传感器名，截断防挤到右侧数值），数值+附加信息在右（font1 7px，行高 15 → 文字 y=top+4）
  char title[20];
  capName(title, sizeof title, r.name[0] ? r.name : names[i], SP_NAME_MAX_SIDE);
  lcd.drawTextTopLeft(title, SP_SLOT_X, top + 4, 1, SENSOR_TEXT_RGB565, 1);

  char line[56];
  if (r.valid) {
    char vtxt[16];
    _formatValue(vtxt, sizeof vtxt, r.value, r.unit);
    snprintf(line, sizeof line, "%s   %s", vtxt, r.sub);
  } else {
    strcpy(line, "--");
  }
  _drawSmallText(SP_RIGHT_EDGE - smallTextWidth(line), top + 4, line, SENSOR_TEXT_RGB565);

  // 第二行：进度条（宽 164，右端留 48 给趋势线）
  float ratio = 0.0f;
  if (r.valid && r.maxV > r.minV) {
    ratio = (r.value - r.minV) / (r.maxV - r.minV);
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
  }
  const int16_t barY = top + 19;
  lcd.fillRect(SP_SLOT_X, barY, SP_SLOT_W - 48, 3, SENSOR_BAR_BG_RGB565);
  if (ratio > 0.0f)
    lcd.fillRect(SP_SLOT_X, barY, (int16_t)((SP_SLOT_W - 48) * ratio), 3, SENSOR_ACCENT_RGB565);

  // 末端小趋势线
  _drawSparkline(SP_SLOT_X + SP_SLOT_W - 42, top + 14, 42, 12, r, SENSOR_ACCENT_RGB565);
}

// ---------------------------------------------------------------------------
// 底栏：IP（中）/ WIFI 连接状态（右）
// ---------------------------------------------------------------------------
void SensorPanel::_drawBottomBar() {
  lcd.fillRect(0, SP_BOTTOM_Y + 1, lcd.width(), lcd.height() - SP_BOTTOM_Y - 1, SENSOR_TOP_BG_RGB565);
  const int16_t ty = SP_BOTTOM_Y + 4;

  // IP 居中（未联网显示 --）
  String ip = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "--";
  _drawSmallTextCentered(lcd.width() / 2, ty, ip.c_str(), SENSOR_DIM_RGB565);

  // WIFI 连接状态（右上角，绿色=已联网）
  const bool on = (WiFi.status() == WL_CONNECTED);
  const char* ws = on ? "WIFI CONNECTED" : "WIFI DISCONNECTED";
  const uint16_t c = on ? SENSOR_GREEN_RGB565 : SENSOR_WIFI_OFF_RGB565;
  _drawSmallText(SP_TAG_RIGHT - smallTextWidth(ws), ty, ws, c);
}

// ---------------------------------------------------------------------------
// 折线图：按量程 [minV,maxV] 归一化，取最近 (w+1) 个点连折线
// ---------------------------------------------------------------------------
void SensorPanel::_drawSparkline(int16_t x, int16_t y, int16_t w, int16_t h,
                                 const SensorRow& r, uint16_t color) {
  lcd.fillRect(x, y, w, h, SENSOR_SPARK_BG_RGB565);
  if (r.points < 2) return;

  float lo = r.minV < r.maxV ? r.minV : r.maxV;
  float hi = r.maxV > r.minV ? r.maxV : r.minV;
  float span = (hi - lo) > 0.0001f ? (hi - lo) : 1.0f;

  int start = r.points > (w + 1) ? r.points - (w + 1) : 0;   // 只画最近能放下的点数
  int n = r.points - start;
  int16_t px = x, py = y + h - 1;
  for (int k = 0; k < n; k++) {
    float v = r.history[start + k];
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    int16_t nx = x + (int16_t)((float)w * k / (n - 1));
    int16_t ny = y + h - 1 - (int16_t)((v - lo) / span * (h - 1));
    if (k > 0) lcd.drawLine(px, py, nx, ny, color);
    px = nx;
    py = ny;
  }
}

// ---------------------------------------------------------------------------
// 小号文字：GLCD font1 size1（7px 高，字符宽 6px），逐字符绘制，
// UTF-8 的 °(C2 B0) 与 ·(C2 B7) 用自绘小图形（附加信息行“3.9 GHz · 62°C”会出现）
// ---------------------------------------------------------------------------
static int smallTextWidth(const char* s) {
  int w = 0;
  const unsigned char* p = (const unsigned char*)s;
  while (*p) {
    if (*p == 0xC2 && (p[1] == 0xB0 || p[1] == 0xB7)) { p += 2; w += 5; }
    else if (*p < 0x80) { p++; w += 6; }
    else p++;
  }
  return w;
}

void SensorPanel::_drawSmallText(int16_t x, int16_t y, const char* s, uint16_t color) {
  int16_t cx = x;
  const unsigned char* p = (const unsigned char*)s;
  while (*p) {
    if (*p == 0xC2 && (p[1] == 0xB0 || p[1] == 0xB7)) {
      const bool deg = (p[1] == 0xB0);
      p += 2;
      if (deg) lcd.fillCircle(cx + 2, y + 1, 1, color);      // °：3x3 小圆
      else     lcd.fillRect(cx + 1, y + 3, 2, 2, color);     // ·：2x2 中点
      cx += 5;
    } else if (*p < 0x80) {
      char b[2] = { (char)*p, 0 };
      lcd.drawTextTopLeft(b, cx, y, 1, color, 1);
      p++;
      cx += 6;
    } else {
      p++;                                        // 其它非 ASCII 字节：跳过不渲染
    }
  }
}

void SensorPanel::_drawSmallTextCentered(int16_t cx, int16_t y, const char* s, uint16_t color) {
  _drawSmallText(cx - smallTextWidth(s) / 2, y, s, color);
}

// ---------------------------------------------------------------------------
// 大字数值：font2(FreeSans12pt) ×2 ≈ 32px，水平居中、垂直按 cy 中心对齐。
// font2 只有 ASCII：°(0xC2 0xB0) 直接剥掉（值后附 °C 的场合少见，退化为 "58 C"）
// ---------------------------------------------------------------------------
void SensorPanel::_drawBigText(int16_t cx, int16_t cy, const char* s, uint16_t color) {
  char buf[24];
  size_t j = 0;
  for (const unsigned char* p = (const unsigned char*)s; *p && j < sizeof(buf) - 1; ) {
    if (*p == 0xC2 && p[1] == 0xB0) { p += 2; continue; }   // 剥掉 °
    buf[j++] = (char)*p++;
  }
  buf[j] = 0;

  const int16_t fh = 32;                                // font2 size2 约 32px 高
  lcd.drawTextTopLeft(buf, cx - lcd.textWidth(buf, 2, 2) / 2, cy - fh / 2, 2, color, 2);
}
