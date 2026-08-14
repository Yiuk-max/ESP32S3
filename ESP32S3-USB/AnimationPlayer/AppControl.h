// AppControl.h — 运行时可调状态（Qt 上位机指令修改，主循环消费）
// 与 config.h 的区别：config.h 是编译期参数；这里可在运行中被上位机改。
#pragma once

#include <Arduino.h>
#include "config.h"

// 主显示模式
enum AppMode : uint8_t {
  APP_AUTO   = 0,   // 表情包 ↔ 时间屏幕 轮流（需手动切换，不再默认）
  APP_EMOJI  = 1,   // 只播放表情包（轮播）
  APP_CLOCK  = 2,   // 只显示时间屏幕（默认）
  APP_SENSOR = 3,   // 只显示传感器面板（单独模式，需上位机 set_mode sensor 手动切换，不参与轮换）
};

// 背板 RGB 灯样式
enum LedStyle : uint8_t {
  LED_DEFAULT    = 0,   // 默认：播放时跟随画面主题色，否则白色呼吸
  LED_RAINBOW    = 1,   // 彩虹渐变
  LED_WHITE_FADE = 2,   // 白色渐变（呼吸）
  LED_OFF        = 3,   // 关闭
};

struct AppControl {
  AppMode  mode        = APP_CLOCK;    // 当前显示模式（默认时间屏幕；表情包轮播/双模式/传感器面板需手动切换）
  LedStyle ledStyle    = LED_DEFAULT;  // 当前灯效
  uint8_t  brightness  = LCD_BRIGHTNESS; // 背光亮度 0~255（默认取 config.h，上位机可调）
  bool     modeChanged = false;        // 上位机改了模式（主循环消费后复位）
  bool     ledChanged  = false;        // 上位机改了灯效（主循环消费后复位）

  // 临时表情包播放（AI play_anim / 上位机“播放”按钮触发，不改 mode）：
  // 播满 TEMP_EMOJI_PLAY_MS 后由主循环自动切回原模式；播放期间再次触发则重新计时。
  bool     tempEmojiActive = false;    // true=临时表情包播放进行中
  uint32_t tempEmojiEndMs  = 0;        // 临时播放结束时刻(ms)
};

// 全局实例（在 AppControl.cpp 中定义）
extern AppControl appControl;
