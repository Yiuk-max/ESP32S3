// AppControl.h — 运行时可调状态（Qt 上位机指令修改，主循环消费）
// 与 config.h 的区别：config.h 是编译期参数；这里可在运行中被上位机改。
#pragma once

#include <Arduino.h>
#include "config.h"

// 主显示模式
enum AppMode : uint8_t {
  APP_AUTO  = 0,   // 表情包 ↔ 时间屏幕 轮流
  APP_EMOJI = 1,   // 只播放表情包
  APP_CLOCK = 2,   // 只显示时间屏幕
};

// 背板 RGB 灯样式
enum LedStyle : uint8_t {
  LED_DEFAULT    = 0,   // 默认：播放时跟随画面主题色，否则白色呼吸
  LED_RAINBOW    = 1,   // 彩虹渐变
  LED_WHITE_FADE = 2,   // 白色渐变（呼吸）
  LED_OFF        = 3,   // 关闭
};

struct AppControl {
  AppMode  mode        = APP_AUTO;     // 当前显示模式
  LedStyle ledStyle    = LED_DEFAULT;  // 当前灯效
  uint8_t  brightness  = LCD_BRIGHTNESS; // 背光亮度 0~255（默认取 config.h，上位机可调）
  bool     modeChanged = false;        // 上位机改了模式（主循环消费后复位）
  bool     ledChanged  = false;        // 上位机改了灯效（主循环消费后复位）
};

// 全局实例（在 AppControl.cpp 中定义）
extern AppControl appControl;
