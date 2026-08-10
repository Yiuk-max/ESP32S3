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
  lcd.pushLine(animMgr.drawX, animMgr.drawY + pDraw->y, pDraw->iWidth, line);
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
      // 只有内含 manifest.txt 的文件夹才算动画
      if (sd.exists(dirPath + "/manifest.txt")) {
        anims[animCount].path = dirPath;
        anims[animCount].loaded = false;
        anims[animCount].frameCount = 0;
        animCount++;
        Serial.println("[Anim] 发现动画: " + dirPath);
      }
    }
    e.close();
  }
  root.close();

  // 3) 按路径排序，保证每次播放顺序稳定（字典序）
  for (int i = 0; i < animCount; i++) {
    for (int j = i + 1; j < animCount; j++) {
      if (anims[j].path < anims[i].path) {
        Animation t = anims[i];
        anims[i] = anims[j];
        anims[j] = t;
      }
    }
  }

  if (animCount > 0) {
    playing = true;
    switchTo(0);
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

  // 居中放置（不同尺寸帧都能自适应）；超出屏幕时钳到 0 避免负坐标
  drawX = (LCD_WIDTH - png.getWidth()) / 2;
  if (drawX < 0) drawX = 0;
  drawY = (LCD_HEIGHT - png.getHeight()) / 2;
  if (drawY < 0) drawY = 0;

  int16_t pngW = png.getWidth();
  int16_t pngH = png.getHeight();

  // 关键：不要每帧清屏！否则每帧都会先黑屏再重画（频闪主因）。
  // 每行像素都是全宽覆盖（透明像素已合成黑色），直接覆盖绘制即可；
  // 只有帧尺寸/位置变化时（换动画、或帧大小不同）才清一次屏。
  lcd.startWrite();
  if (pngW != lastW || pngH != lastH) {
    lcd.fillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, FRAME_BG_RGB565);
    lastW = pngW;
    lastH = pngH;
  }
  while (png.decode(NULL, 0)) {
    // 每行经 pngDrawCallback 直接推到屏幕
  }
  lcd.endWrite();
  return true;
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

  // 切动画时先整屏清成背景色，避免不同尺寸帧留下残影
  lcd.fillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, FRAME_BG_RGB565);
  if (anim.frameCount > 0) drawFrame(anim, 0);

  lastFrameTime = millis();
  Serial.printf("[Anim] 播放: %s (%d 帧)\n", anim.path.c_str(), anim.frameCount);
}

// ---------------------------------------------------------------------------
// 播放状态机：按每帧时长推进，播满 PLAYS_PER_GIF 遍后切下一个
// ---------------------------------------------------------------------------
void AnimationManager::update() {
  if (!playing || animCount == 0) return;

  Animation& anim = anims[curAnimIdx];
  if (!anim.loaded) loadManifest(anim);
  if (anim.frameCount == 0) {
    switchTo((curAnimIdx + 1) % animCount);   // 空动画直接跳过
    return;
  }

  uint32_t now = millis();
  if (now - lastFrameTime >= anim.frames[curFrame].dur) {
    lastFrameTime = now;

    curFrame++;
    if (curFrame >= anim.frameCount) {
      curFrame = 0;                 // 本遍播完，开始下一遍
      loopCount++;
      if (loopCount >= PLAYS_PER_GIF) {
        loopCount = 0;
        switchTo((curAnimIdx + 1) % animCount);  // 切到下一个 GIF
        return;
      }
    }
    drawFrame(anim, curFrame);
  }
}
