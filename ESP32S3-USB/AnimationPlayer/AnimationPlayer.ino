/*
  AnimationPlayer — ESP32-S3-LCD-1.47 SD 卡动画播放器

  所有源码与本 .ino 放在同一目录（Arduino IDE 对多文件支持最省事的方式）：
    AnimationPlayer.ino       ← 本文件：setup / loop 入口
    config.h                  ← 所有可调参数
    LCDManager.h/.cpp         ← LCD 封装 (TFT_eSPI)
    SDManager.h/.cpp          ← SD 卡封装 (自定义 SPI / FSPI)
    AnimationManager.h/.cpp   ← 动画扫描 / manifest 解析 / 播放

  烧录步骤：
    1. 安装依赖库：TFT_eSPI、PNGdec、Adafruit_NeoPixel（后一个用于 GPIO38 状态灯）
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
#include "ClockManager.h"
#include "TelemetryServer.h"

// ---------- GPIO38 板载 WS2812 状态灯 ----------
// 开机：柔和白色呼吸；播放：自动提取当前动画主题色
#if USE_STATUS_LED
#include <Adafruit_NeoPixel.h>
Adafruit_NeoPixel statusLed(1, STATUS_LED_PIN, NEO_GRB + NEO_KHZ800);

static uint32_t lastLedUpdate = 0;                    // 上次刷新时刻
static float    ledR = 255, ledG = 255, ledB = 255;   // 当前灯色(浮点，平滑过渡用)
static bool     ledPlayMode = false;                  // false=开机呼吸，true=播放主题色

static void ledShow(uint8_t r, uint8_t g, uint8_t b) {
  statusLed.setPixelColor(0, statusLed.Color(r, g, b));
  statusLed.show();
}

// 柔和白色呼吸：约 2s 一个周期，亮度 15~175 平滑起伏
static void ledBreath() {
  uint32_t t = millis() % 2000;
  float    p = (float)t / 2000.0f;
  float    b = sinf(p * 3.14159265f);                 // 0→1→0
  uint8_t  v = (uint8_t)(15 + 160 * b);
  ledR = ledG = ledB = v;
  ledShow(v, v, v);                                    // 白色呼吸
}

// 播放模式：平滑趋近当前动画主题色（每帧更新，灯色跟着画面走）
static void ledTheme() {
  uint8_t tr, tg, tb;
  animMgr.getThemeColor(&tr, &tg, &tb);
  ledR += (tr - ledR) * 0.2f;
  ledG += (tg - ledG) * 0.2f;
  ledB += (tb - ledB) * 0.2f;
  ledShow((uint8_t)ledR, (uint8_t)ledG, (uint8_t)ledB);
}

// 统一入口：按 LED_UPDATE_MS 节流
static void ledUpdate() {
  uint32_t now = millis();
  if (now - lastLedUpdate < LED_UPDATE_MS) return;
  lastLedUpdate = now;
  if (ledPlayMode) ledTheme();
  else ledBreath();
}
#endif

// ---------- 模式轮换：表情包 ↔ 时间屏幕 ----------
static bool     clockEnabled = false;   // 时间屏幕是否可用（联网+校时成功才为 true）
static uint8_t  appMode = 0;            // 0=表情包, 1=时间屏幕
static uint32_t modeStartMs = 0;        // 当前模式开始时刻
static uint32_t lastClockDraw = 0;      // 时钟上次重绘时刻

// ---------- 启动失败：LCD 显示错误并停机 ----------
static void fatal(const char* line1, const char* line2 = nullptr) {
  Serial.println("[Fatal] " + String(line1));
  lcd.drawMessage(line1, line2);
#if USE_STATUS_LED
  ledShow(255, 0, 0);         // 红灯 = 错误
#endif
  while (1) {
    delay(1000);              // 停在这里，方便排查
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n===== AnimationPlayer 启动 =====");

  // 1. LCD + 开机动画（品牌文字）
  lcd.begin();
  lcd.drawMessage(BOOT_TEXT);

#if USE_STATUS_LED
  statusLed.begin();
  statusLed.setBrightness(LED_BRIGHTNESS);
  // 开机：柔和白色呼吸（约 0.5s，配合开机动画）
  for (int i = 0; i < 15; i++) {
    ledBreath();
    delay(33);
  }
#endif

  // 2. SD 卡（自定义 SPI：FSPI，见板子手册）
  if (!sd.begin()) {
    fatal("SD ERROR", "check 14/15/16/21");
  }
  Serial.println("[Main] SD 卡初始化成功");

  // 3. 扫描动画资源（期间 LED 保持呼吸）
  animMgr.begin();
  if (!animMgr.hasAnimations()) {
    fatal("NO ANIMATION", ANIM_ROOT_DIR);
  }
  Serial.printf("[Main] 找到 %d 个动画, 每个播 %d 遍后切换\n",
                animMgr.animationCount(), PLAYS_PER_GIF);

  // 4. 联网 + 校时（决定是否启用时间屏幕模式）
  clockEnabled = clockMgr.begin();    // 尝试连接 config.h 里配置的网络
  if (!clockEnabled) {
    Serial.println("[Main] 未连接网络，时间屏幕暂不启用");
  }

  // 5. 遥测服务：Qt 上位机通过 TCP + JSON 获取状态（需已联网）
  if (clockEnabled) {
    telemetry.begin(TELEMETRY_PORT);
  } else {
    Serial.println("[Main] 未连接网络，遥测服务未启动");
  }

#if USE_STATUS_LED
  ledPlayMode = false;  // 时间开发阶段：LED 保持开机白色呼吸（GIF 恢复时再改回 true）
#endif
  modeStartMs = millis();
  Serial.println("[Main] 开始播放");
}

void loop() {
  uint32_t now = millis();

  // 周期检测 Wi-Fi 掉线/恢复 + 定时重新校时（掉线时右上角亮红点）
  clockMgr.poll();

  telemetry.handle();                 // 处理上位机 TCP 遥测请求（非阻塞）

  // ============ 时间功能开发阶段：只播放时间屏幕 ============
  // GIF 播放入口（animMgr.update()）与模式轮换暂时注释；
  // 时间功能做好后，把下方“原 GIF 播放入口”注释块解开即可恢复表情包。
  if (clockEnabled) {
    if (now - lastClockDraw >= 500) {
      lastClockDraw = now;
      clockMgr.draw();                     // 每 0.5s 刷新一次时间
    }
  } else {
    // 未联网：GIF 入口已注释，保持黑屏
    static bool blankDone = false;
    if (!blankDone) {
      blankDone = true;
      lcd.fillScreen(TFT_BLACK);
    }
  }

  // ---------- 原 GIF 播放 + 模式轮换入口（暂时注释） ----------
  // if (clockEnabled) {
  //   if (appMode == 0) {
  //     animMgr.update();
  //     if (now - modeStartMs >= EMOJI_PLAY_MS) {
  //       appMode = 1; modeStartMs = now; lastClockDraw = now;
  //       clockMgr.draw();
  //       Serial.println("[Main] 切换到时间屏幕");
  //     }
  //   } else {
  //     if (now - modeStartMs >= CLOCK_PLAY_MS) {
  //       appMode = 0; modeStartMs = now;
  //       lcd.fillScreen(FRAME_BG_RGB565);
  //       animMgr.update();
  //       Serial.println("[Main] 切换到表情包");
  //     } else if (now - lastClockDraw >= 500) {
  //       lastClockDraw = now; clockMgr.draw();
  //     }
  //   }
  // } else {
  //   animMgr.update();
  // }

#if USE_STATUS_LED
  ledUpdate();                // 开机呼吸 / 播放主题色
#endif
  delay(1);                   // 略微让出 CPU
}
