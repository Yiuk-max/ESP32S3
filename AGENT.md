# AGENT.md — 本仓库操作注意事项（精简版）
以瞎猜接口为耻，以认真查询为荣。
以模糊执行为耻，以寻求确认为荣。
以臆想业务为耻，以人类确认为荣。
以创造接口为耻，以复用现有为荣。
以跳过验证为耻，以主动测试为荣。
以破坏架构为耻，以遵循规范为荣。
以假装理解为耻，以诚实无知为荣。
以自目修改为耻，以谨慎重构为荣。
> 只收录**经常遇到**或**危害大**的规则；一次性的修 bug 过程不写进来。**动手前先读完。**

## 1. 项目结构（速查）

```
ESP32S3-USB/AnimationPlayer/   # ESP32-S3 固件（Arduino IDE 工程）
  AnimationPlayer.ino          # 入口；config.h = 所有可调参数
  LCDManager / SDManager / AnimationManager / ClockManager / TelemetryServer / SettingsManager
QT/                            # Qt 上位机（Qt Creator 打开 CMakeLists.txt）
  MainWindow + TelemetryClient # UI 与 TCP+JSON 协议；pack_release.bat 一键打包
```

## 2. 工具铁律（危害大，务必遵守）

- **禁止并行调用 `multi_edit`**：曾因此发生文件内容交叉错乱（`config.h` 被覆盖成 `AnimationManager.h`）。一次只调一个，前一个成功再发下一个。
- 编辑前先 `read_file`；`multi_edit` 报 `string not found` 时**重新读取该文件**再拼 old_string。
- 大批改动后跑 `view_diff`，警惕“整个文件被替换成另一个文件的内容”。

## 3. 编译环境

- 固件**只能 Arduino IDE 编译**（无 arduino-cli）；依赖 TFT_eSPI / PNGdec / Adafruit_NeoPixel。
- Qt 用 Qt Creator 打开 `QT/CMakeLists.txt`；发布用 `QT/pack_release.bat`。

### Qt / CMake 位置（本机 Windows）

| 组件 | 路径 |
| --- | --- |
| Qt 版本（MinGW 64-bit） | `D:\QT\6.11.1\mingw_64` |
| Qt Creator Kit | `Desktop Qt 6.11.1 MinGW 64-bit` |
| MinGW 编译器 | `D:\QT\Tools\mingw1310_64\bin` |
| CMake | `D:\QT\Tools\CMake_64\bin\cmake.exe` |
| 构建目录 | `QT/build/Desktop_Qt_6_11_1_MinGW_64_bit-Release` |
| 可执行文件 | `QT/build/Desktop_Qt_6_11_1_MinGW_64_bit-Release/Esp32TelemetryPanel.exe` |

命令行增量构建（PowerShell）：

```powershell
cd QT/build/Desktop_Qt_6_11_1_MinGW_64_bit-Release
& "D:/QT/Tools/CMake_64/bin/cmake.exe" --build . --target Esp32TelemetryPanel -j4
```

> 冒烟测试：启动 exe 等待数秒无崩溃即通过；退出码 `0xC0000135`(DLL 缺失) 多为 shell 环境 PATH 问题，用 Qt Creator 运行。

## 4. 固件关键规则（改相关代码必读）

- **屏幕尺寸**：横屏(ROTATION=3)实际 320x172，清屏/布局必须用 `lcd.width()/height()`；用 config 的 `LCD_WIDTH/HEIGHT`（竖屏 172x320）会清屏只清一半、画面偏。
- **动画绘制绝不每帧清屏**：每帧画面恰好完整覆盖目标矩形，直接逐行覆盖旧帧；先清再画 = “黑屏闪一下”的频闪。
- **背光 PWM**：必须先 `tft.init()` 再 `ledcAttach(TFT_BL_PIN,...)`（TFT_eSPI 的 init 会强制拉高背光、覆盖 PWM 路由）。亮度 0~255，`set_brightness` 已实现。
- **动画名允许中文等 UTF-8**（SD 上就有中文文件夹名）；校验只拒绝 `/ \ : * ? " < > |` 与控制字符，千万别限成 ASCII 字母数字（否则中文名重命名/上传直接失败）。Qt 用 `toUtf8()` 发送即可。
- **PNG 回调**：`PNGDRAW` 只有 `y/iWidth/iPitch/iPixelType`，没有 `iHeight`，图片高度用 `png.getHeight()` 取。
- **SD/FAT**：`SD.rename` 不能覆盖已存在目标（先删旧）；改名时目录内不能有打开的文件句柄；上传文件走 `.part` 临时名收完再改名（原子生效）。
- **遥测协议**：TCP 9999，`\n` 分隔一行一个 JSON；`_rxBuf` 上限 1024。新增命令要 固件 `_handleCommand` + Qt `TelemetryClient` + 文档（README）三处同步。
- **JSON 字符串必须转义/还原**：`_extractParam`/`jsonValue` 只支持扁平 `"key":"value"`，读到下一个 `"` 就停，**不支持 `\\"` `\\n` 等转义**。含引号/换行的字段（如 AI 人格提示词）必须用专用转义读写：`AIConfig.cpp` 的 `jsonEscape`/`extractString`、Qt `TelemetryClient` 的 `jsonEscape`（两边配套）。
- **AI 配置**：存 `/ai_config.json`（`AIConfig.h/.cpp`）。**API Key 只存下位机（用户要求）**；`get_ai_config` 回传**明文 `api_key`**（上位机聊天页直接使用，TelemetryClient 日志对含 Key 的包打码），另带 `api_key_set`/`api_key_masked` 供设置页显示掩码；`set_ai_config` 的 `api_key` 缺失/为空 = 保留原 Key。AI 对话由**上位机** HTTPS 直连 DeepSeek（`ChatPage.h/.cpp`），function_calling（`play_emoji` 工具）已实现：上位机解析工具调用后发 `play_anim` 命令，板端 `AnimationManager::playByName` 按名字切动画并切到表情包模式；板端**右侧 AI 文字显示还没做**，布局已在 `config.h` 预留（`ANIM_DIVIDER_X`）。
- **删除/新增/重命名重启的真凶是 loopTask 栈溢出，不是看门狗**：`Animation` 含 `frames[256]`（≈4~5KB），`begin()` 排序里 `Animation t = anims[i];` 把 5KB 拷到栈上；loopTask 栈默认仅 **8KB**（core 的 `ARDUINO_LOOP_STACK_SIZE=8192`，可强符号覆盖 `getArduinoLoopTaskStackSize()` 加大）。开机时调用链浅（setup→begin）没事；从 TCP 命令链深处调用（loop→handle→_handleCommand→rename→begin）→ 栈溢出重启（曾实测：删除/新增/重命名必重启，且崩在 begin() 排序这一刻；喂看门狗无效，因为根本不是看门狗）。**大结构体排序禁止栈拷贝，用堆上临时区交换**。
- **喂看门狗仍要 `delay(10)`**：core 3.x `yield()` 只是 `vPortYield()` 不阻塞；`delay(ms)` = `vTaskDelay(ms/portTICK_PERIOD_MS)`，ESP32 tick 默认 100Hz → **`delay(1)` = `vTaskDelay(0)` 也不阻塞**。loop 任务默认没注册进 WDT（`loopTaskWDTEnabled=false`）。长 SD 操作仍建议 SD 遍历循环里 `delay(10)` 让 core1 空闲任务喂看门狗。
- **表情包文件操作期间盖全屏提示**：`TelemetryServer::showBusy/hideBusy`（英文，LCD 无中文字库）。删除/重命名/刷新是同步操作，提示必须在 `showBusy()` 里就地画；主循环 `isBusy()` 时 `delay(10)`+return。操作完成后动画由 `update()` 自动重画。
- **服务端监听**：IP 变化或 WiFi 掉线重连后要 `_server.end()+begin()` 重建监听，否则上位机连不上。

## 5. Qt 侧规则

- 背光滑块：拖动只更新标签、松手才发指令；状态轮询同步滑块用 `isSliderDown()` 跳过拖动中，防拽回。
- 启动 `run.bat` 用 `CREATE_NO_WINDOW` 隐藏黑窗（GUI 子系统）。
- 上传/重命名/删除的 ack 处理都在 `onCommandAcked`；列表刷新用 `m_pendingSelect` 自动选中新名称。
