# make_icon.py — 生成上位机程序图标 app.ico（极简芯片样式，贴合 ESP32-S3 主控）
# 依赖 Pillow：pip install pillow
# 用法：python make_icon.py
import os
from PIL import Image, ImageDraw

S = 256  # 绘制基准尺寸，最后缩到多种 ICO 尺寸

img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)

BG    = (26, 30, 58, 255)      # 背景：深蓝紫圆角方块
BODY  = (78, 88, 120, 255)     # 芯片本体：灰蓝
PIN   = (118, 132, 170, 255)   # 引脚：稍亮的灰蓝
DOT   = (34, 211, 238, 255)    # 角标点：青色（1 脚标记 / 品牌点缀）

# ---- 背景 ----
d.rounded_rectangle([0, 0, S - 1, S - 1], radius=52, fill=BG)

# ---- 芯片本体：居中圆角方块 ----
cx = cy = S // 2
b = 52                              # 半宽
body = [cx - b, cy - b, cx + b, cy + b]
d.rounded_rectangle(body, radius=18, fill=BODY)

# ---- 四边各 3 根引脚（细长圆角条，与芯片同色系）----
pin_len, pin_w = 34, 22            # 引脚长度 / 厚度
gap = 42                           # 引脚间距
for off in (-gap, 0, gap):
    # 左
    d.rounded_rectangle([cx - b - pin_len, cy + off - pin_w // 2,
                         cx - b,          cy + off + pin_w // 2],
                        radius=pin_w // 2, fill=PIN)
    # 右
    d.rounded_rectangle([cx + b,          cy + off - pin_w // 2,
                         cx + b + pin_len, cy + off + pin_w // 2],
                        radius=pin_w // 2, fill=PIN)
    # 上
    d.rounded_rectangle([cx + off - pin_w // 2, cy - b - pin_len,
                         cx + off + pin_w // 2, cy - b],
                        radius=pin_w // 2, fill=PIN)
    # 下
    d.rounded_rectangle([cx + off - pin_w // 2, cy + b,
                         cx + off + pin_w // 2, cy + b + pin_len],
                        radius=pin_w // 2, fill=PIN)

# ---- 1 脚标记：左下角青色小圆点 ----
dot_r = 9
d.ellipse([cx - b + 22 - dot_r, cy + b - 26 - dot_r,
           cx - b + 22 + dot_r, cy + b - 26 + dot_r], fill=DOT)

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "app.ico")
img.save(out, format="ICO",
         sizes=[(256, 256), (128, 128), (64, 64), (48, 48), (32, 32), (24, 24), (16, 16)])
print("已生成", out)
