
// LCDManager.h — 封装 TFT_eSPI 的显示控制
#pragma once

#include <TFT_eSPI.h>
#include "config.h"

class LCDManager {
public:
  void begin();                                  // 初始化 TFT + 背光
  int16_t width()  { return LCD_WIDTH; }
  int16_t height() { return LCD_HEIGHT; }

  void startWrite();                             // 开始批量写入
  void endWrite();                               // 结束批量写入
  void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color);
  void pushLine(int32_t x, int32_t y, int32_t w, uint16_t* data);        // 推一行 RGB565

  void drawMessage(const char* line1, const char* line2 = nullptr);      // 居中显示文字

private:
  TFT_eSPI tft;
};

// 全局实例（在 LCDManager.cpp 中定义）
extern LCDManager lcd;
