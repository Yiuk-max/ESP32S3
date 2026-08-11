// SettingsManager.h — SD 卡上的 JSON 配置文件（/config.json）
// 运行参数（显示模式、灯效）持久化：
//   开机初始化时检查配置文件——不存在则创建一个填默认参数，
//   存在则读取并应用到 appControl；上位机修改参数后写回。
#pragma once

#include <Arduino.h>

void settingsInit();    // 初始化：检查/创建/读取 /config.json 并应用到 appControl
void settingsSave();    // 把当前 appControl 的显示模式/灯效写回 /config.json
