# ESP32-S3-LCD-1.47 小屏幕（GIF 播放器 + 时钟）
记得去读AGENT.md
在 Waveshare **ESP32-S3-LCD-1.47**（172x320 ST7789）上的小桌面屏，三个功能：

- **GIF 动画播放**：循环播放 SD 卡里多个 GIF（每个文件夹一个动画，连续播 N 遍后切换，无限循环）
- **时间屏幕**：联网 NTP 校时，横屏大数字时钟（日期 + 七段数码时间）
- **传感器面板**：单独模式，由上位机从 LHM（Libre Hardware Monitor）周期推送
  CPU/GPU/RAM/DISK 数据（大数值 + 进度条 + 趋势折线 + 底栏 IP/WIFI 状态）

> **默认显示模式：时间屏幕。**
> 开机联网成功后默认只显示时间屏幕（表情包轮播 / 双模式轮流需在上位机“设置 → 显示与亮度”页手动切换）；
> 传感器面板为**独立模式**：需上位机“传感器面板”页点“应用并开始推送”后自动切过去；
> 未联网时时间屏幕不可用，自动降级播放表情包。

## 1. SD 卡布局

把 PC 端工具（`gif_prepare.py` / `run.bat`）生成的每个 `output/<名字>/` 文件夹
整体复制到 SD 卡的 `/gifs` 目录下，并改成英文/拼音名字：

```
SD 卡
└── gifs/
    ├── walk/            ← 一个 GIF
    │   ├── frames/
    │   │   ├── 0000.png
    │   │   ├── 0001.png
    │   │   └── ...
    │   ├── manifest.txt      (0000.png,80 ...)
    │   └── preview.gif       (可留可删，不影响)
    ├── jump/
    │   ├── frames/ ...
    │   └── manifest.txt
    └── idle/ ...
```

说明：
- 播放器先找 `<动画目录>/frames/0000.png`，找不到再找 `<动画目录>/0000.png`，两种都支持。
- 也可以不建 `/gifs`，直接把各 GIF 文件夹放到 SD 卡根目录（程序会自动回退扫描根目录）。
- `preview.gif` 不会被当作动画播放。
- 文件夹建议用英文/拼音命名（FAT32 中文名在部分读卡器下可能有编码问题）。

### 表情包播放画面布局（横屏 320x172）

表情包缩小后放在屏幕**左边**，右侧用竖线隔开，**预留 AI 文字区**（AI 功能暂未实现，当前留空）：

```
┌──────────────┬────────────────────┐
│  表情包       │   (AI 文字区，     │
│  (140x140)   │    当前留空)       │
└──────────────┴────────────────────┘
     竖线 x=152 →
```

布局参数都在 `config.h`：`ANIM_PANEL_X/Y/W/H`（左边表情包面板位置/大小）、
`ANIM_DIVIDER_X`（竖分隔线 x 坐标）、`DIVIDER_COLOR`（线颜色）。
表情包按比例缩小进面板（最近邻采样，不放大；比面板小的保持原始尺寸）。

## 2. 需要安装的 Arduino 库

| 库 | 用途 | 必须 |
| --- | --- | --- |
| **TFT_eSPI** | LCD 驱动 | ✅ |
| **PNGdec**（作者 bitbank2） | PNG 解码（支持透明合成） | ✅ |
| Adafruit_NeoPixel | GPIO38 状态灯（开机呼吸/播放主题色） | ✅（默认开启；不需要可在 `config.h` 里把 `USE_STATUS_LED` 改成 0） |

库管理器搜索安装：`TFT_eSPI`、`PNGdec`、`Adafruit_NeoPixel`。

## 3. 配置 TFT_eSPI（关键！）

需要满足：`ST7789_DRIVER`、`TFT_WIDTH 172 / TFT_HEIGHT 320`、正确的引脚、`USE_HSPI_PORT`，
以及字体 `LOAD_GLCD + LOAD_FONT2 + LOAD_FONT7`（font7 = 时钟用的大号七段数码字体）。

| 引脚 | GPIO | | 引脚 | GPIO |
| --- | --- | --- | --- | --- |
| MOSI | 45 | | CS | 42 |
| SCLK | 40 | | DC | 41 |
| RST | 39 | | Backlight | 48 |

两种配置方式（二选一）：

**方式一（推荐，本项目实际使用）**：改 `TFT_eSPI/User_Setup_Select.h`，
只放开 Waveshare 专用配置那一行，其余 setup 全部保持注释：

```cpp
#include <User_Setups/Setup_Waveshare_ESP32S3_LCD147.h>   // ← 只留这一行
```

该文件已内置正确的 ST7789 驱动、引脚和全部字体，无需再改。

**方式二**：直接改 `TFT_eSPI/User_Setup.h`，注释掉其它驱动/引脚，保留：

```cpp
#define ST7789_DRIVER
#define TFT_WIDTH  172
#define TFT_HEIGHT 320
#define TFT_MOSI 45
#define TFT_SCLK 40
#define TFT_CS   42
#define TFT_DC   41
#define TFT_RST  39
#define TFT_BL   48

// 重要：LCD 走 HSPI(SPI3)，SD 卡走 FSPI(SPI2)，两个 SPI 才不会冲突
#define USE_HSPI_PORT

// 字体（错误提示 + 时钟大数字）
#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT7

#define SPI_FREQUENCY       40000000
#define SPI_READ_FREQUENCY  20000000
```

> ⚠️ `USE_HSPI_PORT` 必须加：板上 SD 卡占用了 FSPI(SPI2)，
> TFT_eSPI 默认也用 SPI2 会冲突，必须让屏幕走 SPI3(HSPI)。
> ⚠️ 屏幕方向不需要改 TFT_eSPI，由工程 `config.h` 的 `LCD_ROTATION` 控制。

## 4. Arduino IDE 烧录设置

1. 打开工程：`AnimationPlayer/AnimationPlayer.ino`
2. 开发板：**ESP32S3 Dev Module**
3. 必须配置：
   - Flash Size: **16MB**
   - PSRAM: **OPI PSRAM**
   - USB CDC On Boot: **Enabled**（这样 `Serial` 走 USB 看调试信息）
4. 选择串口 → 上传

工程全部文件与 `.ino` 同目录（Arduino IDE 对多文件支持最省事的方式）：

```
AnimationPlayer/
├── AnimationPlayer.ino      ← 入口（setup/loop）
├── config.h                 ← 所有可调参数
├── LCDManager.h/.cpp        ← LCD 封装 (TFT_eSPI)
├── SDManager.h/.cpp         ← SD 卡封装 (FSPI)
├── AnimationManager.h/.cpp  ← 动画扫描/解析/播放
├── ClockManager.h/.cpp      ← 联网校时 / 时间屏幕 / Wi-Fi 保活
├── TelemetryServer.h/.cpp   ← TCP+JSON 遥测（Qt 上位机）
├── WebProvisioner.h/.cpp    ← 配网网页（浏览器，AP 模式 captive portal）
├── AppControl.h/.cpp        ← 运行时可调状态（上位机改模式/灯效）
└── SensorPanel.h/.cpp       ← 传感器面板（APP_SENSOR 单独模式，4 槽渲染）
```

## 5. 常用设置（config.h）

```cpp
// ===== 屏幕 =====
#define LCD_ROTATION  3             // 0/2=竖屏(172x320)  1/3=横屏(320x172，3=倒置180°)

// ===== GIF 动画 =====
#define ANIM_ROOT_DIR  "/gifs"     // 动画根目录
#define PLAYS_PER_GIF  3           // 每个 GIF 连续播放几遍再切换
#define FRAME_BG_RGB565 0x0000     // 透明背景合成色（0x0000=黑，0xFFFF=白）

// ===== 状态灯（GPIO38 WS2812）=====
#define USE_STATUS_LED 1           // 1=开，0=关（关掉可不用 Adafruit_NeoPixel 库）
#define LED_BRIGHTNESS 80          // 灯亮度上限(0~255)，想更柔和就调小
#define LED_UPDATE_MS 30           // 灯刷新间隔(ms)，越小越跟手

// ===== 开机动画 =====
#define BOOT_TEXT "-Yiuk-"         // 开机显示的品牌文字（白色居中）

// ===== 联网 & 配网 & 时间屏幕 =====
// 网络配置存 SD 上的 /wifi_config.json（最多 WIFI_CONFIG_MAX 个 {SSID,密码}，见 NetworkConfig），
// 启动时从文件读取，不再在 config.h 里写死连接网络：
//   - 无配置/全部连不上 → 自动开启配网热点(AP) esp32s3（开放网络，无密码），
//     配网方式二选一：① 手机/电脑连上热点后浏览器自动弹配网页（http://192.168.4.1）；
//     ② 上位机“设置 → 配网”页新增网络。保存后板子自动退出热点并连接新网络；
//   - 以下 WIFI_DEFAULT_* 仅在首次创建 /wifi_config.json 时填充一次（开发默认）。
#define WIFI_CONFIG_MAX       3            // 最多保存 3 个网络
#define WIFI_DEFAULT_SSID_1   "-YIUK-"    // 开发默认：电脑热点
#define WIFI_DEFAULT_PASS_1   "Der778899"
#define WIFI_DEFAULT_SSID_2   "Yiuk"      // 开发默认：手机热点
#define WIFI_DEFAULT_PASS_2   "12345678"
#define WIFI_CONNECT_TIMEOUT  5000         // 单个网络连接超时(ms)（运行中重连自动缩短到 1.5s）
#define AP_SSID                 "esp32s3"                // 配网热点名（开放网络，无密码）
#define AP_PROVISION_TIMEOUT_MS (10UL * 60 * 1000)        // 配网无人连接超时 → 深睡关机
#define AP_SLEEP_WAKE_MS        (15UL * 60 * 1000)        // 深睡后定时唤醒间隔（再试配网）
#define NTP_SERVER1 "ntp.aliyun.com"    // NTP 服务器
#define NTP_SERVER2 "ntp.ntsc.ac.cn"
#define TZ_OFFSET_SEC (8 * 3600)    // 东八区

// ===== 模式轮换 =====
#define EMOJI_PLAY_MS 30000         // 双模式轮流：表情包模式时长(ms)
#define CLOCK_PLAY_MS 10000         // 双模式轮流：时间屏幕时长(ms)
#define TEMP_EMOJI_PLAY_MS 10000    // 临时播放（AI/“播放”按钮）：表情包时长(ms)，到点自动切回原模式
```

## 6. 时间屏幕说明

横屏布局（`LCD_ROTATION` = 1/3 时屏幕为 320x172）：

```
┌──────────────────────────────────┐
│       2025-01-01  Wed            │  ← 日期（font2）
│                                  │
│     ▓▓:▓▓:▓▓  大号七段数码        │  ← 时间（font7，48px 高）
│                                  │
│            Yiuk                  │  ← 品牌小字（底部）
└──────────────────────────────────┘
```

工作方式：

- 开机从 SD 卡的 `/wifi_config.json` 读取网络配置（最多 3 个），按配置顺序（从上到下）尝试连接，
  成功后 NTP 校时（东八区）。配置文件不存在时用 `config.h` 的 `WIFI_DEFAULT_*` 创建（仅首次）。
- **无网络配置 / 全部连不上** → 自动开启配网热点 `esp32s3`（开放网络，无密码），
  LCD 显示 `SETUP MODE`、热点名与 IP（`Browser: 192.168.4.1`）。两种配网方式任选：
  - **网页配网（推荐，手机/电脑通用）**：手机/电脑连上热点后，系统会自动弹出一个配网页
    （captive portal；没自动弹就浏览器手动打开 `http://192.168.4.1`），输入你家/公司 Wi-Fi
    名称与密码点“保存并连接”即可。实现：AP 模式同时开 DNS(53) + HTTP(80)，
    任意域名解析到 `192.168.4.1`，任意路径 302 到 `/`（`WebProvisioner.h/.cpp`，
    用 ESP32 核心自带的 `DNSServer` + `WebServer`，无需额外装库）。
  - **上位机配网**：连上热点后，Qt 上位机“设置 → 配网”页添加 Wi-Fi（见 §7）。
  保存成功后板子自动退出热点、连接新网络（连不上会重新开热点，两种方式都可用）。
- 配网模式无人连接超过 `AP_PROVISION_TIMEOUT_MS`（默认 10 分钟）→ 深睡关机节能，
  每 `AP_SLEEP_WAKE_MS`（15 分钟）定时唤醒再试；网页/上位机有客户端在操作时会续期不关机。
- 已联网但 NTP 校时失败：时间屏幕暂不启用（表情包可正常播）。
- **增量重绘，不闪屏**：`ClockManager::draw()` 缓存上次画的日期/时间字符串，
  内容没变就完全不重绘；只有秒数变了才重绘时间那一行，日期一天才重绘一次，底部小字只画一次。
- **掉线检测 + 自动重连**：每 2s 检查一次 Wi-Fi 是否在线。热点突然关闭/断网时，
  屏幕右上角亮**红点**提示，并每隔 5s 尝试自动重连（连回后红点消失并立即重新校时）。
  连续重连 6 次失败会暂停 2 分钟再试，避免一直卡在重连上。
- **定时重新校时**：联网期间每 1 小时自动 NTP 校时一次，防止长时间运行后时钟漂移。
  参数在 `config.h` 的 `WIFI_POLL_MS / WIFI_RECONNECT_* / NTP_RESYNC_MS` 里可调。
- 星期用英文缩写（`Sun`/`Mon`…）：TFT_eSPI 内置字体不支持中文，想要中文星期需另嵌中文字库。
- 布局按屏幕高度比例计算（`h/5`、`h*2/3`），改旋转方向也不会跑偏。

相关文件：`ClockManager.h/.cpp`（联网校时 + 绘制 + Wi-Fi 保活）。

---

## 7. 调试

| 现象 | 检查 |
| --- | --- |
| 黑屏 | 背光 GPIO48 是否拉高；TFT_eSPI 的 User_Setup 引脚/驱动是否正确；`USE_HSPI_PORT` 是否加上 |
| 屏幕颜色红蓝颠倒 | 把 `config.h` 里 `PNG_RGB565_BIG_ENDIAN_PREF` 改成 `0` |
| LCD 提示 `SD ERROR` | SD 卡引脚 14/15/16/21；卡是否 FAT32 格式 |
| LCD 提示 `NO ANIMATION` | `/gifs` 下是否放了带 `manifest.txt` 的文件夹 |
| 时间屏幕不显示 | 看串口是否提示 `未连接网络`；Wi-Fi 是否 2.4G 频段；热点/密码是否正确 |
| 屏幕方向不对 | 改 `config.h` 的 `LCD_ROTATION`（0/2=竖屏，1/3=横屏） |
| 时间屏幕闪屏 | 新版已改为增量重绘（每秒只刷时间一行）；若仍闪屏确认烧录的是最新固件 |
| 右上角出现红点 | 说明 Wi-Fi 掉线了（比如热点被关），时间不再校时但仍继续走；会自动尝试重连，连上后红点消失 |
| 开机画面一半 logo 一半表情包 | 旧版清屏用了竖屏尺寸导致残留；新版已改用旋转后实际屏幕尺寸，并让表情包在开机动画播完后再开始 |
| 串口看日志 | 打开 Arduino IDE 串口监视器(115200) |

## 7. Qt 上位机遥测

板子联网后，会在 TCP 9999 端口开启 JSON 遥测服务（`TelemetryServer.h/.cpp`），
配合仓库根目录 `QT/` 的 Qt 上位机（CMake 工程）可实时查看：
板子基本状态、内存（堆/PSRAM）、SD 卡存储、网络上下行速率。

- 协议：上位机发 `{"cmd":"get_status"}` → 板子返回一行 `type=status` 的 JSON（按 `\n` 分隔）
  控制：`{"cmd":"set_mode","mode":"auto|emoji|clock|sensor"}`、
  `{"cmd":"set_led","style":"default|rainbow|white_fade|off"}` → 板子回 `type=ack` 确认
- 传感器面板（Qt“传感器面板”页，需固件含 `SensorPanel`）：
  - `{"cmd":"set_mode","mode":"sensor"}` → 切到传感器面板单独模式（数据未到时显示 `--`）
  - `{"cmd":"sensor_batch","items":[{"k":"cpu","v":65,"u":"%","min":0,"max":100,"s":"3.9 GHz · 62°C"},...]}`
    → 更新对应槽位；**槽位按 `k` 键（cpu/gpu/ram/disk）定位，本次 batch 未出现的槽位自动清空（显示 `--`）**
  - `{"cmd":"sensor_clear"}` → 清空全部槽位（回默认显示模式需另发 `set_mode`）
  - 周期：默认每 1s 一推，`SENSOR_UPDATE_MS`(500ms) 节流重绘；每槽保留 `SENSOR_HISTORY`(120) 点折线历史
- 表情包文件管理（Qt“表情包管理”页）：
  `{"cmd":"get_anim_list"}` 列出动画；`{"cmd":"put_file_start","path":"/gifs/...","size":N}`
  后跟随 N 字节裸数据上传文件；`{"cmd":"get_file","path":"..."}` 下发文件（预览用）；
  `{"cmd":"del_anim","name":"xx"}` 删除动画；
  `{"cmd":"rename_anim","old":"xx","new":"yy"}` 重命名动画（改名后板子自动重扫，无需再 reload）；
  上传/删除后发 `{"cmd":"reload_anims"}` 热重载
  - 上传/删除/重命名/刷新期间，板子会**全屏文字提示**（UPLOADING/DELETING/RENAMING/UPDATING），
    完成后自动恢复动画播放；这些操作不再触发重启（SD 遍历统一用 `delay(10)` 真阻塞喂看门狗）
- AI 基础配置（Qt“设置 → AI 设置”页，存板端 `/ai_config.json`）：
  - `{"cmd":"get_ai_config"}` → 板子回 `type=ai_config`（含 enabled/vendor/base_url/model/**api_key（明文，供上位机聊天页直接调用 DeepSeek；上位机日志已打码）**/api_key_set/api_key_masked/system_prompt）
  - `{"cmd":"set_ai_config","enabled":true,"vendor":"deepseek","base_url":"https://api.deepseek.com","model":"deepseek-chat","api_key":"sk-...","system_prompt":"..."}` → 板子保存到 `/ai_config.json` 并回 `type=ack`；
    **`api_key` 字段缺失或为空 = 保留板端已有 Key**（上位机没改就不传）；`system_prompt` 可含中文/引号/换行（协议已做 JSON 转义）
- 配网 / 网络配置（Qt“设置 → 配网”页，存板端 `/wifi_config.json`）：
  - **网页配网**（板子开热点后自动弹页，手机/电脑通用）：连上热点 `esp32s3`，浏览器打开
    `http://192.168.4.1` 即可填 Wi-Fi 保存（与上位机 TCP 配网互不冲突）
  - 命令 `get_wifi_config` → 板子回 `type=wifi_config`（含 `ap_mode` 与 `networks` 列表）
  - 命令 `add_wifi_config`（参数 `ssid` / `pass`）→ 新增/更新一个网络（最多 3 个，回 `type=ack`）；
    **板子处于配网热点模式时，保存成功后自动退出热点并连接新网络**
  - 命令 `clear_wifi_config` → 清空全部网络配置 → 板子进入配网模式（当前连接会断开）
  - 命令 `remove_wifi_config`（参数 `ssid`）→ 删除指定网络（配网页每行“删除”按钮；
    删光进入配网模式；删除当前连接的网络时自动重连剩余网络）
- 按名播放（AI function_calling / 上位机“表情包管理”页“播放”按钮都会发）：
  - 命令 `play_anim`（参数 `name`）→ 立即播放 `/gifs/<name>`（找不到回 `ok:false`）；
    **临时播放**：不改显示模式，**锁定该表情包连续循环播放** `TEMP_EMOJI_PLAY_MS`（默认 10s）
    后自动切回原模式；播放期间再次调用 → 立即切到新表情包并重新计时
    （不再像旧版那样永久切到表情包轮播）
- 板子 IP：联网时看串口日志 `[Clock] 已连接 ... , IP=192.168.137.x`（Windows 热点下板子一般是 .2）；
  配网模式下热点 IP 为 `192.168.4.1`（LCD 配网信息屏会显示），连上热点即可用该 IP 连接上位机或浏览器配网
- 端口：`config.h` 的 `TELEMETRY_PORT`（默认 9999）
- 版本号：`config.h` 的 `FW_VERSION`（上位机“基本状态”显示）
- 详细说明见 `QT/README.md`

### 7.1 传感器面板说明（APP_SENSOR 单独模式）

与上位机预览（`SensorPanelPreview`，320x172 逻辑画布）逐像素一致的布局：

```
┌───────────────────────────────────────────────────────────┐
│ ESP32 SENSOR PANEL                                        │
├──────────────┬──────────────┼────────────────────────────┤
│ CPU LOAD     │              │  GPU  77%   2.1 W          │
│    65%       │              │  ▓▓▓▓▓▓▓▓░░  ~趋势线~      │
│ 3.9GHz·62°C  │              │  RAM  …                    │
│  ~趋势折线~  │              │  DISK …                    │
├──────────────┴──────────────┴────────────────────────────┤
│  192.168.137.2                        WIFI CONNECTED     │
└───────────────────────────────────────────────────────────┘
```

- **左面板（CPU）**：标题 + font2 大号数值 + 附加信息行（如 `3.9 GHz · 62°C`）+ 底部趋势折线
- **右侧三槽（GPU/RAM/DISK）**：名称/数值一行 + 进度条（末端小趋势线）一行
- 槽位标题显示**所指派传感器的名字**（上位机 `sensor_batch` 的 `n` 字段，按槽位宽度截断；未指派显示默认 `CPU LOAD/GPU/RAM/DISK`）
- **底栏**：IP（中）/ WIFI 连接状态（右，已联网时淡绿）
- 数据来源：上位机从 LHM 拉取后发 `sensor_batch`；未出现在 batch 的槽位显示 `--`
- 该模式**不参与** `APP_AUTO` 轮换，需上位机手动切换；临时表情包播完也会自动切回本模式
- **自动回退**：进入传感器面板后，若超过 `SENSOR_NO_DATA_TIMEOUT_MS`（默认 5s）没收到
  `sensor_batch`（LHM 未运行 / 电脑休眠 / 上位机断开），自动切回时间屏幕并**持久化**
  （下次开机“上一次”即为时钟，不再空等推流）；重新推送数据或上位机再发 `set_mode sensor`
  即恢复。该参数在 `config.h` 调整。开机时若“上一次”为传感器面板，上位机连接后会自动开始推流。

## 8. 资源生产流程

```
Python 工具 (gif_prepare.py / run.bat)
   ↓ 生成 output/<名字>/ (frames + manifest.txt)
复制到 SD 卡 /gifs/<名字>/
   ↓
ESP32 开机 → 扫描 /gifs → 依次播放, 每个播 N 遍 → 循环
```
