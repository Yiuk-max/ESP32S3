// LCDManager.cpp
#include <Arduino.h>

#include "LCDManager.h"
#include "config.h"

LCDManager lcd;   // 全局实例定义

void LCDManager::begin() {
  // 必须先 init 屏幕，再配置背光 PWM！
  // TFT_eSPI 的 init() 发现 User_Setup 里定义了 TFT_BL=48、TFT_BACKLIGHT_ON=HIGH 时，
  // 会执行 pinMode(48, OUTPUT); digitalWrite(48, HIGH)，把背光强制拉到 100%，
  // 同时覆盖之前 ledcAttach 建立的 PWM 引脚路由 —— 这就是之前调亮度没反应的原因。
  tft.init();
  // 屏幕方向由 config.h 的 LCD_ROTATION 控制（1 = 横屏 320x172）
  tft.setRotation(LCD_ROTATION);
  tft.fillScreen(TFT_BLACK);

  // 最后接管背光：ledcAttach 重新把 LEDC 信号路由到 GPIO48，
  // 之后的 ledcWrite 才能真正控制亮度（0~255）。
  ledcAttach(TFT_BL_PIN, LCD_BL_FREQ_HZ, LCD_BL_RES_BITS);
  setBrightness(_brightness);   // 应用 config.h 的 LCD_BRIGHTNESS 默认亮度
}

// 0~255 → duty 0~(2^RES-1)。0 会熄灭背光（黑屏），255 = 等效原来 digitalWrite(HIGH)
void LCDManager::setBrightness(uint8_t level) {
  _brightness = level;
  uint32_t maxDuty = (1u << LCD_BL_RES_BITS) - 1;
  uint32_t duty = (uint32_t)level * maxDuty / 255u;
  ledcWrite(TFT_BL_PIN, duty);
  Serial.printf("[LCD] 背光亮度=%u/255 (duty=%u/%u)\n", level, duty, maxDuty);
}

void LCDManager::startWrite() {
  tft.startWrite();
}

void LCDManager::endWrite() {
  tft.endWrite();
}

void LCDManager::fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color) {
  tft.fillRect(x, y, w, h, color);
}

void LCDManager::drawVLine(int32_t x, int32_t y, int32_t h, uint16_t color) {
  tft.drawFastVLine(x, y, h, color);
}

void LCDManager::drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t color) {
  tft.drawLine(x0, y0, x1, y1, color);
}

void LCDManager::drawPixel(int32_t x, int32_t y, uint16_t color) {
  tft.drawPixel(x, y, color);
}

void LCDManager::fillScreen(uint16_t color) {
  tft.fillScreen(color);
}

void LCDManager::fillCircle(int32_t x, int32_t y, int32_t r, uint16_t color) {
  tft.fillCircle(x, y, r, color);
}

void LCDManager::drawTextCentered(const char* s, int16_t y, uint8_t size, uint16_t color, uint8_t font) {
  tft.setTextDatum(MC_DATUM);
  tft.setTextFont(font);
  tft.setTextSize(size);
  tft.setTextColor(color);

  // 只擦这行文字占的矩形区域(背景色)，再画新文字：
  // 对比整屏 fillScreen，只有变化区域重绘，不闪屏
  int16_t fh;
  switch (font) {                       // TFT_eSPI 内置位图字体高度
    case 2:  fh = 16; break;            // font2: 16px 高
    case 4:  fh = 26; break;            // font4: 26px 高
    case 6:  fh = 48; break;            // font6: 48px 高
    case 7:  fh = 48; break;            // font7: 7段数码 48px 高
    case 8:  fh = 75; break;            // font8: 75px 高
    default: fh = 8;  break;            // font1(GLCD): 8px 高
  }
  fh *= size;

  int16_t cx = tft.width() / 2;
  int16_t tw = tft.textWidth(s);        // 当前字体/字号下的字符串像素宽度
  tft.fillRect(cx - tw / 2 - 2, y - fh / 2 - 2, tw + 4, fh + 4, FRAME_BG_RGB565);

  tft.drawString(s, cx, y);

  tft.setTextDatum(TL_DATUM);
  tft.setTextSize(1);
}

int16_t LCDManager::textWidth(const char* s, uint8_t size, uint8_t font) {
  tft.setTextFont(font);
  tft.setTextSize(size);
  return tft.textWidth(s);
}

// 不擦背景，直接以 (cx, y) 为中心画文字（时钟分槽重绘时由调用方擦对应槽位）
void LCDManager::drawTextAt(const char* s, int16_t cx, int16_t y, uint8_t size, uint16_t color, uint8_t font) {
  tft.setTextDatum(MC_DATUM);
  tft.setTextFont(font);
  tft.setTextSize(size);
  tft.setTextColor(color);
  tft.drawString(s, cx, y);
  tft.setTextDatum(TL_DATUM);
  tft.setTextSize(1);
}

// 左上对齐文字（传感器面板用）：以 (x,y) 为左上角绘制，不擦背景
void LCDManager::drawTextTopLeft(const char* s, int16_t x, int16_t y, uint8_t size, uint16_t color, uint8_t font) {
  tft.setTextDatum(TL_DATUM);
  tft.setTextFont(font);
  tft.setTextSize(size);
  tft.setTextColor(color);
  tft.drawString(s, x, y);
  tft.setTextDatum(TL_DATUM);
  tft.setTextSize(1);
}

void LCDManager::pushLine(int32_t x, int32_t y, int32_t w, uint16_t* data) {
  tft.pushImage(x, y, w, 1, data);
}

void LCDManager::drawMessage(const char* line1, const char* line2) {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextSize(2);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(line1, tft.width() / 2, tft.height() / 2 - 20);
  if (line2) {
    tft.setTextSize(1);
    tft.drawString(line2, tft.width() / 2, tft.height() / 2 + 12);
  }
  tft.setTextDatum(TL_DATUM);
  tft.setTextSize(1);
}
