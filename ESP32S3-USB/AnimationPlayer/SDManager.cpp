// SDManager.cpp
#include <Arduino.h>

#include "SDManager.h"
#include "config.h"

// 使用 FSPI 硬件 SPI 给 SD 卡（板子手册：不要用默认 SPI 引脚）
static SPIClass sdSPI(FSPI);

SDManager sd;   // 全局实例定义

bool SDManager::begin() {
  // 手册给定引脚顺序: sdSPI.begin(SCK=14, MISO=16, MOSI=15, CS=21)
  sdSPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);

  // 先试 25MHz，失败降速 4MHz 重试（长线/劣质卡更稳）
  if (SD.begin(SD_CS_PIN, sdSPI, 25000000)) {
    return true;
  }
  Serial.println("[SD] 25MHz 初始化失败，降速 4MHz 重试...");
  return SD.begin(SD_CS_PIN, sdSPI, 4000000);
}

bool SDManager::exists(const String& path) {
  return SD.exists(path);
}

File SDManager::open(const String& path, const char* mode) {
  return SD.open(path, mode);
}
