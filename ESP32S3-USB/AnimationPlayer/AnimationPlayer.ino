/*
  AnimationPlayer — ESP32-S3-LCD-1.47 SD 卡动画播放器

  所有源码与本 .ino 放在同一目录（Arduino IDE 对多文件支持最省事的方式）：
    AnimationPlayer.ino       ← 本文件：setup / loop 入口
    config.h                  ← 所有可调参数
    LCDManager.h/.cpp         ← LCD 封装 (TFT_eSPI)
    SDManager.h/.cpp          ← SD 卡封装 (自定义 SPI / FSPI)
    AnimationManager.h/.cpp   ← 动画扫描 / manifest 解析 / 播放

  烧录步骤：
    1. 安装依赖库：TFT_eSPI、PNGdec、Adafruit_NeoPixel（后一个用于 GPIO38 彩虹灯）
    2. 按 README.md 配置 TFT_eSPI 的 User_Setup.h（必须加 USE_HSPI_PORT）
    3. Arduino IDE 打开本文件
    4. 开发板选择 ESP32S3 Dev Module，
       Flash Size=16MB, PSRAM=OPI PSRAM, USB CDC On Boot=Enabled
    5. 上传
*/

#include "config.h"
#include "LCDManager.h"
#include "SDManager.h"
#include "AnimationManager.h"

// ---------- GPIO38 板载 WS2812 状态灯（彩虹渐变） ----------
#if USE_STATUS_LED
#include <Adafruit_NeoPixel.h>
Adafruit_NeoPixel statusLed(1, STATUS_LED_PIN, NEO_GRB + NEO_KHZ800);

static uint16_t rainbowHue = 0;      // 当前彩虹色相(0~65535)
static uint32_t lastLedUpdate = 0;   // 上次更新时刻

static void statusLedShow(uint8_t r, uint8_t g, uint8_t b) {
  statusLed.setPixelColor(0, statusLed.Color(r, g, b));
  statusLed.show();
}

// 彩虹渐变：每 RAINBOW_UPDATE_MS(约20ms) 推进一次色相，
// 颜色按 红→橙→黄→绿→青→蓝→紫→红 平滑循环（像键盘 RGB 那样）
static void rainbowLedUpdate() {
  uint32_t now = millis();
  if (now - lastLedUpdate < RAINBOW_UPDATE_MS) return;   // 约 20ms 一档
  lastLedUpdate = now;
  statusLed.setPixelColor(0, statusLed.ColorHSV(rainbowHue, 255, 255));
  statusLed.show();
  rainbowHue += RAINBOW_HUE_STEP;
}
#endif

// ---------- 启动失败：LCD 显示错误并停机 ----------
static void fatal(const char* line1, const char* line2 = nullptr) {
  Serial.println("[Fatal] " + String(line1));
  lcd.drawMessage(line1, line2);
#if USE_STATUS_LED
  statusLedShow(255, 0, 0);   // 红灯 = 错误
#endif
  while (1) {
    delay(1000);              // 停在这里，方便排查
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n===== AnimationPlayer 启动 =====");

#if USE_STATUS_LED
  statusLed.begin();
  statusLed.setBrightness(40);   // 亮度可调(0~255)，太亮/太暗改这里
#endif

  // 1. LCD
  lcd.begin();

  // 2. SD 卡（自定义 SPI：FSPI，见板子手册）
  if (!sd.begin()) {
    fatal("SD ERROR", "check 14/15/16/21");
  }
  Serial.println("[Main] SD 卡初始化成功");

  // 3. 扫描动画资源
  animMgr.begin();
  if (!animMgr.hasAnimations()) {
    fatal("NO ANIMATION", ANIM_ROOT_DIR);
  }
  Serial.printf("[Main] 找到 %d 个动画, 每个播 %d 遍后切换\n",
                animMgr.animationCount(), PLAYS_PER_GIF);

  // 播放开始后，loop() 里的 rainbowLedUpdate() 驱动彩虹渐变
  Serial.println("[Main] 开始播放");
}

void loop() {
  animMgr.update();           // 非阻塞：按 manifest 时间逐帧播放
#if USE_STATUS_LED
  rainbowLedUpdate();         // 彩虹渐变（约 20ms 一档，连续平滑变化）
#endif
  delay(1);                   // 略微让出 CPU
}
