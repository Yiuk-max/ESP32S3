# AGENT.md — AI 助手操作本仓库的注意事项与踩坑记录

> 本文档面向后续接手本仓库的 AI 助手 / 开发者，记录修改代码时必须遵守的规则
> 以及本项目特有的坑。**先读完再动手。**

## 1. 项目结构

```
ESP32S3/
├── ESP32S3-USB/                     # ESP32-S3 固件（Arduino IDE 工程）
│   ├── AnimationPlayer/
│   │   ├── AnimationPlayer.ino     # 入口（setup/loop）
│   │   ├── config.h                # ★ 所有可调参数（含表情包画面布局常量）
│   │   ├── LCDManager.h/.cpp       # TFT 封装（含背光 PWM 调光）
│   │   ├── SDManager.h/.cpp        # SD 卡封装
│   │   ├── AnimationManager.h/.cpp # 动画扫描/解析/缩放/绘制
│   │   ├── ClockManager.h/.cpp     # 时钟屏 / 联网校时 / Wi-Fi 保活
│   │   ├── TelemetryServer.h/.cpp  # TCP+JSON 遥测 + 表情包文件管理
│   │   └── SettingsManager.h/.cpp  # /config.json 持久化（模式/灯效/亮度）
│   └── README.md                   # 固件侧文档（协议、布局说明）
└── QT/                              # Qt 上位机（CMake 工程，Qt Creator 打开）
    ├── CMakeLists.txt              # 已设 WIN32_EXECUTABLE（无黑框）+ 图标
    ├── MainWindow.h/.cpp           # 面板 UI（监控/控制/表情包管理 三页）
    ├── TelemetryClient.h/.cpp      # TCP 客户端 + JSON 协议解析
    ├── tools/                      # gif_prepare.py + run.bat（构建后复制）
    ├── usage.txt / README.md       # 文档
    └── pack_release.bat            # 一键打包免安装 release
```

## 2. ⚠️ 工具使用铁律（最高优先级，血的教训）

### 2.1 绝对禁止并行调用 `multi_edit`
- 该工具明确声明 **"cannot be called in parallel with any other tools, including itself"**。
- 曾有一次在一条消息里同时发起多个 `multi_edit`（不同文件），结果发生**文件内容交叉错乱**：
  `config.h` 被整文件覆盖成了 `AnimationManager.h` 的内容（原配置几乎全部丢失），
  而 `AnimationManager.h` 的修改又没写进去，其余调用还报“路径错误”。
- **正确做法**：一次只调用一个 `multi_edit`，前一个成功后再发下一个；不同文件也**不要**并行。
- 如果是小改动，尽量合并进**同一个文件的一次 `multi_edit`（多 edits 数组）**里，减少调用次数。

### 2.2 编辑前必须 `read_file`，失败时更要重新读
- 每次编辑前先 `read_file` 拿最新内容（用户/IDE/别的工具可能改过文件）。
- `multi_edit` 报 `string not found` 时，**先重新读取该文件**再构造 old_string——
  文件内容可能已经和你记忆中的不一样了（比如上面那种错乱）。
- 不要凭旧记忆拼 old_string，行首空格/制表符都要精确匹配。

### 2.3 大批量改动后必须用 `view_diff` 核对
- 所有编辑完成后跑一次 `view_diff`，重点看：
  - 是否出现“整个文件被替换成另一个文件内容”的异常 diff（尤其同名/相似文件，如 `config.h` 与 `AnimationManager.h`）；
  - 是否有多余/丢失的改动。
- 若 diff 里出现 `+` 侧整段是别的文件的内容，说明文件被污染，立即修复。

### 2.4 用 Edit 工具改文件，不要用 shell 重定向
- 修改代码一律用 `multi_edit`；不要在终端里 `sed/awk/>` 改写源文件。

## 3. 编译/构建环境（本机无法编译）

### 3.1 固件
- **只能在 Arduino IDE 里编译**，环境里没有 `arduino-cli`（PATH 里找不到）。
  需要验证语法时只能人工 code review，或让用户在 Arduino IDE 里编译。
- 板卡配置：`ESP32S3 Dev Module`，Flash 16MB，PSRAM = OPI PSRAM，USB CDC On Boot = Enabled。
- 依赖库（Arduino 库管理器）：`TFT_eSPI`、`PNGdec`（bitbank2）、`Adafruit_NeoPixel`。
- 编译注意：
  - `config.h` 被 `AppControl.h` `#include`（`brightness` 字段默认值用 `LCD_BRIGHTNESS`），
    所以 `config.h` 里的 `#pragma once` 很重要，别写重复定义。
  - 屏幕走 HSPI(SPI3)、SD 卡走 FSPI(SPI2)，`USE_HSPI_PORT` 不能动。

### 3.2 Qt 上位机
- 用 Qt Creator 打开 `QT/CMakeLists.txt` 构建（GUI 子系统，无控制台黑框）。
- 打包用 `QT/pack_release.bat`（Release 构建 + windeployqt + 打 zip）。

## 4. 固件侧实现细节与坑

### 4.1 背光 PWM 调光（亮度）
- **顺序不能错**：必须先 `tft.init()` 再 `ledcAttach(TFT_BL_PIN, ...)`。
  原因：TFT_eSPI 的 `init()` 在 User_Setup 定义了 `TFT_BL=48` 时会执行
  `pinMode(48, OUTPUT); digitalWrite(48, HIGH)` 强制拉满背光，**覆盖掉之前 ledcAttach 的引脚路由**。
- 亮度范围 0~255（duty 0~`2^LCD_BL_RES_BITS-1`）。0 = 黑屏。
- 配置：`LCD_BRIGHTNESS`（默认 120）、`LCD_BL_FREQ_HZ`、`LCD_BL_RES_BITS` 都在 `config.h`。
- 上位机命令：`{"cmd":"set_brightness","level":N}`，落盘到 `/config.json` 的 `brightness` 字段。

### 4.2 屏幕旋转与尺寸
- 横屏 = `LCD_ROTATION 3`，实际尺寸 **320x172**（不是 config 里的 `LCD_WIDTH 172 / LCD_HEIGHT 320`，那是竖屏值）。
- **清屏/画布局必须用 `lcd.width()/lcd.height()`**（跟随旋转），用 `LCD_WIDTH/LCD_HEIGHT` 会导致
  只清一半、开机 logo 残留（本项目修过的老 bug）。

### 4.3 表情包画面布局（左移 + 右侧预留 AI 文字区）
- 布局常量在 `config.h`：`ANIM_PANEL_X/Y/W/H`（当前 6/10/140/152）、`ANIM_DIVIDER_X`（=152 竖线）、`DIVIDER_COLOR`。
- `AnimationManager::drawFrame`：源图按比例缩小进左面板（不放大），最近邻采样；
  **绝对不要每帧清屏**——每帧缩放后的画面恰好完整覆盖整个目标矩形，直接逐行覆盖旧帧即可；
  若每帧先清屏再重画，会“黑屏→闪一下”的**频闪**（README 里明确警告过这个坑）。
  面板四周留白和右侧分隔线由 `drawStaticLayout()` 画好并保持；换动画/首次播放才整屏清一次。
- **主题色统计在原始分辨率上做**（缩放前），否则取色会偏。
- `pngDrawCallback` 是静态回调，用全局 `animMgr` 访问成员（`animMgr.targetW` 等），
  行缓冲 `line[]/out[]` 是 `static`（PNG_LINE_MAX=320 够横屏）。
- 底部 IP 叠加用 `drawTextAt(ANIM_DIVIDER_X/2, ...)` 压在左面板底部，别用整屏居中的 `drawTextCentered`。

### 4.3a PNGdec 的 PNGDRAW 结构体字段（编译坑）
- `PNGDRAW`（`png_draw_tag`）**只有** `int y` / `int iWidth` / `int iPitch` / `int iPixelType`，
  **没有 `iHeight`**（图片总高度在 `PNG` 对象上）。
- 在回调里取图片总高度：`animMgr.png.getHeight()`（回调期间该 PNG 对象正在解码，可直接调用）。
- 宽度是 `pDraw->iWidth`、当前行号是 `pDraw->y`。

### 4.4 SD 卡（FAT32）文件操作
- **目录重命名**：`SD.rename(old, new)` 要求改名期间目录内**没有打开的文件句柄**
  （本项目帧文件都是“打开→读完→关闭”，所以 OK）。FAT 重命名**不能覆盖已存在目标**，改名/收文件前需先删旧。
- 文件接收用 `.part` 临时文件 + 收完再 rename 成正式名（原子生效，半截文件不会用正式名出现）。
- 删除目录用“先收集子项再递归删”的方式，迭代中直接删会破坏 FAT 目录迭代导致崩溃/重启。
- 大量 SD 遍历/删除时记得 `yield()` 喂看门狗。
- 动画名称**允许中文等 UTF-8 字符**（SD 上本来就有中文文件夹名且能正常播放）。
  板端 `_renameAnim` / 上位机 `onRenameAnim` 的校验**不要**限制成 ASCII 字母数字——
  否则中文名动画（如“小狗”）重命名会被直接拒绝（曾有实测 bug）。
  只拒绝路径分隔符 `/`、`\\` 与 FAT 非法字符 `: * ? " < > |` 及控制字符；
  上位机发送用 `line.toUtf8()`，板端 `_extractParam` 按字节提取字符串值，中文可正常透传。

### 4.5 遥测协议
- TCP 9999，按 **`\n` 分隔一行一个 JSON**，`_rxBuf` 上限 256 字节（命令都很短）。
- 新增命令要在 `_handleCommand` 的 if-else 链里加分支，同时 Qt `TelemetryClient` 加对应发送函数。
- `get_status` 回 `type=status`；控制命令回 `type=ack`（cmd+ok）。
- 服务端监听 socket 在 IP 变化或 WiFi 掉线重建时要重建（`_server.end() + begin()`），否则上位机连不上。

### 4.6 模式轮换
- `auto` 模式：表情包 `EMOJI_PLAY_MS` 与时钟屏 `CLOCK_PLAY_MS` 轮播；`emoji` / `clock` 为锁定单模式。
- 上传期间 `telemetry.isUploading()` 为真，主循环暂停动画推进，避免写 SD 与解码抢资源。

## 5. Qt 侧实现细节与坑

### 5.1 控制页背光滑块
- 滑块范围 0~255，**拖动时只更新标签，松手 `sliderReleased` 才发 `set_brightness`**（避免拖一下发几十条）。
- 状态轮询（3 秒）回包同步滑块时用 `isSliderDown()` 判断：**正在拖动时跳过同步**，否则滑块会被拽回原位。
- 断开连接时把滑块重置回 120（与板端默认 `LCD_BRIGHTNESS` 一致）。

### 5.2 QProcess 隐藏黑窗
- GUI 子系统程序调用 `tools/run.bat` 默认会弹 cmd 黑框，用
  `setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a){ a->flags |= CREATE_NO_WINDOW; })`
  隐藏（需 `#include <windows.h>` + `NOMINMAX`）。

### 5.3 表情包管理页
- 按钮：刷新列表 / 上传 GIF / 重命名 / 删除选中；未连接时全部 disable。
- 重命名流程：选中项 → `QInputDialog` 预填当前名 → 过滤非法字符 → 发 `rename_anim` →
  ack 成功后 `requestAnimList()` 刷新并用 `m_pendingSelect` 自动选中新名称。
- 上传流程：Qt 调 `tools/run.bat`（Python+Pillow+numpy）处理 GIF → `put_file_start` + 裸字节逐文件传
  → 全传完发 `reload_anims` 热重载（上传/删除后板端会重扫，重命名则板端自动重扫）。

## 6. 常见操作 checklist

- [ ] 改文件前 `read_file`；一次只调一个 `multi_edit`
- [ ] 涉及 `config.h` / `AnimationManager.h` 等相似文件时，改完立刻 `read_file` + `view_diff` 双确认
- [ ] 固件改完无法本地编译 → 仔细 code review 再交付给用户去 Arduino IDE 编译
- [ ] 新增协议命令：固件 `_handleCommand` + Qt `TelemetryClient` 发送函数 + 文档（README）三处同步
- [ ] 布局/亮度等常量改动后，README 里的说明（`ESP32S3-USB/README.md`、`QT/README.md`）一起更新
