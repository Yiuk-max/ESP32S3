
// LCDManager.h — 封装 TFT_eSPI 的显示控制
#pragma once

#include <TFT_eSPI.h>
#include "config.h"

class LCDManager {
public:
  void begin();                                  // 初始化 TFT + 背光
  void setBrightness(uint8_t level);             // 背光亮度 0~255，立即生效
  uint8_t brightness() const { return _brightness; }

  int16_t width()  { return tft.width(); }       // 跟随旋转：横屏=320
  int16_t height() { return tft.height(); }      // 跟随旋转：横屏=172

  void startWrite();                             // 开始批量写入
  void endWrite();                               // 结束批量写入
  void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color);
  void drawVLine(int32_t x, int32_t y, int32_t h, uint16_t color);  // 竖线（表情包/右侧 AI 区分隔线用）
  void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t color); // 直线（传感器面板分隔线/折线用）
  void drawPixel(int32_t x, int32_t y, uint16_t color);            // 像素（传感器面板折线用）
  void fillCircle(int32_t x, int32_t y, int32_t r, uint16_t color);       // 实心圆（掉线红点/信息行 ° 用）
  void fillScreen(uint16_t color);               // 整屏填充
  void pushLine(int32_t x, int32_t y, int32_t w, uint16_t* data);        // 推一行 RGB565

  void drawMessage(const char* line1, const char* line2 = nullptr);      // 居中显示文字
  void drawTextCentered(const char* s, int16_t y, uint8_t size, uint16_t color, uint8_t font = 1); // 水平居中一行文字

  // 精细文字绘制（时钟分槽重绘用）：不擦除背景，文字以 (cx,cy) 为水平/垂直中心
  int16_t textWidth(const char* s, uint8_t size, uint8_t font);
  void drawTextAt(const char* s, int16_t cx, int16_t y, uint8_t size, uint16_t color, uint8_t font);
  // 左上对齐文字（传感器面板用）：以 (x,y) 为左上角绘制，不擦背景
  void drawTextTopLeft(const char* s, int16_t x, int16_t y, uint8_t size, uint16_t color, uint8_t font);

private:
  TFT_eSPI tft;
  uint8_t  _brightness = LCD_BRIGHTNESS;         // 当前背光亮度(0~255)
};

// 全局实例（在 LCDManager.cpp 中定义）
extern LCDManager lcd;
