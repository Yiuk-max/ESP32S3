// LCDManager.cpp
#include <Arduino.h>

#include "LCDManager.h"
#include "config.h"

LCDManager lcd;   // 全局实例定义

void LCDManager::begin() {
  // 背光必须拉高，否则黑屏（板子手册明确要求）
  pinMode(TFT_BL_PIN, OUTPUT);
  digitalWrite(TFT_BL_PIN, HIGH);

  tft.init();
  // 屏幕方向由 config.h 的 LCD_ROTATION 控制（1 = 横屏 320x172）
  tft.setRotation(LCD_ROTATION);
  tft.fillScreen(TFT_BLACK);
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
