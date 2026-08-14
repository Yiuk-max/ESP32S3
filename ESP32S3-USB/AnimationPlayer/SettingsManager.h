// SettingsManager.h — SD 卡上的 JSON 配置文件（/config.json）
// 运行参数（显示模式、灯效）持久化：
//   开机初始化时检查配置文件——不存在则创建一个填默认参数（默认显示模式=时间屏幕），
//   存在则读取并应用到 appControl；上位机修改参数后写回。
// 注：早期固件默认是 auto（表情包↔时钟轮流），升级后若配置里存了旧模式会保持旧值；
//     想恢复“启动进时间屏幕”，删掉 /config.json 或在上位机控制页切到“时间屏幕”即可。
#pragma once

#include <Arduino.h>

void settingsInit();    // 初始化：检查/创建/读取 /config.json 并应用到 appControl
void settingsSave();    // 把当前 appControl 的显示模式/灯效写回 /config.json
