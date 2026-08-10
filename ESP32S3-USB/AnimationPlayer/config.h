

// config.h — 所有可调参数集中在此，改这里即可
#pragma once

// ===================== LCD =====================
#define LCD_WIDTH     172
#define LCD_HEIGHT    320
#define TFT_BL_PIN    48     // 背光 GPIO（上电必须拉高）

// ===================== SD 卡 =====================
#define SD_CS_PIN     21
#define SD_SCK_PIN    14
#define SD_MISO_PIN   16
#define SD_MOSI_PIN   15

// ===================== 动画播放 =====================
// SD 上动画根目录，每个子文件夹 = 一个 GIF。
// 若该目录不存在，程序会自动回退扫描 SD 根目录。
#define ANIM_ROOT_DIR   "/gifs"

// 每个 GIF 连续播放几遍，再切换下一个（人类观看友好）
#define PLAYS_PER_GIF   3

#define MAX_ANIMS       16          // 最多识别多少个动画文件夹
#define MAX_FRAMES      256         // 单个动画最多帧数
#define PNG_FILE_BUF    (512 * 1024) // PNG 文件读取缓存(PSRAM)，可放下一整帧
#define PNG_LINE_MAX    320         // 单行像素缓冲（最大帧宽）

// 帧透明背景合成色（本工具输出的 PNG 是透明背景）
#define FRAME_BG_RGB24   0x000000   // 24bit，给 PNGdec 透明像素合成用（黑）
#define FRAME_BG_RGB565  0x0000     // 16bit RGB565，给清屏填充用（黑）

// PNG 解码输出 RGB565 字节序：
//   1 = 大端 (PNG_RGB565_BIG_ENDIAN)   —— TFT_eSPI 常规搭配
//   0 = 小端 (PNG_RGB565_LITTLE_ENDIAN)
// 若画面颜色错乱（红蓝颠倒等），把它改成另一个值
#define PNG_RGB565_BIG_ENDIAN_PREF 1

// ===================== 状态灯(可选) =====================
// GPIO38 板载 WS2812 RGB LED，播放时跑彩虹渐变（红→橙→黄→绿→蓝→紫→红）。
// 使用需要安装 Adafruit_NeoPixel 库；
// 如果没装该库，请把 USE_STATUS_LED 设为 0 再编译。
#define USE_STATUS_LED 1
#define STATUS_LED_PIN 38

// 彩虹渐变参数
#define RAINBOW_UPDATE_MS 20     // 每步更新间隔(ms)，越小越平滑
#define RAINBOW_HUE_STEP 512     // 每步色相增量(0~65535)，越大转得越快（约2.6s转一圈）
