// AnimationManager.h — 动画播放核心
// 负责：扫描 SD 上的动画目录、解析 manifest.txt、
//       PNG 解码绘制（PNGdec + TFT_eSPI）、多动画循环播放
#pragma once

#include <Arduino.h>
#include <PNGdec.h>
#include "config.h"

// 单帧信息
struct AnimFrame {
  String  name;   // 帧文件名，如 "0000.png"
  uint16_t dur;   // 显示时间(ms)
};

// 一个动画（对应 SD 上一个文件夹）
struct Animation {
  String    path;        // 文件夹完整路径，如 "/gifs/walk"
  AnimFrame frames[MAX_FRAMES];
  uint16_t  frameCount;
  bool      loaded;      // manifest 是否已解析
};

class AnimationManager {
public:
  void begin();                    // 扫描动画目录（在 SD 初始化后调用）
  void update();                   // 播放状态机，loop 里反复调用

  bool hasAnimations() const { return animCount > 0; }
  int  animationCount() const { return animCount; }
  const char* currentPath() const { return anims[curAnimIdx].path.c_str(); }

  // 当前播放动画的主题色（每帧自动从画面提取）
  void getThemeColor(uint8_t* r, uint8_t* g, uint8_t* b) const {
    *r = themeR; *g = themeG; *b = themeB;
  }

  // 按文件夹名（如 "happy"）立即播放对应动画；找不到返回 false。
  // AI function_calling 等外部按名字触发播放时用
  bool playByName(const String& name);

  // 最近一次 update() 是否画了新帧（主循环据此把底部 IP 叠回动画上）
  bool frameDrawn = false;

  // 无动画提示屏复位：切回表情包模式 / begin() 重扫后调用，下一帧 update() 重画提示
  void resetNoContentFlag() { noContentDrawn = false; }

  // 锁定播放（临时播放用）：为 true 时 update() 播满 PLAYS_PER_GIF 遍后
  // 不切下一个，而是继续循环播放同一个动画；
  // 由 play_anim 置位、主循环临时播放结束/手动切模式时复位、begin() 兜底复位。
  bool lockPlayback = false;

  // PNG 解码回调（静态，供 PNGdec 逐行调用；
  // PNGdec 1.1.x 要求返回 int，返回非 0 表示继续解码）
  static int pngDrawCallback(PNGDRAW* pDraw);

private:
  PNG      png;                    // PNGdec 解码器
  uint8_t* pngBuf = nullptr;       // 整帧 PNG 文件缓存(PSRAM)
  int16_t  drawX = 0, drawY = 0;   // 当前帧在屏幕上的绘制起点
  int16_t  targetW = 0, targetH = 0; // 当前帧缩放后的目标尺寸（在左边面板内）

  uint8_t  themeR = 255, themeG = 255, themeB = 255;   // 主题色 RGB
  uint32_t themeSumR = 0, themeSumG = 0, themeSumB = 0;  // 主题色统计累加器
  uint32_t themeCount = 0;                               // 参与统计的像素数

  Animation anims[MAX_ANIMS];
  int       animCount = 0;
  int       curAnimIdx = 0;
  int       curFrame = 0;          // 当前帧索引
  int       loopCount = 0;         // 当前动画已播放遍数
  uint32_t  lastFrameTime = 0;
  bool      playing = false;
  bool      noContentDrawn = false;   // 无动画提示屏是否已画（幂等）

  void loadManifest(Animation& anim);   // 解析 manifest.txt
  bool drawFrame(const Animation& anim, int idx); // 解码并绘制一帧
  void drawStaticLayout();              // 整屏背景 + 左右分隔线（右侧 AI 区留空）
  void switchTo(int idx);               // 切换到某个动画
};

// 全局实例（在 AnimationManager.cpp 中定义）
extern AnimationManager animMgr;
