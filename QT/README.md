# ESP32-S3 遥测面板（Qt 上位机）

连接板子后，以 **TCP + JSON** 每秒获取并显示：
板子基本状态 / 内存使用 / 存储使用 / 网络使用（上、下行速率）。

## 环境要求

- Qt **5.15** 或 **Qt 6.x**（需要 `Widgets` + `Network` 两个模块）
- Qt Creator（自带 CMake 支持），或任意带 CMake 的工具链
- 编译器：MinGW / MSVC / GCC / Clang 均可（MSVC 已在 CMake 里加了 `/utf-8`）

## 本机开发环境（Qt / CMake 位置）

当前开发机（Windows）实际使用的工具链，换电脑/重装后按此恢复：

| 组件 | 路径 |
| --- | --- |
| Qt 安装根目录 | `D:\QT` |
| Qt 版本（MinGW 64-bit） | `D:\QT\6.11.1\mingw_64`（含 `bin\qmake.exe`） |
| Qt Creator Kit | `Desktop Qt 6.11.1 MinGW 64-bit` |
| MinGW 编译器 | `D:\QT\Tools\mingw1310_64\bin`（`g++.exe`） |
| CMake | `D:\QT\Tools\CMake_64\bin\cmake.exe` |
| Qt Creator 构建目录 | `QT\build\Desktop_Qt_6_11_1_MinGW_64_bit-Release` |
| 可执行文件 | `QT\build\Desktop_Qt_6_11_1_MinGW_64_bit-Release\Esp32TelemetryPanel.exe` |

> 换机器后路径不同：Qt Creator 里重新选 Kit 即可；命令行/打包路径在
> `pack_release.bat` 顶部用 `QT_PREFIX_OVERRIDE` / `MINGW_BIN_OVERRIDE` / `CMAKE_BIN_OVERRIDE` 覆盖。

## 编译（Qt Creator）

1. `Qt Creator` → `打开项目` → 选择本目录的 `CMakeLists.txt`
2. 选择 Kit（`Desktop Qt 6.11.1 MinGW 64-bit`），点 `配置项目`
3. 按 `Ctrl+B` 构建，`Ctrl+R` 运行

命令行编译（可选，PowerShell 示例）：

```powershell
# 增量构建（构建目录已存在时）
cd QT/build/Desktop_Qt_6_11_1_MinGW_64_bit-Release
& "D:/QT/Tools/CMake_64/bin/cmake.exe" --build . --target Esp32TelemetryPanel -j4

# 首次配置（生成构建目录）
& "D:/QT/Tools/CMake_64/bin/cmake.exe" -S QT -B QT/build/Desktop_Qt_6_11_1_MinGW_64_bit-Release `
    -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_PREFIX_PATH="D:/QT/6.11.1/mingw_64" `
    -DCMAKE_CXX_COMPILER="D:/QT/Tools/mingw1310_64/bin/g++.exe"
```

> 一键 Release 打包：双击 `QT/pack_release.bat`（自动定位 Qt/MinGW/CMake，产出免安装 zip）。

## 使用方法

1. 先给板子烧录固件（固件需包含 `TelemetryServer` 与 `AppControl`，见 `ESP32S3-USB/AnimationPlayer/`），
   确保板子已连上电脑热点（串口日志会打印 `[Telemetry] TCP 遥测服务已启动, 端口=9999`）。
2. 从串口日志里看板子 IP（`[Clock] 已连接 -YIUK-, IP=192.168.137.x`）。
3. 上位机填 **板子 IP**（Windows 热点下第一块板子一般是 `192.168.137.2`）和端口 **9999**，点 `连接`。

   > 程序是 **GUI 子系统**：启动没有黑框 cmd 控制台，关闭窗口即正常退出。
   > 上传 GIF 时调用的 `cmd` 窗口也会被隐藏。
4. 连接成功后面板每秒自动刷新；下方日志区可看到往返的 JSON。
   > 连接断开后会自动重连（每 10 秒尝试一次，最多 10 次）：电脑从睡眠/断网/板子重启中恢复后无需手动重连。
5. 切到 **设置** 页面 → **显示与亮度** 子页，可点选：
   - **背板 RGB 灯**：默认（跟随播放画面主题色）/ 彩虹渐变 / 白色渐变（呼吸）/ 关闭
   - **显示模式**：时间屏幕（**默认**）/ 表情包轮播 / 双模式轮流（表情包 ↔ 时间屏幕）/ 传感器面板（单独模式，需在“传感器面板”页推送数据）
   点选后立即发送到板子，下方会显示“已应用”或“应用失败”。
6. 切到 **表情包管理** 页面，可：
   - 查看板端 `/gifs` 下已装的表情包列表，点选自动下载第一帧预览；
   - 点 **播放**：立即播放选中的表情包，**锁定该表情包循环播 10s 后自动切回原显示模式**（同 AI 调用逻辑，再点一次重新计时）；
   - 点 **上传 GIF**：选一个原始 `.gif` → 确认名称 → 上位机自动调用
     `tools/run.bat`（Python + Pillow + numpy）裁剪缩放到 160×160、降帧去重、
     生成 `manifest.txt` 和帧序列，然后通过 TCP 上传到板子 SD 卡并热加载；
   - 点 **删除选中** 删除板端某个动画目录。

   > 上传依赖 Python 3 + Pillow + numpy，安装时务必勾选 *Add Python to PATH*。
   > 编译后 `tools/`（含 `gif_prepare.py` 与 `run.bat`）会自动复制到可执行文件旁。
7. 切到 **设置** 页面 → **AI 设置** 子页，可修改板端 AI 基础配置（存 `/ai_config.json`，重启不丢）：
   - **启用 AI 功能** 开关、**模型商**（目前仅 DeepSeek）、**API 地址**（默认 `https://api.deepseek.com`）、
     **模型**（`deepseek-chat` / `deepseek-reasoner`，可手动输入）、**API Key**（密码框，留空 = 不修改板端已有 Key）、
     **AI 人格/系统提示词**；点页面右下角 **保存** 按钮即写回板端。
   - 板端 **不把 API Key 明文回传**，界面只显示掩码（如 `sk-****xxxx`）。
8. 切到 **AI 对话** 页面，可和板子的 AI 助手聊天（**对话由上位机直接 HTTPS 调 DeepSeek**）：
   - **API Key 只使用板端保存的 Key**（Key 存在板子 `/ai_config.json`，`get_ai_config` 回传明文，
     上位机日志对含 Key 的包已打码）。模型自动同步自板端 AI 配置
     （也可在 设置→AI 设置 页改）。
   - 底部为 **web 聊天风格输入框**：Enter 发送、Shift+Enter 换行（支持多行自动增高）。
   - AI 回复期间，顶部模型名 `deepseek` 右侧显示 **●●● 正在思考**（点点动画），回复完成后自动消失。
   - AI 判定需要配表情包时，会通过 **function_calling** 调用 `play_emoji` 工具，
     上位机解析出表情包名后发 `play_anim` 命令让板子立即播放。**内部工具调用不展示在对话区**
     （成功播放无提示；参数无效/板子未连接/播放失败等异常才以红色提示显示）。
     **临时播放**：锁定该表情包连续播 10s 后自动切回原显示模式；10s 内再次调用则切到新表情包并重新计时。
     每次成功回复后会在气泡下方显示**总耗时**（含工具调用轮次）。
   - 板端可用表情包列表（连接后自动拉取）会注入 AI 的 system prompt，保证 AI 调用时名称准确。
   - 想测 function_calling，可在 **设置 → AI 设置** 页把人设写成引导语，例如：
     “你是这台表情包播放器的小助手，用户提到情绪/动作/需求时，主动调用 play_emoji 播放合适表情包。”
9. 切到 **传感器面板** 页面，可把电脑的硬件实时数据（CPU/GPU/内存/磁盘）推上板子显示：
   - 前置：本机运行 **Libre Hardware Monitor**（勾选 Start Minimized，默认 http://localhost:8085/data.json）。
   - 点 **刷新列表** 采集传感器；点右侧预览中的位置（CPU/GPU/RAM/DISK）后，点左侧列表指派传感器到该位置；
     槽位标题会**显示该传感器名**（按位置宽度截断，与板端一致）。**再次点击已指派项 = 取消指派**
     （绿色圆圈消失）；同一传感器换位置时自动从原位置移走。不指派会自动填常用默认值（找不到就留空）。
     每个位置可配进度条量程（LHM 的 Max 或默认 100/105）。
   - 点 **应用并开始推送**：上位机发 `set_mode sensor` 切到板端传感器面板，然后按所选周期
     （默认 1s，可 0.5~10s）周期拉取 LHM 并推送 `sensor_batch`。
   - 板端槽位**按 `k` 键（cpu/gpu/ram/disk）定位**，未在 batch 里的槽位显示 `--`（取消指派后板端自动清空）；
     传感器暂不可用时该槽跳过推送，板端同样显示 `--`。
   - 点 **停止** 只停止推送（板子保留上次画面）；点 **清空板端** 发 `sensor_clear` 清空板端槽位
     （回时钟/表情包等模式需在“设置 → 显示与亮度”页手动切换）。
   - **连接后自动恢复监控**：若板子**上一次显示模式是传感器面板**（开机后保持），
     上位机连上后会检测到并**自动开始推流一次**（无需手动点“应用并开始推送”）——
     前提是已采集到 LHM 数据（列表有指派槽位）；数据未就绪会自动等 LHM 拉取完成后再推。
   - **板端 5s 无数据自动回时间屏幕**：板子进入传感器面板后，若**超过 5 秒没收到
     `sensor_batch`**（LHM 未运行 / 电脑休眠 / 上位机断开），会自动切回时间屏幕并持久化
     （下次开机“上一次”即为时钟，不再空等推流）。上位机检测到板端已不在传感器模式时，
     也会**自动停止推送**并提示，避免“上位机在推、板子显示时钟”的脱节。
   - 底部状态栏与板端一致：IP / WIFI 连接状态。
10. 切到 **设置** 页面 → **配网** 子页，可管理板端保存的网络配置（存 `/wifi_config.json`，最多 3 个）：
      - 板子无网络配置或全部连不上时，会自动开启配网热点 `esp32s3`（开放网络，无密码）并显示在 LCD 上；
      - **手机/电脑连上该热点后，浏览器会自动弹出配网页**（captive portal；没自动弹就手动打开
        `http://192.168.4.1`），输入你家/公司 Wi-Fi 名与密码点“保存并连接”即可（网页配网与上位机互不冲突）；
      - 用本程序配网：连上热点后，**本程序会自动连接板子热点 IP 192.168.4.1 并自动进入“设置 → 配网”页**
        （也可在“监控”页手动把板子 IP 填 192.168.4.1、端口 9999 后点连接）；
        然后输入 Wi-Fi 名（SSID）与密码，点 **添加**，板子保存后自动退出热点并连接新网络（连接顺序 = 配置顺序，从上到下）；
      - 列表每行带 **删除** 按钮：可删除单个网络；删除当前连接的网络时板子自动重连剩余网络，
        删光后板子进入配网模式（当前连接会断开）；
      - 连接板子时（监控页 `本地 IP` / 设置→配网页提示条）会显示板子是否处于配网模式。

## 本地配置（config.json）

上位机启动时自动读取**可执行文件旁的 `config.json`**，没有则用默认参数新建一份；
后续连接/修改会自动写回，重启后沿用上次的参数：

| 字段 | 默认值 | 含义 |
| --- | --- | --- |
| `host` | `192.168.137.2` | 上次连接用的板子 IP |
| `port` | `9999` | 上次连接用的遥测端口 |
| `log_freq_ms` | `3000` | 状态/日志刷新频率(ms)，`0`=关闭自动刷新 |

```json
{
    "host": "192.168.137.2",
    "port": 9999,
    "log_freq_ms": 3000
}
```

- **保存时机**：点“连接”时记录 IP/端口（无论成功失败都记住用户输入）；控制页改日志刷新频率时立即保存。
- **自动连接**：启动时成功读取到上次配置，会用上次的 IP/端口**自动尝试连接一次**（首次启动/配置文件损坏回退默认值时不会自动连）；
  失败则在连接区显示“连接失败”，手动点“连接”即可重试。
- 配置文件跟随程序走（免安装，无需写注册表），删除该文件即恢复默认参数。

## 开机自启动

“监控”页连接框右侧有 **开机自启动（托盘运行）** 复选框：

- 勾选 → 在系统“启动”文件夹创建快捷方式（`ESP32TelemetryPanel.lnk`，带 `--tray` 参数），
  开机自动运行本程序并**直接进入系统托盘**（不弹主窗口，双击托盘图标恢复）；
- 取消勾选 → 删除该快捷方式。

> **绝不修改注册表**：只增删“启动”文件夹里我们自己命名的这一个快捷方式，
> 不写 `HKCU/HKLM` 的 Run 键，也不影响其它自启动项。
> 命令行也可用 `Esp32TelemetryPanel.exe --tray` 直接以托盘方式启动。

## 打包 / 发布（生成免安装 release）

双击运行 `pack_release.bat`，自动完成全部打包流程：

1. 自动定位 Qt / MinGW / CMake（找不到时编辑脚本顶部 `QT_PREFIX_OVERRIDE` / `MINGW_BIN_OVERRIDE` / `CMAKE_BIN_OVERRIDE` 手动指定）；
2. 以 **Release** 模式构建；
3. 用 `windeployqt` 收集 Qt 运行库（DLL + `platforms/` 等插件 + MinGW 编译器运行时）；
4. 组装到 `release\`：exe + 运行库 + `tools\`（GIF 工具）+ `usage.txt`；
5. 生成 `release\Esp32TelemetryPanel_v<版本号>.zip`，解压即用（目标机器无需装 Qt）。

> 每次打包会清空 `release\` 重建，避免残留旧文件；
> 版本号自动从 `CMakeLists.txt` 的 `project(... VERSION 1.0.0)` 读取。

## 通信协议（JSON，按行分隔）

上位机 → 板子（请求）：

```json
{"cmd":"get_status"}                              // 获取状态
{"cmd":"set_mode","mode":"auto"}               // 显示模式：auto(轮流)/emoji/clock/sensor
{"cmd":"set_led","style":"rainbow"}            // 灯效：default/rainbow/white_fade/off
{"cmd":"get_ai_config"}                          // 读 AI 基础配置
{"cmd":"set_ai_config","enabled":true,"vendor":"deepseek","base_url":"https://api.deepseek.com","model":"deepseek-chat","system_prompt":"..."}
                                                // 写 AI 配置；api_key 字段缺失/为空=保留板端已有 Key
{"cmd":"play_anim","name":"happy"}             // 立即播放 /gifs/happy（临时播 10s 后自动切回原模式）
{"cmd":"sensor_batch","items":[
    {"k":"cpu","v":65.0,"u":"%","min":0,"max":100,"s":"3.9 GHz · 62°C"},
    {"k":"gpu","v":77.0,"u":"%","min":0,"max":100,"s":"2.1 W"},
    {"k":"ram","v":8.4,"u":"GB","min":0,"max":16,"s":"8.4/16GB"},
    {"k":"disk","v":200.0,"u":"GB","min":0,"max":512,"s":"200/512GB"}
  ]}                                             // 传感器面板数据；槽位按 k 键定位，未出现的槽位板端自动清空(--)
{"cmd":"sensor_clear"}                           // 清空板端传感器面板（回原模式需另发 set_mode）
{"cmd":"get_wifi_config"}                        // 读板端网络配置列表（配网页用）
{"cmd":"add_wifi_config","ssid":"mywifi","pass":"mypass"}
                                                    // 新增/更新一个网络（最多 3 个；配网模式下保存后自动连接）
{"cmd":"clear_wifi_config"}                      // 清空全部网络配置 → 板端进入配网模式
{"cmd":"remove_wifi_config","ssid":"mywifi"}    // 删除单个网络（配网页每行“删除”按钮；删光进配网模式）
{"cmd":"ping"}                                    // 连通性测试
```

板子 → 上位机（网络配置响应，配网页用）：

```json
{"type":"wifi_config","count":2,"ap_mode":true,
 "networks":[{"ssid":"mywifi","pass":"mypass"},{"ssid":"office","pass":"123456"}]}
```

> `ap_mode=true` = 板子当前处于配网热点模式（无网络配置或全部连不上）。

板子 → 上位机（AI 配置响应）：

```json
{"type":"ai_config","config":{"enabled":true,"vendor":"deepseek","base_url":"https://api.deepseek.com","model":"deepseek-chat","api_key":"sk-实际明文Key","api_key_set":true,"api_key_masked":"sk-****xxxx","system_prompt":"..."}}
```

> `api_key` 为明文（Key 存板子，聊天页直接使用）；上位机日志区对含 Key 的 `ai_config` 包**打码**，不会显示明文。

板子 → 上位机（控制指令确认，一行 JSON）：

```json
{"type":"ack","cmd":"set_mode","ok":true}
```

> `ok=false` 表示参数不识别（如 `mode` 写错）。

板子 → 上位机（状态响应，一行 JSON）：

```json
{
  "type": "status",
  "ts": 1720000000,
  "board": {
    "chip": "ESP32-S3", "cores": 2, "freq": 240,
    "fw": "0.10.0", "mode": "clock", "led": "rainbow",
    "uptime_ms": 123456, "local_ip": "192.168.137.2", "ap": false
  },
  "memory": {
    "heap_total": 306672, "heap_free": 198000, "heap_min_free": 150000,
    "psram_total": 8388608, "psram_free": 7000000
  },
  "storage": {
    "ready": true, "total": 16000000000, "used": 2000000000
  },
  "network": {
    "connected": true, "rssi": -45,
    "upload_bps": 1024, "download_bps": 2048
  }
}
```

字段说明：

| 分组 | 字段 | 含义 |
| --- | --- | --- |
| board | chip / cores / freq | 芯片型号 / 核心数 / 主频 MHz |
| board | fw | 固件版本（`config.h` 的 `FW_VERSION`） |
| board | mode | 显示模式：`clock`(时间，默认) / `emoji`(表情包轮播) / `auto`(双模式轮流) / `sensor`(传感器面板) |
| board | led | 灯效样式：`default` / `rainbow` / `white_fade` / `off` |
| board | uptime_ms | 开机运行时长 ms |
| board | local_ip | 板子本地 IP（配网模式 = 热点 IP） |
| board | ap | 板子是否处于配网热点(AP)模式（无网络配置或全部连不上时自动开启） |
| memory | heap_total / heap_free / heap_min_free | 堆总量 / 当前空闲 / 历史最小空闲（字节） |
| memory | psram_total / psram_free | PSRAM 总量 / 空闲（字节） |
| storage | ready / total / used | SD 卡是否就绪 / 总容量 / 已用（字节） |
| network | connected / rssi | Wi-Fi 是否在线 / 信号强度 dBm |
| network | upload_bps | 上行速率（板→上位机），字节/秒 |
| network | download_bps | 下行速率（上位机→板），字节/秒 |

> 注：上下行速率统计的是**遥测连接自身的流量**（自上次状态请求以来的平均，自动适配刷新频率），板子其它联网功能较少，可作为实时网络负载参考。

## 文件结构

```
QT/
├── CMakeLists.txt          ← Qt Creator 打开这个（GUI 子系统 + 图标）
├── main.cpp                ← 程序入口
├── Autostart.h/.cpp        ← 开机自启动（“启动”文件夹快捷方式，不碰注册表）
├── LocalConfig.h/.cpp      ← 本地配置（config.json：IP/端口/日志刷新频率，启动读取+变更保存）
├── MainWindow.h            ← 主窗口类声明（所有成员/槽/控件指针）
├── MainWindow.cpp          ← 构造函数 + 监控页 + 设置页容器 + 连接/状态/通用工具
├── MainWindowControlPage.cpp ← 设置页·显示与亮度子页（灯效 / 显示模式 / 亮度）
├── MainWindowWifiPage.cpp   ← 设置页·配网子页（板端网络配置管理）
├── MainWindowGifPage.cpp   ← 表情包管理页（列表 / 预览 / 播放 / 上传 / 删除）
├── MainWindowAiPage.cpp    ← 设置页·AI 设置子页（基础配置读写）
├── MainWindowSensorPage.cpp ← 传感器面板页（LHM 拉取 + 预览指派 + 周期推送）
├── SensorPanelPreview.h/.cpp ← 板端传感器面板预览（320x172 逻辑画布，与板端布局一致）
├── ChatPage.h/.cpp         ← AI 对话页（DeepSeek 聊天 + function_calling → 板子播表情包）
├── TelemetryClient.h/.cpp  ← TCP 客户端 + JSON 协议
├── tools/                  ← GIF 处理工具（gif_prepare.py + run.bat，构建后自动复制）
├── usage.txt               ← 随 release 发布的用户说明
├── pack_release.bat        ← 一键构建 + 打包免安装 release
├── release/                ← 打包输出（运行 pack_release.bat 自动生成）
└── README.md
```
