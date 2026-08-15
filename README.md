记得去读AGENT.md
# gif_prepare.py — ESP32-S3-LCD-1.47 动画资源处理工具

把「透明背景 GIF」预处理成适合 **Waveshare ESP32-S3-LCD-1.47** 播放的
PNG 帧序列资源。

## 背景

ESP32 端不直接解码 GIF，而是播放 PC 端预处理好的 PNG 帧序列：

```
PC 端 Python 预处理  →  生成优化后的 PNG 帧序列  →  存入 SD 卡  →  ESP32 逐帧读取 PNG → LCD 显示
```

## 输出结构

```
output/
├── frames/            # 0000.png / 0001.png / ...
├── manifest.txt       # 每行: 图片名,显示时间(ms)，如 0000.png,80
└── preview.gif        # 与 ESP32 最终播放效果一致（同尺寸/同删帧/同时间间隔）
```

ESP32 播放端只做：读 manifest.txt → 逐帧读 PNG → 解码 → 显示 → 延时(duration) → 下一帧。

## 安装依赖

```bash
pip install Pillow numpy
```

## 用法

```bash
# 默认参数
python gif_prepare.py input.gif output/

# 高级参数
python gif_prepare.py anime.gif output \
    --size 160 \        # 目标正方形边长(px)，默认 160（LCD 宽 172，留 12px 边距）
    --fps 20 \          # 最大帧率，默认 20（最小显示时间 50ms）
    --threshold 0.015   # 相似帧判定阈值(0~1)，默认 0.015
```

可选参数：

| 参数 | 默认值 | 说明 |
| --- | --- | --- |
| `--size N` | 160 | 目标正方形边长(px) |
| `--fps F` | 20 | 最大帧率，最小显示时间 = 1000/F ms |
| `--threshold T` | 0.015 | 相邻帧平均 RGBA 像素差小于该值视为重复帧 |
| `--crop-mode unified\|frame` | unified | `unified` 用全部帧的 alpha 并集统一裁剪（画面稳定）；`frame` 逐帧独立裁剪 |
| `--no-optimize` | 关 | 保存 PNG 不启用 optimize（更快但文件更大） |

## 处理流水线

1. **加载**：用 Pillow 读取全部帧，自动按 disposal 合成 RGBA 帧，透明背景
2. **自动裁剪透明区域**：根据 alpha 通道找有效区域，裁掉透明边缘
   （默认 `unified`：取所有帧的并集，保证动画期间画面不跳动）
3. **缩放 + 居中**：保持宽高比缩放到 `size×size` 内，透明背景、居中放置
4. **删除相似帧**：逐帧与上一个保留帧比较 RGBA 平均像素差，小于阈值则删除，
   被删帧的显示时间并入保留帧（总时长不变）
5. **限制帧率**：最小显示时间 = 1000/fps ms，不足的连续短帧合并为一组
   （保留组内最后一帧画面，显示时间取组内总和）
6. **输出**：PNG 帧序列 + manifest.txt + preview.gif

## 输出示例

```
========== 处理统计 ==========
原始帧数   Original frames : 120
缩放后帧数 After resize    : 120
删除相似帧 Removed similar : 73
帧率合并帧 Merged (FPS)    : 0
最终帧数   Final frames    : 47
输出大小   Output size     : 8.6MB
...
```

## 说明

- 相似帧阈值归一化到 [0,1]：`diff = Σ|A-B| / (像素数 × 4 × 255)`，即每通道平均绝对差除以 255。
  `0.015` 约等于每通道平均差异 3.8/255，表示两帧几乎一致。
- preview.gif 使用与最终播放完全相同的帧、尺寸、时间间隔；GIF 不支持半透明，
  全透明与不透明区域会正确保留，半透明像素会被量化。
- 输入若是单帧 GIF 或缺少透明背景，会给出警告但仍继续处理。
