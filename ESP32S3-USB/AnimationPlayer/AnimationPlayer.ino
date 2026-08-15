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
#include "AppControl.h"
#include "SettingsManager.h"
#include "AIConfig.h"
#include "SensorPanel.h"
#include "NetworkConfig.h"
#include "WebProvisioner.h"

// 覆盖核心默认的 loopTask 栈大小（weak 符号，本强符号优先；默认仅 8KB）。
// SD 文件操作/重扫可能从 TCP 命令链深处调用（loop→handle→_handleCommand→
// rename→begin），调用链深、还有大结构体拷贝，8KB 偏紧；加大到 16KB 给足余量。
size_t getArduinoLoopTaskStackSize() {
  return 16 * 1024;   // 16KB
}

// ---------- GPIO38 板载 WS2812 状态灯 ----------
// 开机：柔和白色呼吸；播放：自动提取当前动画主题色
#if USE_STATUS_LED
#include <Adafruit_NeoPixel.h>
Adafruit_NeoPixel statusLed(1, STATUS_LED_PIN, NEO_GRB + NEO_KHZ800);

static uint32_t lastLedUpdate = 0;                    // 上次刷新时刻
static float    ledR = 255, ledG = 255, ledB = 255;   // 当前灯色(浮点，平滑过渡用)
static bool     ledPlayMode = false;                  // false=开机呼吸，true=播放主题色
static uint16_t rainbowHue = 0;                       // 彩虹渐变当前色相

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

// 彩虹渐变（HSV 色相循环，亮度固定 LED_BRIGHTNESS）
static void ledRainbow() {
  rainbowHue += RAINBOW_HUE_STEP;
  uint32_t c = statusLed.ColorHSV(rainbowHue, 255, LED_BRIGHTNESS);
  statusLed.setPixelColor(0, c);
  statusLed.show();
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

// 统一入口：按 LED_UPDATE_MS 节流；灯效样式由上位机 appControl.ledStyle 控制
static void ledUpdate() {
  uint32_t now = millis();
  if (now - lastLedUpdate < LED_UPDATE_MS) return;
  lastLedUpdate = now;
  switch (appControl.ledStyle) {
    case LED_OFF:        ledShow(0, 0, 0); break;
    case LED_RAINBOW:    ledRainbow(); break;
    case LED_WHITE_FADE: ledBreath(); break;
    default:             if (ledPlayMode) ledTheme(); else ledBreath(); break;
  }
}
#endif

// ---------- 模式轮换：表情包 ↔ 时间屏幕（+ 传感器面板单独模式）----------
static bool     clockEnabled = false;   // 时间屏幕是否可用（联网+校时成功才为 true）
static uint8_t  appMode = 0;            // 0=表情包, 1=时间屏幕, 2=传感器面板
static uint32_t modeStartMs = 0;        // 当前模式开始时刻
static uint32_t lastClockDraw = 0;      // 时钟上次重绘时刻
static uint32_t lastSensorDraw = 0;     // 传感器面板上次重绘时刻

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

// ---------- 开机 loading 屏：品牌文字 + Loading… + 动态英文状态行 ----------
static void bootScreen() {
  lcd.fillScreen(FRAME_BG_RGB565);
  lcd.drawTextCentered(BOOT_TEXT, lcd.height() / 3, 2, TFT_WHITE);   // 品牌文字
  lcd.drawTextCentered("Loading...", lcd.height() / 2, 1, TFT_DARKGREY);
}

// 更新 loading 状态行（drawTextCentered 会自动擦除旧文字，不闪屏）
static void bootStatus(const char* s) {
  lcd.drawTextCentered(s, lcd.height() * 2 / 3, 1, TFT_WHITE);
  Serial.println(s);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n===== AnimationPlayer 启动 =====");

  // 1. LCD + 开机 loading 屏（品牌文字 + Loading…）
  lcd.begin();
  bootScreen();

#if USE_STATUS_LED
  statusLed.begin();
  statusLed.setBrightness(LED_BRIGHTNESS);
  // 开机：柔和白色呼吸（约 0.5s）
  for (int i = 0; i < 15; i++) {
    ledBreath();
    delay(33);
  }
#endif

  // 2. SD 卡（自定义 SPI：FSPI，见板子手册）
  bootStatus("Initializing SD...");
  if (!sd.begin()) {
    fatal("SD ERROR", "check 14/15/16/21");
  }
  Serial.println("[Main] SD 卡初始化成功");

  // 确保动画根目录存在（商业产品首启时 SD 上可能什么都没有，自动创建）
  if (!SD.exists(ANIM_ROOT_DIR)) {
    if (SD.mkdir(ANIM_ROOT_DIR)) Serial.println("[Main] 已创建 " + String(ANIM_ROOT_DIR));
    else Serial.println("[Main] 创建 " + String(ANIM_ROOT_DIR) + " 失败");
  }

  // 2.5 配置文件：没有 /config.json 就创建一个填默认参数，有就读取
  //     （显示模式/灯效/亮度持久化，重启后保持上次选择，而不是每次都回“轮播”)
  settingsInit();
  lcd.setBrightness(appControl.brightness);   // 应用配置里保存的背光亮度(0~255)

  // 2.6 AI 基础配置：/ai_config.json（模型商/API Key/人格提示词，上位机可改）
  aiConfigInit();

  // 2.7 网络配置：/wifi_config.json（不存在则用默认创建，仅首次；之后一切以文件为准）
  wifiConfigInit();

  // 3. 扫描动画资源
  //    注意：没有动画不再 fatal！商业产品首启时 SD 上可能还没有表情包，
  //    设备应继续运行（可配网/连接上位机上传），画面由主循环显示“NO CONTENT”提示
  bootStatus("Scanning animations...");
  animMgr.begin();
  if (!animMgr.hasAnimations()) {
    Serial.println("[Main] 未找到任何动画资源（可稍后通过上位机上传）");
    bootStatus("No animations - upload via PC");
  } else {
    Serial.printf("[Main] 找到 %d 个动画, 每个播 %d 遍后切换\n",
                  animMgr.animationCount(), PLAYS_PER_GIF);
  }

  // 4. 联网 / 配网（无网络配置或全部连不上 → 自动开热点配网）
  bootStatus("Connecting WiFi...");
  clockEnabled = clockMgr.begin();
  if (clockMgr.needsProvisioning()) {
    // 无网络配置 / 配置的网络全部连不上 → 自动开启配网热点
    Serial.println("[Main] 进入配网模式（AP 热点）");
    bootStatus("Setup mode - AP");
    clockMgr.startSoftAP();              // 开热点 + 画配网信息屏
    telemetry.begin(TELEMETRY_PORT);     // 配网模式下上位机也要能连
  } else if (WiFi.status() == WL_CONNECTED) {
    // 已联网（无论校时是否成功）都启动遥测服务
    if (clockEnabled) bootStatus("WiFi ok - NTP synced");
    else              bootStatus("WiFi ok - no clock");
    telemetry.begin(TELEMETRY_PORT);
  } else {
    Serial.println("[Main] 未连接网络，进入无网模式（正常播放表情包）");
    bootStatus("No WiFi - offline mode");
  }

  // 6. 进入系统
  delay(300);
  bootStatus("Done! Entering system...");
  delay(300);
  lcd.fillScreen(FRAME_BG_RGB565);   // 清掉开机 loading 屏

#if USE_STATUS_LED
  ledPlayMode = false;  // 默认时间屏幕 → 灯效走非播放（呼吸/按灯效样式）；首轮 loop 会再校准
#endif
  modeStartMs = millis();
  Serial.println("[Main] 开始播放");
}

// ---------- 显示模式切换（幂等：已在目标状态则直接返回）----------
static void switchToEmoji() {
  if (appMode == 0) return;
  appMode = 0;
  modeStartMs = millis();
  lastClockDraw = 0;
  lcd.fillScreen(FRAME_BG_RGB565);
  animMgr.resetNoContentFlag();    // 下一轮 update() 若仍无表情包则重画提示屏
#if USE_STATUS_LED
  ledPlayMode = true;              // 灯效走“播放主题色”
#endif
  Serial.println("[Main] 切换到表情包");
}

static void switchToClock() {
  if (appMode == 1) return;
  appMode = 1;
  modeStartMs = millis();
  lcd.fillScreen(FRAME_BG_RGB565);
  clockMgr.requestFullRedraw();   // 清掉增量重绘缓存：日期/星期/水印整屏重画
#if USE_STATUS_LED
  ledPlayMode = false;             // 灯效走“非播放”（呼吸/按灯效样式）
#endif
  Serial.println("[Main] 切换到时间屏幕");
}

// 传感器面板：单独模式（不参与轮换），进入时整屏重画一帧
static void switchToSensor() {
  if (appMode == 2) return;
  appMode = 2;
  modeStartMs = millis();
  lastClockDraw = 0;
  lcd.fillScreen(FRAME_BG_RGB565);
  sensorPanel.requestFullRedraw();   // 下一帧 draw() 整屏画框架+全部槽位
#if USE_STATUS_LED
  ledPlayMode = false;             // 灯效走“非播放”（呼吸/按灯效样式）
#endif
  Serial.println("[Main] 切换到传感器面板");
}

// 表情包播放时底部叠一行 IP（联网但还没连上位机时显示，连上后自动消失——
// 和时钟屏同一行为）。表情包在左边面板，IP 也叠在左面板底部，
// 避免压到右侧分隔线与未来的 AI 文字区。动画每帧整屏重画会盖掉它，
// 所以只在刚画完一帧后叠一次。
static void drawEmojiIpOverlay() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (telemetry.hasClient()) return;
  lcd.drawTextAt(WiFi.localIP().toString().c_str(), ANIM_DIVIDER_X / 2,
                 lcd.height() - 8, 1, TFT_DARKGREY, 1);
}

// 动画推进：上传文件时暂停（此时板端要全力收发 + 写 SD，
// 同时避免动画读帧与上传写卡争用 SD；暂停期间画面定格在上一帧）
static void updateEmoji() {
  if (telemetry.isUploading()) return;
  animMgr.update();
  // 每画完一帧，把底部 IP 叠回去（否则下一帧整屏覆盖会盖掉它）
  if (animMgr.frameDrawn) {
    animMgr.frameDrawn = false;
    drawEmojiIpOverlay();
  }
}

void loop() {
  uint32_t now = millis();

  // 周期检测 Wi-Fi 掉线/恢复 + 定时重新校时（掉线时右上角亮红点）
  clockMgr.poll();

  telemetry.handle();                 // 处理上位机 TCP 遥测请求（非阻塞）
  webProv.handle();                   // 处理配网网页请求（非阻塞；未开热点时直接返回）

  // 表情包文件操作期间（上传/删除/重命名/刷新）：全屏文字提示 + 专心处理文件。
  // 提示画面在 showBusy() 里就地画好（删除/重命名/刷新是同步操作，期间 loop 无法运行）；
  // 这里只负责真正阻塞让出 CPU（delay(10)≥1 个 tick，让 core1 空闲任务跑起来喂看门狗，防重启）并跳过画面绘制。
  // 操作完成 hideBusy() 清屏后，下一轮正常走动画/时钟，画面自动恢复。
  if (telemetry.isBusy()) {
    delay(10);
    return;
  }

  // 配网(AP)模式：只显示配网信息屏，不进入正常播放
  if (clockMgr.isApMode()) {
    clockMgr.drawProvisioningScreen();   // 幂等：已画过则跳过
    delay(10);
    return;
  }

  // 时间屏幕可用状态实时同步（配网成功后由 false → true）
  if (clockMgr.enabled() != clockEnabled) {
    clockEnabled = clockMgr.enabled();
    Serial.printf("[Main] 时间屏幕可用状态: %s\n", clockEnabled ? "可用" : "不可用");
  }

  // 上位机改了显示模式：先消费标志，再按新模式运行
  if (appControl.modeChanged) {
    appControl.modeChanged = false;
    if (appControl.tempEmojiActive) {
      appControl.tempEmojiActive = false;
      animMgr.lockPlayback = false;   // 手动切模式 → 取消临时播放并解锁
    }
    if (appControl.mode == APP_AUTO) {
      switchToEmoji();               // 回到双模式轮流：从表情包重新开始
    }
    Serial.println("[Main] 上位机设置显示模式");
  }

  // 临时表情包播放（AI function_calling / 上位机“播放”按钮触发）：
  // 播满 TEMP_EMOJI_PLAY_MS(10s) 后自动切回原模式；播放期间再次触发则重新计时。
  if (appControl.tempEmojiActive) {
    if (now >= appControl.tempEmojiEndMs) {          // 时间到 → 切回原模式
      appControl.tempEmojiActive = false;
      animMgr.lockPlayback = false;                 // 解锁：恢复普通轮播
      if (appControl.mode == APP_CLOCK) {
        switchToClock();                            // 原模式=时间屏幕 → 回时钟
      } else if (appControl.mode == APP_SENSOR) {
        switchToSensor();                           // 原模式=传感器面板 → 回传感器
      } else {
        switchToEmoji();                            // auto/emoji → 回表情包轮播
        if (appControl.mode == APP_AUTO) modeStartMs = millis();  // auto：重新开始一轮轮换
      }
      Serial.println("[Main] 临时表情包播放结束，恢复原模式");
    } else {
      // 临时播放中：确保画面在表情包（playByName 已画好第一帧，这里不清屏避免闪烁）
      animMgr.lockPlayback = true;    // 防御：保证 10s 内始终循环同一个表情包
      if (appMode != 0) {
        appMode = 0;
        modeStartMs = millis();
        lastClockDraw = 0;
  #if USE_STATUS_LED
        ledPlayMode = true;            // 灯效走“播放主题色”
  #endif
      }
      updateEmoji();
    }
  } else {
    // 按显示模式运行
    switch (appControl.mode) {
      case APP_EMOJI:                // 只播放表情包（轮播）
        switchToEmoji();
        updateEmoji();
        break;

      case APP_CLOCK:                // 只显示时间屏幕（默认）
        if (clockEnabled) {
          switchToClock();
          if (now - lastClockDraw >= 500) {
            lastClockDraw = now;
            clockMgr.draw();
          }
        } else {
          // 无网：时间屏幕不可用，自动降级播表情包（避免白屏提示）
          switchToEmoji();
          updateEmoji();
        }
        break;

      case APP_SENSOR:               // 只显示传感器面板（单独模式，需上位机手动切换）
        switchToSensor();
        // 超过 SENSOR_NO_DATA_TIMEOUT_MS 没收到上位机 sensor_batch → 数据源断开
        // （LHM 未运行/电脑休眠/上位机关闭），自动切回时间屏幕并持久化，避免长时间停在空面板。
        // 收到新数据或上位机重新 set_mode sensor 后恢复正常监控。
        // 注意：必须用 millis() 实时取值而非本轮 loop 开头的 now——set_mode sensor 刚在
        // telemetry.handle() 里刷新过 _lastSensorBatchMs（比 now 略晚），用旧 now 相减会
        // 无符号下溢成 ~0xFFFFFFFF 而误判超时，导致“切到传感器面板瞬间秒切回时钟”。
        if (millis() - telemetry.lastSensorDataMs() > SENSOR_NO_DATA_TIMEOUT_MS) {
          appControl.mode = APP_CLOCK;   // 改模式即可，下一轮 loop 按 APP_CLOCK 分支切屏
          settingsSave();                // 持久化：下次开机“上一次”即为时钟，不再空等推流
          Serial.println("[Main] 传感器面板超时无数据，自动切回时间屏幕");
        } else if (now - lastSensorDraw >= SENSOR_UPDATE_MS) {
          lastSensorDraw = now;
          sensorPanel.draw();
        }
        break;

      case APP_AUTO:
      default:                       // 表情包 ↔ 时间屏幕 轮流
        if (!clockEnabled) {         // 没网：一直播表情包
          switchToEmoji();
          updateEmoji();
          break;
        }
        if (appMode == 0) {
          updateEmoji();
          if (now - modeStartMs >= EMOJI_PLAY_MS) switchToClock();
        } else {
          if (now - modeStartMs >= CLOCK_PLAY_MS) {
            switchToEmoji();
          } else if (now - lastClockDraw >= 500) {
            lastClockDraw = now;
            clockMgr.draw();
          }
        }
        break;
    }
  }

#if USE_STATUS_LED
  ledUpdate();                // 按上位机灯效样式刷新
#endif
  delay(10);                  // 必须真阻塞 ≥1 个 tick(10ms) 让空闲任务跑起来喂看门狗；
                              // delay(1) 在 100Hz tick 下是 vTaskDelay(0)，不阻塞，长时间占 CPU 会触发空闲任务看门狗重启
  }
