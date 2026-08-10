# ESP32-S3-LCD-1.47 SD 卡动画播放器

在 Waveshare **ESP32-S3-LCD-1.47** 上循环播放 SD 卡里的多个 GIF 动画。
每个 GIF 单独一个文件夹，每个 GIF 连续播放 N 遍后再切换下一个，全部播完回到第一个（无限循环）。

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

## 2. 需要安装的 Arduino 库

| 库 | 用途 | 必须 |
| --- | --- | --- |
| **TFT_eSPI** | LCD 驱动 | ✅ |
| **PNGdec**（作者 bitbank2） | PNG 解码（支持透明合成） | ✅ |
| Adafruit_NeoPixel | GPIO38 状态灯/彩虹渐变 | ✅（默认开启；不需要可在 `config.h` 里把 `USE_STATUS_LED` 改成 0） |

库管理器搜索安装：`TFT_eSPI`、`PNGdec`、`Adafruit_NeoPixel`。

## 3. 配置 TFT_eSPI（关键！）

打开已安装的 `TFT_eSPI/User_Setup.h`，**注释掉其它全部驱动/引脚定义**，
只保留下面内容（粘贴到文件末尾也行，但要注意先把原有的驱动宏注释掉）：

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

// 字体（画错误提示要用）
#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4

#define SPI_FREQUENCY       40000000
#define SPI_READ_FREQUENCY  20000000
```

> ⚠️ `USE_HSPI_PORT` 必须加：板上 SD 卡占用了 FSPI(SPI2)，
> TFT_eSPI 默认也用 SPI2 会冲突，必须让屏幕走 SPI3(HSPI)。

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
└── AnimationManager.h/.cpp  ← 动画扫描/解析/播放
```

## 5. 常用设置（config.h）

```cpp
#define ANIM_ROOT_DIR  "/gifs"     // 动画根目录
#define PLAYS_PER_GIF  3           // 每个 GIF 连续播放几遍再切换
#define FRAME_BG_RGB565 0x0000     // 透明背景合成色（0x0000=黑，0xFFFF=白）

// 状态灯（GPIO38 WS2812）彩虹渐变
#define USE_STATUS_LED 1           // 1=开彩虹，0=关（关掉可不用 Adafruit_NeoPixel 库）
#define RAINBOW_UPDATE_MS 20       // 每步更新间隔(ms)，越小越平滑
#define RAINBOW_HUE_STEP 512       // 每步色相增量，越大转得越快（约2.6s一圈）
```

## 6. 调试

| 现象 | 检查 |
| --- | --- |
| 黑屏 | 背光 GPIO48 是否拉高；TFT_eSPI 的 User_Setup 引脚/驱动是否正确；`USE_HSPI_PORT` 是否加上 |
| 屏幕颜色红蓝颠倒 | 把 `config.h` 里 `PNG_RGB565_BIG_ENDIAN_PREF` 改成 `0` |
| LCD 提示 `SD ERROR` | SD 卡引脚 14/15/16/21；卡是否 FAT32 格式 |
| LCD 提示 `NO ANIMATION` | `/gifs` 下是否放了带 `manifest.txt` 的文件夹 |
| 串口看日志 | 打开 Arduino IDE 串口监视器(115200) |

## 7. 资源生产流程

```
Python 工具 (gif_prepare.py / run.bat)
   ↓ 生成 output/<名字>/ (frames + manifest.txt)
复制到 SD 卡 /gifs/<名字>/
   ↓
ESP32 开机 → 扫描 /gifs → 依次播放, 每个播 N 遍 → 循环
```
