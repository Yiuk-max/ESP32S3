// SDManager.h — 封装 SD 卡初始化与文件访问
#pragma once

#include <Arduino.h>
#include <SD.h>
#include <SPI.h>

class SDManager {
public:
  bool begin();                 // 用自定义 SPI(FSPI) 初始化，失败返回 false
  bool exists(const String& path);
  File open(const String& path, const char* mode = FILE_READ);
};

// 全局实例（在 SDManager.cpp 中定义）
extern SDManager sd;
