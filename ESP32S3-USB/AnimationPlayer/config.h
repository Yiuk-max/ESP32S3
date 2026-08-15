// config.h — 所有可调参数集中在此，改这里即可
#pragma once

// ===================== LCD =====================
#define LCD_WIDTH     172
#define LCD_HEIGHT    320
#define TFT_BL_PIN    48     // 背光 GPIO（上电必须开启，否则黑屏）

// 背光亮度（0~255，255=最亮）。
// 原来背光是 digitalWrite(HIGH) 恒 100% 全亮，满电流是显示发热的主要来源；
// 改成 LEDC PWM 调光后，调低亮度能明显降低背光电流与整板温升。
// 120 ≈ 47%，室内白天够亮；觉得暗调大，想更凉调小。
#define LCD_BRIGHTNESS 120

// 背光 PWM（LEDC）参数（Arduino core 3.x 的 LEDC 直接按 GPIO 引脚操作，无需指定通道）：
//   5kHz 无频闪、无电感啸叫；8bit 分辨率平滑。
#define LCD_BL_FREQ_HZ  5000   // PWM 频率(Hz)
#define LCD_BL_RES_BITS 8      // 分辨率位数 → duty 0~255

// 屏幕旋转：0=竖屏(172x320)  1=横屏(320x172)  2=竖屏倒置  3=横屏倒置(180°)
#define LCD_ROTATION  3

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
#define PNG_DECODE_MAX_MS 1000      // 单帧 PNG 解码超时(ms)：坏帧时跳过该帧，防卡死/看门狗复位

// 帧透明背景合成色（本工具输出的 PNG 是透明背景）
#define FRAME_BG_RGB24   0x000000   // 24bit，给 PNGdec 透明像素合成用（黑）
#define FRAME_BG_RGB565  0x0000     // 16bit RGB565，给清屏填充用（黑）

// PNG 解码输出 RGB565 字节序：
//   1 = 大端 (PNG_RGB565_BIG_ENDIAN)   —— TFT_eSPI 常规搭配
//   0 = 小端 (PNG_RGB565_LITTLE_ENDIAN)
// 若画面颜色错乱（红蓝颠倒等），把它改成另一个值
#define PNG_RGB565_BIG_ENDIAN_PREF 1

// ===================== 表情包画面布局（横屏 320x172） =====================
// 表情包缩小后移到屏幕左边，右侧用竖线隔开，预留大片 AI 文字区（AI 暂未实现）。
// 坐标按横屏(LCD_ROTATION=3)设计：左面板放动画，右边留白。
#define ANIM_PANEL_X      6      // 表情包区域左边界
#define ANIM_PANEL_Y      10     // 表情包区域上边界
#define ANIM_PANEL_W      140    // 表情包区域宽
#define ANIM_PANEL_H      152    // 表情包区域高
#define ANIM_DIVIDER_X    152    // 左右分界竖线 x 坐标（右侧 = AI 文字区，当前留空）
#define DIVIDER_COLOR     0x7BEF // 分隔线颜色（中灰 RGB565）

// ===================== 状态灯(可选) =====================
// GPIO38 板载 WS2812 RGB LED：
//   开机 → 柔和白色呼吸；播放 → 自动提取当前动画主题色（每帧跟随画面）。
// 使用需要安装 Adafruit_NeoPixel 库；
// 如果没装该库，请把 USE_STATUS_LED 设为 0 再编译。
#define USE_STATUS_LED 1
#define STATUS_LED_PIN 38
#define LED_BRIGHTNESS 80      // 灯亮度上限(0~255)，想更柔和就调小
#define LED_UPDATE_MS 30       // 灯刷新间隔(ms)，越小越跟手
#define RAINBOW_UPDATE_MS 30   // 彩虹渐变刷新间隔(ms)
#define RAINBOW_HUE_STEP 512   // 每步色相增量(0~65535)，越大转得越快

// ===================== 开机动画 =====================
#define BOOT_TEXT   "-Yiuk-"   // 开机动画显示的文字（白色居中）

// ===================== 网络配置（配网流程） =====================
// 网络配置存 SD 上的 /wifi_config.json（最多 WIFI_CONFIG_MAX 个 {SSID,密码}），
// 启动时读取该文件，不再在 config.h 里写死连接的网络（ClockManager 只读配置文件）：
//   - 配置为空           → 自动开启配网热点(AP)，提供两种配网方式：
//                           ① 手机/电脑连上热点后，浏览器打开 http://192.168.4.1 网页配网（captive portal，自动弹页）；
//                           ② 桌面端上位机“设置 → 配网”页新增网络（TCP 9999，与网页互不冲突）
//   - 配置了但全部连不上 → 同样自动开热点配网（防止设备失联）
//   - 配网模式无人连接超时 → 深睡关机，定时唤醒再试
// 以下 WIFI_DEFAULT_* 仅在“首次创建 /wifi_config.json”时填充一次（开发/出厂默认），
// 之后一切以文件内容为准；商业量产可全部置空 → 首次启动直接进配网模式。
#define WIFI_CONFIG_MAX       3            // 最多保存 3 个网络
#define WIFI_DEFAULT_SSID_1   "-YIUK-"    // 开发默认：电脑热点
#define WIFI_DEFAULT_PASS_1   "Der778899"
#define WIFI_DEFAULT_SSID_2   "Yiuk"      // 开发默认：手机热点
#define WIFI_DEFAULT_PASS_2   "12345678"
#define WIFI_CONNECT_TIMEOUT  5000         // 单个网络连接超时(ms)（运行中重连自动缩短到 1.5s）

// 注意：ESP32-S3 只支持 2.4GHz，5GHz 频段的网络连不上。
#define NTP_SERVER1    "ntp.aliyun.com"    // NTP 服务器
#define NTP_SERVER2    "ntp.ntsc.ac.cn"
#define TZ_OFFSET_SEC  (8 * 3600)    // 东八区

// ===================== 配网热点（AP） =====================
// 无网络配置/全部连不上时自动开启的热点，用于网页配网(浏览器)或上位机远程配网。
// 开放网络（无密码）；设备无人连接配网超过超时时间则深睡关机（节能，定时唤醒再试）。
#define AP_SSID                 "esp32s3"                // 配网热点名
#define AP_PROVISION_TIMEOUT_MS (10UL * 60 * 1000)         // 配网模式无人连接超时 → 深睡关机
#define AP_SLEEP_WAKE_MS        (15UL * 60 * 1000)         // 深睡后定时唤醒间隔（再试配网）

// ===================== Wi-Fi 保活 & 定时校时 =====================
// 防止“突然关掉热点自己不知道”：运行中周期检查网络状态，
// 掉线时屏幕右上角亮红点，并自动尝试重连；恢复/定时自动重新 NTP 校时。
#define WIFI_POLL_MS        2000              // 每 2s 检查一次 Wi-Fi 是否在线
#define WIFI_RECONNECT_GAP  5000              // 掉线后每隔 5s 尝试重连一次
#define WIFI_RECONNECT_MAX  6                 // 连续重连 6 次仍失败 → 暂停一段时间再试
#define WIFI_RETRY_BACKOFF  120000            // 重连失败后的退避时间(ms)=2 分钟
#define NTP_RESYNC_MS       (60UL * 60 * 1000) // 每 1 小时自动重新校时一次（防长时间漂移）

// ===================== 遥测服务（Qt 上位机）=====================
#define FW_VERSION     "0.12.0"   // 固件版本（上位机“基本状态”显示）
#define TELEMETRY_PORT 9999        // TCP 遥测端口（上位机连接用）

// ===================== 模式轮换 =====================
// 表情包模式 与 时间屏幕模式 轮番播放
#define EMOJI_PLAY_MS  30000       // 表情包模式持续时长(ms)
#define CLOCK_PLAY_MS  10000       // 时间屏幕持续时长(ms)

// ===================== 临时表情包播放 =====================
// AI function_calling(play_anim) / 上位机“播放”按钮触发的临时播放：
// 播满该时长后自动切回原显示模式（不改 appControl.mode）；
// 播放期间再次触发则重新计时。
#define TEMP_EMOJI_PLAY_MS 10000   // 临时表情包播放时长(ms)=10s

// ===================== 传感器面板（APP_SENSOR 单独模式）=====================
// 布局与上位机 SensorPanelPreview（320x172）逐像素一致：
//   顶栏 | CPU 大面板（标题/大字/信息行/折线）｜右侧 GPU/RAM/DISK（名称/数值/进度条+小折线）| 底栏
// 该模式为独立模式：不参与 APP_AUTO 轮换，需上位机/串口 set_mode sensor 手动切换。
// 数据由上位机周期推送 sensor_batch（4 槽按 k 键 cpu/gpu/ram/disk 更新）。
#define SENSOR_UPDATE_MS   500        // 面板重绘节流(ms)
#define SENSOR_HISTORY     120        // 每槽折线历史点数上限（CPU 94px 折线取最近 ~94 点）
#define SENSOR_NO_DATA_TIMEOUT_MS 5000  // 传感器面板超过该时长未收到上位机数据 → 自动切回时间屏幕

// 配色（RGB565，与上位机预览的 RGB 色一一对应）
#define SENSOR_BG_RGB565       0x0000   // 屏幕底色
#define SENSOR_TOP_BG_RGB565   0x0000   // 顶/底栏底色（与底色一致，0x101014 在 565 下近乎纯黑）
#define SENSOR_LINE_RGB565     0x294A   // 分隔线（预览 #26262e）
#define SENSOR_BAR_BG_RGB565   0x2108   // 进度条底色（预览 #1e1e26）
#define SENSOR_TEXT_RGB565     0xFFFF   // 主文字（预览 #d8d8e0 ≈ 白）
#define SENSOR_DIM_RGB565      0x7BEF   // 次要文字（预览 #6a6a72）
#define SENSOR_ACCENT_RGB565   0x07FF   // 强调青（预览 #3ec6e0）
#define SENSOR_GREEN_RGB565    0x7FE0   // WIFI 连接淡绿（预览 #7de36c）
#define SENSOR_WIFI_OFF_RGB565 0x4A4A   // WIFI 断开灰（预览 #4a4a52）
#define SENSOR_SPARK_BG_RGB565 0x10A3   // 折线图底色（预览 #141418）
