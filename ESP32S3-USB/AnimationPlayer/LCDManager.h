
// LCDManager.h — 封装 TFT_eSPI 的显示控制
#pragma once

#include <TFT_eSPI.h>
#include "config.h"

class LCDManager {
public:
  void begin();                                  // 初始化 TFT + 背光
  int16_t width()  { return tft.width(); }       // 跟随旋转：横屏=320
  int16_t height() { return tft.height(); }      // 跟随旋转：横屏=172

  void startWrite();                             // 开始批量写入
  void endWrite();                               // 结束批量写入
  void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color);
  void fillCircle(int32_t x, int32_t y, int32_t r, uint16_t color);       // 实心圆（掉线红点用）
  void fillScreen(uint16_t color);               // 整屏填充
  void pushLine(int32_t x, int32_t y, int32_t w, uint16_t* data);        // 推一行 RGB565

  void drawMessage(const char* line1, const char* line2 = nullptr);      // 居中显示文字
  void drawTextCentered(const char* s, int16_t y, uint8_t size, uint16_t color, uint8_t font = 1); // 水平居中一行文字

private:
  TFT_eSPI tft;
};

// 全局实例（在 LCDManager.cpp 中定义）
extern LCDManager lcd;
