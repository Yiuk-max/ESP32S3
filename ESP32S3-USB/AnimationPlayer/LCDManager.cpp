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
  // rotation 0 = 竖屏 172x320（USB 口朝下）。
  // 若方向不对，可改为 1/2/3。
  tft.setRotation(0);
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

void LCDManager::pushLine(int32_t x, int32_t y, int32_t w, uint16_t* data) {
  tft.pushImage(x, y, w, 1, data);
}

void LCDManager::drawMessage(const char* line1, const char* line2) {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextSize(2);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(line1, LCD_WIDTH / 2, LCD_HEIGHT / 2 - 20);
  if (line2) {
    tft.setTextSize(1);
    tft.drawString(line2, LCD_WIDTH / 2, LCD_HEIGHT / 2 + 12);
  }
  tft.setTextDatum(TL_DATUM);
  tft.setTextSize(1);
}
