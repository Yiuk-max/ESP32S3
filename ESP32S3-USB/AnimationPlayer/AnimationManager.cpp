// AnimationManager.cpp
#include <Arduino.h>

#include "AnimationManager.h"
#include "config.h"
#include "LCDManager.h"
#include "SDManager.h"

AnimationManager animMgr;   // 全局实例定义

// PNG RGB565 字节序选择
#if PNG_RGB565_BIG_ENDIAN_PREF
  #define PNG_565_ORDER PNG_RGB565_BIG_ENDIAN
#else
  #define PNG_565_ORDER PNG_RGB565_LITTLE_ENDIAN
#endif

// ---------------------------------------------------------------------------
// PNG 解码回调：PNGdec 每解出一行就调用一次，直接推到 TFT
// ---------------------------------------------------------------------------
int AnimationManager::pngDrawCallback(PNGDRAW* pDraw) {
  if (pDraw->iWidth <= 0 || pDraw->iWidth > PNG_LINE_MAX) return 1;  // 防越界，继续下一行
  static uint16_t line[PNG_LINE_MAX];
  animMgr.png.getLineAsRGB565(pDraw, line, PNG_565_ORDER, FRAME_BG_RGB24);

  // 主题色提取：累加“非背景”(亮度足够)像素，跳过透明合成的黑色背景
  // （在原始分辨率上统计，缩放不影响取色）
  for (int x = 0; x < pDraw->iWidth; x++) {
    uint16_t p = line[x];
    uint8_t r = (p >> 11) & 0x1F; r = (r << 3) | (r >> 2);
    uint8_t g = (p >> 5)  & 0x3F; g = (g << 2) | (g >> 4);
    uint8_t b = p & 0x1F;         b = (b << 3) | (b >> 2);
    if ((uint32_t)r * 3 + (uint32_t)g * 6 + (uint32_t)b > 280) {  // 加权亮度>28
      animMgr.themeSumR += r;
      animMgr.themeSumG += g;
      animMgr.themeSumB += b;
      animMgr.themeCount++;
    }
  }

  // 水平缩放：源行 → 目标行（最近邻采样，缩小放进左边面板）
  static uint16_t out[PNG_LINE_MAX];
  int16_t srcW = pDraw->iWidth;
  for (int tx = 0; tx < animMgr.targetW; tx++) {
    int sx = (int)((int32_t)tx * srcW / animMgr.targetW);
    if (sx >= srcW) sx = srcW - 1;
    out[tx] = line[sx];
  }
  // 垂直缩放：源行 y → 目标行（最近邻）
  // 注意：PNGDRAW 结构体没有 iHeight（只有 y/iWidth/iPitch/iPixelType），
  // 图片高度要从正在解码的 png 对象取。
  int16_t tgtY = animMgr.drawY +
                 (int)((int32_t)pDraw->y * animMgr.targetH / animMgr.png.getHeight());
  lcd.pushLine(animMgr.drawX, tgtY, animMgr.targetW, out);

  if ((pDraw->y & 0x0F) == 0) yield();   // 每 16 行让出一次 CPU（单帧解码很短，yield 足够；别改成 delay 以免拖慢帧率）
  return 1;   // PNGdec 1.1.x：返回非 0 表示继续解码下一行
}

// ---------------------------------------------------------------------------
// 扫描 SD 上的动画目录，收集含 manifest.txt 的子文件夹
// ---------------------------------------------------------------------------
void AnimationManager::begin() {
  // 1) 分配整帧 PNG 读取缓存（优先 PSRAM，失败退回普通堆）
  if (pngBuf == nullptr) {
    pngBuf = (uint8_t*)ps_malloc(PNG_FILE_BUF);
    if (pngBuf == nullptr) {
      pngBuf = (uint8_t*)malloc(PNG_FILE_BUF);
    }
    if (pngBuf == nullptr) {
      Serial.println("[Anim] PNG 缓存分配失败!");
      return;
    }
    // 注：PNGdec 1.1.6 没有 PNG_DITHER，也不再需要手动 setBuffer，
    // 不调用时库内部会自动分配工作缓冲。
  }

  // 2) 扫描目录
  animCount = 0;
  String rootPath = ANIM_ROOT_DIR;
  File root = sd.open(ANIM_ROOT_DIR);
  if (!root || !root.isDirectory()) {
    // 根目录不存在 -> 回退扫描 SD 根目录
    root = sd.open("/");
    rootPath = "/";
  }

  for (File e = root.openNextFile(); e; e = root.openNextFile()) {
    if (e.isDirectory() && animCount < MAX_ANIMS) {
      String dirPath = String(e.name());
      // 防御：name() 若只返回文件夹名，则拼上根路径
      if (!dirPath.startsWith("/")) {
        dirPath = (rootPath == "/") ? rootPath + dirPath : rootPath + "/" + dirPath;
      }
      // 只有内含 manifest.txt 的文件夹才算动画；
      // manifest 在但首帧文件不存在（半截上传残留/损坏）→ 跳过，避免播放时卡死
      bool usable = sd.exists(dirPath + "/manifest.txt");
      if (usable) {
        if (!sd.exists(dirPath + "/frames/0000.png") && !sd.exists(dirPath + "/0000.png")) {
          Serial.println("[Anim] 跳过(无首帧): " + dirPath);
          usable = false;
        }
      }
      if (usable) {
        anims[animCount].path = dirPath;
        anims[animCount].loaded = false;
        anims[animCount].frameCount = 0;
        animCount++;
        Serial.println("[Anim] 发现动画: " + dirPath);
      }
    }
    e.close();
    delay(10);                           // 扫描可能耗时；必须真阻塞 ≥1 个 tick(10ms) 让 core1 空闲任务跑起来喂看门狗，
                                         // 否则空闲任务饿死 → 空闲任务看门狗触发重启。
                                         // 注意：delay(1) 在 100Hz tick 下 = vTaskDelay(0) 不阻塞；yield() 更不阻塞，全都不行
  }
  root.close();

  // 3) 按路径排序，保证每次播放顺序稳定（字典序）
  // ⚠️ 注意：Animation 含 frames[256]，一个结构体约 4~5KB！
  // 绝不能写 `Animation t = anims[i]` 拷到栈上——loopTask 栈默认仅 8KB，
  // 而这里可能从 TCP 命令链深处被调用（loop→handle→_handleCommand→rename→begin），
  // 5KB 栈拷贝 + 调用链直接栈溢出 → 重启（曾实测：删除/新增/重命名每次必重启，
  // 且发生在 begin() 排序这一刻；delay(10) 喂看门狗无效，因为根本不是看门狗）。
  // 改用堆上临时区做交换（String 走深拷贝，安全）。
  Animation* tmp = new Animation;
  if (tmp != nullptr) {
    for (int i = 0; i < animCount; i++) {
      for (int j = i + 1; j < animCount; j++) {
        if (anims[j].path < anims[i].path) {
          *tmp = anims[i];     // 深拷贝（String 成员走 operator=）
          anims[i] = anims[j];
          anims[j] = *tmp;
        }
      }
    }
    delete tmp;
  }

  noContentDrawn = false;   // 重扫后复位无动画提示屏标志：仍无动画则下一帧重画提示
  if (animCount > 0) {
    playing = true;
    // 注意：这里不再立刻 switchTo(0) 画第一帧！
    // 否则开机动画(品牌文字)还没展示完就被表情包盖住，
    // 而且开机阶段画面会停留在“半 logo 半表情包”的混合状态。
    // 改为只初始化状态，真正开始播放时由 update() 显示第一帧。
    curAnimIdx = 0;
    curFrame = 0;
    loopCount = 0;
    lastFrameTime = 0;      // 0 = 还没显示过第一帧（首次 update() 才画）
    lockPlayback = false;   // 重扫后恢复普通轮播（临时播放中重扫的兜底）
    Serial.printf("[Anim] 找到 %d 个动画\n", animCount);
  } else {
    playing = false;
    Serial.println("[Anim] 未找到任何动画资源");
  }
}

// ---------------------------------------------------------------------------
// 解析某动画目录下的 manifest.txt（每行: 帧名,毫秒）
// ---------------------------------------------------------------------------
void AnimationManager::loadManifest(Animation& anim) {
  anim.frameCount = 0;
  anim.loaded = true;

  File mf = sd.open(anim.path + "/manifest.txt", FILE_READ);
  if (!mf) {
    Serial.println("[Anim] 打开 manifest 失败: " + anim.path);
    return;
  }

  while (mf.available() && anim.frameCount < MAX_FRAMES) {
    String line = mf.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) continue;

    int comma = line.indexOf(',');
    if (comma <= 0) continue;

    String name = line.substring(0, comma);
    name.trim();
    if (name.length() == 0) continue;

    uint16_t dur = (uint16_t)line.substring(comma + 1).toInt();
    if (dur == 0) dur = 50;   // 非法/0 时长按 50ms 兜底

    anim.frames[anim.frameCount].name = name;
    anim.frames[anim.frameCount].dur = dur;
    anim.frameCount++;
  }
  mf.close();

  Serial.printf("[Anim] %s: %d 帧\n", anim.path.c_str(), anim.frameCount);
}

// ---------------------------------------------------------------------------
// 解码并绘制一帧
// 帧文件优先在 <动画目录>/frames/ 下找（对应 PC 工具输出结构），
// 找不到则直接找 <动画目录>/<帧名>。
// ---------------------------------------------------------------------------
bool AnimationManager::drawFrame(const Animation& anim, int idx) {
  frameDrawn = false;
  if (idx < 0 || idx >= (int)anim.frameCount) return false;

  // 找到 PNG 文件路径
  String p = anim.path + "/frames/" + anim.frames[idx].name;
  File f = sd.open(p, FILE_READ);
  if (!f) {
    p = anim.path + "/" + anim.frames[idx].name;
    f = sd.open(p, FILE_READ);
    if (!f) {
      Serial.println("[Anim] 打不开帧文件: " + p);
      return false;
    }
  }

  size_t sz = f.size();
  if (sz == 0 || sz > PNG_FILE_BUF) {
    Serial.printf("[Anim] 帧大小异常: %u\n", (unsigned)sz);
    f.close();
    return false;
  }

  if (f.read(pngBuf, sz) != sz) {
    Serial.println("[Anim] 帧文件读取不完整");
    f.close();
    return false;
  }
  f.close();

  // 打开 PNG
  int16_t rc = png.openRAM(pngBuf, (int32_t)sz, &AnimationManager::pngDrawCallback);
  if (rc != PNG_SUCCESS) {
    Serial.printf("[Anim] PNG 解码失败 rc=%d: %s\n", rc, p.c_str());
    return false;
  }

  themeSumR = themeSumG = themeSumB = 0;   // 本帧主题色统计清零
  themeCount = 0;

  // 缩小放进屏幕左边的面板（保持宽高比；本身比面板小的不放大）
  int16_t srcW = png.getWidth();
  int16_t srcH = png.getHeight();
  float scale = (float)ANIM_PANEL_W / srcW;
  float scaleY = (float)ANIM_PANEL_H / srcH;
  if (scaleY < scale) scale = scaleY;
  if (scale > 1.0f) scale = 1.0f;
  targetW = (int16_t)(srcW * scale);
  targetH = (int16_t)(srcH * scale);
  if (targetW < 1) targetW = 1;
  if (targetH < 1) targetH = 1;
  drawX = ANIM_PANEL_X + (ANIM_PANEL_W - targetW) / 2;
  drawY = ANIM_PANEL_Y + (ANIM_PANEL_H - targetH) / 2;

  // 布局：表情包在左边，右侧用竖线隔出 AI 文字区（暂留空）。
  // 帧尺寸变化（换动画等）→ 整屏清一次；每帧只清左边动画区，
  // 右边 AI 区/分隔线不动 → 不会每帧整屏闪烁。
  lcd.startWrite();
  // 关键：这里不要清屏！每帧缩放后的画面恰好完整覆盖整个目标矩形(targetW×targetH)，
  // 逐行直接覆盖旧帧即可；面板四周留白和右侧分隔线由 drawStaticLayout() 画好并保持。
  // 若每帧先清屏再重画，会“黑屏→闪一下”的频闪（README 里明确警告过这个坑）。
  // 换动画/首次播放时，switchTo()/update() 已先调用 drawStaticLayout() 整屏清过。
  uint32_t t0 = millis();
  while (png.decode(NULL, 0)) {
    // 每行经 pngDrawCallback 直接推到屏幕，同时累加主题色
    if (millis() - t0 > PNG_DECODE_MAX_MS) {   // 坏帧防御：解码超时跳过该帧，防卡死
      Serial.println("[Anim] 帧解码超时，已跳过: " + p);
      break;
    }
  }
  lcd.endWrite();

  // 更新主题色（画面平均色）；全黑/无内容则保持上一帧颜色
  if (themeCount > 0) {
    themeR = (uint8_t)(themeSumR / themeCount);
    themeG = (uint8_t)(themeSumG / themeCount);
    themeB = (uint8_t)(themeSumB / themeCount);
  }
  frameDrawn = true;                 // 本帧已画完，通知主循环把底部 IP 叠回来
  return true;
}

// ---------------------------------------------------------------------------
// 画静态布局：整屏背景 + 左右分隔线。
// 右侧为预留的 AI 文字区（当前留空）；切动画/首次播放时调用一次
// ---------------------------------------------------------------------------
void AnimationManager::drawStaticLayout() {
  lcd.fillRect(0, 0, lcd.width(), lcd.height(), FRAME_BG_RGB565);
  lcd.drawVLine(ANIM_DIVIDER_X, 0, lcd.height(), DIVIDER_COLOR);
}

// ---------------------------------------------------------------------------
// 切换到某个动画：立即显示第一帧
// ---------------------------------------------------------------------------
void AnimationManager::switchTo(int idx) {
  if (idx < 0 || idx >= animCount) return;

  curAnimIdx = idx;
  curFrame = 0;
  loopCount = 0;

  Animation& anim = anims[curAnimIdx];
  if (!anim.loaded) loadManifest(anim);

  // 切动画时重画静态布局：整屏清背景 + 分隔线（避免残影、补上右侧 AI 区留白）
  drawStaticLayout();
  if (anim.frameCount > 0) drawFrame(anim, 0);

  lastFrameTime = millis();
  Serial.printf("[Anim] 播放: %s (%d 帧)\n", anim.path.c_str(), anim.frameCount);
}

// ---------------------------------------------------------------------------
// 按名称播放：名称 = /gifs 下的文件夹名（AI function_calling 用）
// ---------------------------------------------------------------------------
bool AnimationManager::playByName(const String& name) {
  if (name.length() == 0 || animCount == 0) return false;
  for (int i = 0; i < animCount; i++) {
    int slash = anims[i].path.lastIndexOf('/');
    String nm = (slash >= 0) ? anims[i].path.substring(slash + 1) : anims[i].path;
    if (nm == name) {
      switchTo(i);
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------------------
// 播放状态机：按每帧时长推进，播满 PLAYS_PER_GIF 遍后切下一个
// ---------------------------------------------------------------------------
void AnimationManager::update() {
  // 没有动画资源：画一次提示屏（避免黑屏），重扫/切回表情包后复位再画
  if (animCount == 0) {
    if (!noContentDrawn) {
      noContentDrawn = true;
      drawStaticLayout();
      lcd.drawTextCentered("NO CONTENT", lcd.height() / 3, 2, TFT_WHITE);
      lcd.drawTextCentered("Upload GIF via PC app", lcd.height() / 2, 1, TFT_DARKGREY);
    }
    return;
  }
  if (!playing) return;

  Animation& anim = anims[curAnimIdx];
  if (!anim.loaded) loadManifest(anim);
  if (anim.frameCount == 0) {
    switchTo((curAnimIdx + 1) % animCount);   // 空动画直接跳过
    return;
  }

  uint32_t now = millis();

  // 首次播放（begin 只扫描没画图）：先画静态布局（清掉开机 logo + 分隔线）再显示第一帧
  if (lastFrameTime == 0) {
    drawStaticLayout();
    drawFrame(anim, 0);
    lastFrameTime = now;
    return;
  }

  if (now - lastFrameTime >= anim.frames[curFrame].dur) {
    lastFrameTime = now;

    curFrame++;
    if (curFrame >= anim.frameCount) {
      curFrame = 0;                 // 本遍播完，开始下一遍
      loopCount++;
      if (loopCount >= PLAYS_PER_GIF && !lockPlayback) {
        loopCount = 0;
        switchTo((curAnimIdx + 1) % animCount);  // 切到下一个 GIF
        return;
      }
    }
    drawFrame(anim, curFrame);
  }
}
