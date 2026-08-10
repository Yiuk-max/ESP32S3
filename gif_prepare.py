#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
gif_prepare.py — ESP32-S3-LCD-1.47 动画资源处理工具 (v1.0)
=========================================================

用途
----
把「透明背景 GIF 动画」预处理成适合 ESP32-S3-LCD-1.47 播放的
PNG 帧序列 + manifest.txt（帧名,显示时间(ms)）+ 预览 GIF。

输出结构
--------
output/
├── frames/            # 0000.png / 0001.png / ...
├── manifest.txt       # 形如: 0000.png,80
└── preview.gif        # 与最终播放效果一致（同尺寸/同删帧/同时间）

处理流水线
----------
1. 加载 GIF 全部帧（Pillow 自动按 disposal 合成，得到 RGBA 合成帧）
2. 根据 alpha 通道裁剪透明边缘（默认对全部帧取统一 bbox，保证画面不跳）
3. 保持比例缩放到目标尺寸（默认 160×160）内、透明背景、居中
4. 删除相邻相似帧（RGBA 平均像素差 < threshold，阈值默认 0.015）
5. 限制帧率（最小显示时间 = 1000 / fps，不足的短帧合并）
6. 输出 PNG 帧 / manifest.txt / preview.gif

命令行示例
----------
python gif_prepare.py character.gif output/
python gif_prepare.py anime.gif output --size 160 --fps 20 --threshold 0.015

依赖
----
Pillow >= 8.0, numpy
"""

import argparse
import os
import sys

import numpy as np
from PIL import Image, ImageSequence, UnidentifiedImageError

# ---------------------------------------------------------------------------
# 常量 / 默认参数
# ---------------------------------------------------------------------------
DEFAULT_SIZE = 160          # 目标正方形边长（px），LCD 宽 172，保留 12px 边距
DEFAULT_FPS = 20.0          # 最大帧率，即最小显示时间 50ms
DEFAULT_THRESHOLD = 0.015   # 相似帧判定阈值（归一化到 [0,1]）
ALPHA_THRESHOLD = 8         # alpha 有效判定阈值（小于该值视为透明，用于裁剪边缘）
DEFAULT_DURATION_MS = 100   # GIF 未声明 duration 时使用的默认显示时间(ms)


# ---------------------------------------------------------------------------
# 命令行解析
# ---------------------------------------------------------------------------
def parse_args(argv=None):
    """解析命令行参数。"""
    parser = argparse.ArgumentParser(
        prog="gif_prepare.py",
        description="把透明背景 GIF 预处理成 ESP32-S3-LCD-1.47 的 PNG 动画资源",
        epilog="示例: python gif_prepare.py character.gif output/ --size 160 --fps 20 --threshold 0.015",
    )
    parser.add_argument("input", help="输入 GIF 文件路径")
    parser.add_argument("output", help="输出目录（会创建 frames/、manifest.txt、preview.gif）")
    parser.add_argument(
        "--size", type=int, default=DEFAULT_SIZE, metavar="N",
        help=f"目标正方形边长(px)，默认 {DEFAULT_SIZE}（LCD 宽 172，保留边距）",
    )
    parser.add_argument(
        "--fps", type=float, default=DEFAULT_FPS, metavar="F",
        help=f"最大帧率，最小显示时间 = 1000/fps ms，默认 {DEFAULT_FPS}",
    )
    parser.add_argument(
        "--threshold", type=float, default=DEFAULT_THRESHOLD, metavar="T",
        help=f"相似帧判定阈值(0~1)，平均 RGBA 像素差小于该值即视为重复，默认 {DEFAULT_THRESHOLD}",
    )
    parser.add_argument(
        "--crop-mode", choices=("unified", "frame"), default="unified",
        help="裁剪模式: unified=所有帧统一 bbox(画面稳定,默认), frame=逐帧独立裁剪",
    )
    parser.add_argument(
        "--no-optimize", action="store_true", help="保存 PNG 时不启用 optimize（更快但更大）",
    )
    return parser.parse_args(argv)


# ---------------------------------------------------------------------------
# 通用小工具
# ---------------------------------------------------------------------------
def human_size(num_bytes):
    """把字节数格式化为可读字符串，例如 8.6MB / 512KB / 300B。"""
    size = float(num_bytes)
    for unit in ("B", "KB", "MB", "GB"):
        if size < 1024 or unit == "GB":
            return f"{size:.1f}{unit}" if unit != "B" else f"{int(size)}B"
        size /= 1024
    return f"{size:.1f}GB"


def check_options(args):
    """校验命令行参数取值范围，非法时抛出 ValueError。"""
    if args.size < 16:
        raise ValueError("--size 过小，至少 16px")
    if args.fps <= 0:
        raise ValueError("--fps 必须大于 0")
    if not (0.0 <= args.threshold <= 1.0):
        raise ValueError("--threshold 必须在 [0, 1] 范围内")


# ---------------------------------------------------------------------------
# 阶段1：加载 GIF
# ---------------------------------------------------------------------------
def load_gif(path):
    """
    加载 GIF 并返回 (frames, durations_ms)。

    frames     : list[PIL.Image]，RGBA 合成帧（Pillow 在迭代时已按
                 disposal 方法自动合成，保证局部帧/恢复背景等都能还原）
    durations  : list[int]，每帧显示时间(ms)，缺失或为 0 时用默认值
    """
    if not os.path.isfile(path):
        raise FileNotFoundError(f"输入文件不存在: {path}")

    try:
        im = Image.open(path)
    except UnidentifiedImageError as exc:
        raise ValueError(f"无法识别的图片文件: {path}") from exc

    with im:
        if im.format != "GIF":
            raise ValueError(f"输入不是 GIF（实际格式: {im.format or '未知'}）")

        frames = []
        durations = []
        for frame in ImageSequence.Iterator(im):
            # convert("RGBA") 得到含 alpha 的合成帧（透明背景 + 前景）
            frames.append(frame.convert("RGBA"))
            dur = frame.info.get("duration") or DEFAULT_DURATION_MS
            durations.append(int(round(dur)))

        if im.n_frames <= 1:
            print("  [警告] 该 GIF 只有 1 帧，不是动画，但仍会正常处理。")

        # 检查是否包含透明区域（需求前提是透明背景）
        has_transparency = any(
            np.asarray(f.getchannel("A")).min() < ALPHA_THRESHOLD for f in frames
        )
        if not has_transparency:
            print("  [警告] 未检测到透明像素，输入可能不是透明背景 GIF。")

    return frames, durations


# ---------------------------------------------------------------------------
# 阶段2：裁剪透明边缘
# ---------------------------------------------------------------------------
def alpha_bbox(frame, alpha_threshold=ALPHA_THRESHOLD):
    """
    计算单帧 alpha 有效区域的包围盒 (left, top, right, bottom)。
    全透明时返回 None。
    """
    alpha = np.asarray(frame.getchannel("A"))
    mask = alpha > alpha_threshold
    if not mask.any():
        return None
    rows = np.any(mask, axis=1)          # 每一行是否有有效像素
    cols = np.any(mask, axis=0)          # 每一列是否有有效像素
    top = int(np.argmax(rows))
    bottom = int(len(rows) - np.argmax(rows[::-1]))
    left = int(np.argmax(cols))
    right = int(len(cols) - np.argmax(cols[::-1]))
    return (left, top, right, bottom)


def compute_crop_bbox(frames, mode="unified"):
    """
    计算裁剪区域。

    mode="unified": 取所有帧 alpha 有效区域的并集，保证裁剪后
                    各帧相对位置不变、画面不跳动（推荐）。
    mode="frame"  : 逐帧独立裁剪，可能造成各帧尺寸/位置不一致。
    返回 ((left, top, right, bottom), skipped)，
    skipped 为完全没有有效像素被跳过的帧数。
    """
    if mode == "unified":
        left = top = float("inf")
        right = bottom = float("-inf")
        skipped = 0
        for frame in frames:
            bbox = alpha_bbox(frame)
            if bbox is None:
                skipped += 1
                continue
            l, t, r, b = bbox
            left, top = min(left, l), min(top, t)
            right, bottom = max(right, r), max(bottom, b)
        if left > right or top > bottom:
            raise ValueError("所有帧都没有有效内容（全透明），无法裁剪。")
        return (int(left), int(top), int(right), int(bottom)), skipped

    # mode == "frame"：逐帧，但 bbox 在后续按帧使用
    return None, 0


def crop_resize_center(frames, crop_mode, target_size):
    """
    对帧执行: 裁剪透明边缘 -> 保持比例缩放 -> 居中放置到 target_size×target_size。

    返回处理后的 RGBA 帧列表（数量不变）。
    """
    canvas_w, canvas_h = target_size, target_size

    if crop_mode == "unified":
        bbox, skipped = compute_crop_bbox(frames, "unified")
        if skipped:
            print(f"  [提示] 跳过 {skipped} 个全透明帧（不参与裁剪范围计算）。")
        # 统一裁剪
        frames = [f.crop(bbox) for f in frames]
    else:
        # 逐帧独立裁剪
        cropped = []
        for f in frames:
            bbox = alpha_bbox(f)
            if bbox is None:          # 全透明帧，退化为整体，避免裁剪出错
                cropped.append(f)
            else:
                cropped.append(f.crop(bbox))
        frames = cropped

    # 缩放：统一用「第一帧裁剪后尺寸」计算缩放比例，保证各帧缩放一致
    src_w, src_h = frames[0].size
    scale = min(canvas_w / src_w, canvas_h / src_h)
    new_w = max(1, int(round(src_w * scale)))
    new_h = max(1, int(round(src_h * scale)))

    out_frames = []
    for f in frames:
        fw, fh = f.size
        # 若各帧裁剪尺寸不一致（frame 模式），仍按统一比例缩放，再居中
        if fw != src_w or fh != src_h:
            nw = max(1, int(round(fw * scale)))
            nh = max(1, int(round(fh * scale)))
        else:
            nw, nh = new_w, new_h
        resized = f if (nw, nh) == f.size else f.resize((nw, nh), Image.LANCZOS)

        canvas = Image.new("RGBA", (canvas_w, canvas_h), (0, 0, 0, 0))
        canvas.alpha_composite(resized, ((canvas_w - nw) // 2, (canvas_h - nh) // 2))
        out_frames.append(canvas)

    return out_frames


# ---------------------------------------------------------------------------
# 阶段3：删除相似帧
# ---------------------------------------------------------------------------
def _frame_to_array(frame):
    """RGBA 帧 -> uint8 numpy 数组。"""
    return np.asarray(frame, dtype=np.uint8)


def mean_rgba_diff(frame_a, frame_b):
    """
    计算两帧 RGBA 平均像素差，归一化到 [0, 1]。

    difference = sum(|pixelA - pixelB|) / (像素数 × 4 × 255)
    即每个通道平均绝对差异除以 255。
    threshold=0.015 约等于每通道平均差异 3.8/255，表示画面几乎一致。
    """
    a = _frame_to_array(frame_a).astype(np.float32)
    b = _frame_to_array(frame_b).astype(np.float32)
    return float(np.abs(a - b).mean() / 255.0)


def remove_similar_frames(frames, durations, threshold):
    """
    删除相邻相似帧。

    算法：逐帧与「上一个保留帧」比较，若平均 RGBA 像素差 < threshold
    则视为重复帧并删除；被删帧的显示时间并入保留帧，保持总时长不变。

    返回 (新frames, 新durations, 删除数量)。
    """
    if len(frames) <= 1:
        return frames, durations, 0

    kept = [0]
    removed = 0
    durations = list(durations)  # 拷贝，避免污染调用方

    for i in range(1, len(frames)):
        prev = frames[kept[-1]]
        if mean_rgba_diff(prev, frames[i]) < threshold:
            durations[kept[-1]] += durations[i]   # 时间并入保留帧
            removed += 1
        else:
            kept.append(i)

    new_frames = [frames[i] for i in kept]
    new_durations = [durations[i] for i in kept]
    return new_frames, new_durations, removed


# ---------------------------------------------------------------------------
# 阶段4：限制帧率（合并过短帧）
# ---------------------------------------------------------------------------
def limit_frame_rate(frames, durations, max_fps):
    """
    限制动画帧率：最小显示时间 = 1000 / max_fps (ms)。

    把连续、累计显示时间不足最小值的帧合并为一组：
    - 保留组内「最后一帧」的画面（最接近最终视觉状态）
    - 显示时间 = 组内各帧时间之和

    返回 (新frames, 新durations, 合并删除的帧数)。
    """
    min_duration_ms = 1000.0 / max_fps
    merged_frames = []
    merged_durations = []
    group = []
    acc = 0.0
    dropped = 0

    for frame, dur in zip(frames, durations):
        group.append(frame)
        acc += dur
        if acc >= min_duration_ms:
            merged_frames.append(group[-1])   # 保留组内最后一帧
            merged_durations.append(round(acc))
            dropped += len(group) - 1
            group, acc = [], 0.0

    if group:  # 尾部不足一组的残帧
        merged_frames.append(group[-1])
        merged_durations.append(round(acc))
        dropped += len(group) - 1

    return merged_frames, merged_durations, dropped


# ---------------------------------------------------------------------------
# 阶段5：输出
# ---------------------------------------------------------------------------
def clear_frames_dir(frames_dir):
    """清空 frames 目录下旧的 PNG，避免残留帧编号混淆。"""
    if os.path.isdir(frames_dir):
        for name in os.listdir(frames_dir):
            if name.lower().endswith(".png"):
                try:
                    os.remove(os.path.join(frames_dir, name))
                except OSError as exc:
                    print(f"  [警告] 无法删除旧文件 {name}: {exc}")
    os.makedirs(frames_dir, exist_ok=True)


def save_frames(frames, frames_dir, optimize=True):
    """保存 PNG 帧序列，返回总字节数。"""
    clear_frames_dir(frames_dir)
    total_bytes = 0
    for i, frame in enumerate(frames):
        name = f"{i:04d}.png"
        path = os.path.join(frames_dir, name)
        frame.save(path, "PNG", optimize=optimize)
        total_bytes += os.path.getsize(path)
    return total_bytes


def save_manifest(durations, manifest_path):
    """根据帧文件名 + 显示时间写出 manifest.txt，每行: 图片名,显示时间(ms)。"""
    lines = [f"{i:04d}.png,{dur}" for i, dur in enumerate(durations)]
    with open(manifest_path, "w", encoding="ascii") as fh:
        fh.write("\n".join(lines) + "\n")
    return lines


def save_preview(frames, durations, preview_path):
    """
    生成 preview.gif，与 ESP32 最终播放完全一致：
    相同帧、相同尺寸、相同显示时间间隔。
    disposal=2 保证帧间透明区域正确恢复，避免残影。
    """
    frames[0].save(
        preview_path,
        save_all=True,
        append_images=frames[1:],
        duration=list(durations),
        loop=0,
        disposal=2,
    )


# ---------------------------------------------------------------------------
# 统计输出
# ---------------------------------------------------------------------------
def print_stats(stats):
    """打印处理统计信息（中英对照）。"""
    print("\n========== 处理统计 ==========")
    print(f"原始帧数   Original frames : {stats['original']}")
    print(f"缩放后帧数 After resize    : {stats['after_resize']}")
    print(f"删除相似帧 Removed similar : {stats['removed_similar']}")
    print(f"帧率合并帧 Merged (FPS)    : {stats['merged_fps']}")
    print(f"最终帧数   Final frames    : {stats['final']}")
    print(f"输出大小   Output size     : {human_size(stats['output_bytes'])}")
    print(f"尺寸       Frame size      : {stats['size']}×{stats['size']}px")
    print(f"帧率上限   Max FPS         : {stats['max_fps']}")
    print(f"时间范围   Durations       : {stats['dur_min']}~{stats['dur_max']}ms "
          f"(平均 {stats['dur_avg']:.0f}ms, 总时长 {stats['dur_total']:.1f}s)")


# ---------------------------------------------------------------------------
# 主流程
# ---------------------------------------------------------------------------
def run(input_path, output_dir, size, max_fps, threshold, crop_mode, optimize):
    """执行完整处理流水线，返回统计信息 dict。"""
    # 1. 加载
    print(f"[1/6] 加载 GIF: {input_path}")
    frames, durations = load_gif(input_path)
    stats = {
        "original": len(frames),
        "after_resize": len(frames),
        "removed_similar": 0,
        "merged_fps": 0,
        "final": 0,
        "output_bytes": 0,
        "size": size,
        "max_fps": max_fps,
        "dur_min": min(durations),
        "dur_max": max(durations),
        "dur_avg": sum(durations) / len(durations),
        "dur_total": sum(durations) / 1000.0,
    }

    # 2. 裁剪 + 缩放 + 居中
    print(f"[2/6] 裁剪透明边缘 + 缩放至 {size}×{size}（模式: {crop_mode}）")
    frames = crop_resize_center(frames, crop_mode, size)
    stats["after_resize"] = len(frames)

    # 3. 删除相似帧
    print(f"[3/6] 删除相似帧（threshold={threshold}）")
    frames, durations, removed = remove_similar_frames(frames, durations, threshold)
    stats["removed_similar"] = removed

    # 4. 限制帧率
    print(f"[4/6] 限制帧率 <= {max_fps} FPS（最小显示时间 {1000.0/max_fps:.0f}ms）")
    frames, durations, merged = limit_frame_rate(frames, durations, max_fps)
    stats["merged_fps"] = merged
    stats["final"] = len(frames)
    stats["dur_min"] = min(durations)
    stats["dur_max"] = max(durations)
    stats["dur_avg"] = sum(durations) / len(durations)
    stats["dur_total"] = sum(durations) / 1000.0

    # 5. 保存 PNG 帧
    print(f"[5/6] 保存 PNG 帧到 {output_dir}/frames/")
    frames_dir = os.path.join(output_dir, "frames")
    stats["output_bytes"] = save_frames(frames, frames_dir, optimize=optimize)

    # 6. 写 manifest + preview
    print("[6/6] 写 manifest.txt 和 preview.gif")
    manifest_path = os.path.join(output_dir, "manifest.txt")
    save_manifest(durations, manifest_path)
    preview_path = os.path.join(output_dir, "preview.gif")
    save_preview(frames, durations, preview_path)

    print(f"\n输出目录: {os.path.abspath(output_dir)}")
    print(f"  - frames/: {len(frames)} 张 PNG")
    print("  - manifest.txt: 帧名,显示时间(ms)")
    print(f"  - preview.gif: 用于电脑预览")

    return stats


def main(argv=None):
    """程序入口，带错误处理。"""
    args = parse_args(argv)

    try:
        check_options(args)
    except ValueError as exc:
        print(f"[错误] {exc}", file=sys.stderr)
        return 2

    optimize = not args.no_optimize

    try:
        stats = run(
            args.input, args.output, args.size,
            args.fps, args.threshold, args.crop_mode, optimize,
        )
        print_stats(stats)
        print("\n处理完成 [OK]")
        return 0
    except FileNotFoundError as exc:
        print(f"[错误] {exc}", file=sys.stderr)
    except ValueError as exc:
        print(f"[错误] {exc}", file=sys.stderr)
    except Exception as exc:  # 兜底错误处理
        print(f"[错误] 处理失败: {exc}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
