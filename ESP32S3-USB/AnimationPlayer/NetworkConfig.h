// NetworkConfig.h — 网络配置持久化（/wifi_config.json）
// 最多 WIFI_CONFIG_MAX 个 {SSID, 密码}，供 ClockManager 联网与配网流程使用：
//   - 配置文件不存在 → 用 config.h 的 WIFI_DEFAULT_* 创建（仅首次）
//   - 列表为空       → ClockManager 进入配网(AP)模式
//   - 上位机通过 add_wifi_config / clear_wifi_config 修改（见 TelemetryServer）
#pragma once

#include <Arduino.h>
#include "config.h"

struct WifiCred {
  String ssid;
  String pass;
};

// 全局网络配置（在 NetworkConfig.cpp 中定义）
extern WifiCred wifiConfigs[WIFI_CONFIG_MAX];
extern int      wifiConfigCount;

void wifiConfigInit();   // SD 初始化后调用：不存在则创建(默认)，存在则读取
void wifiConfigSave();   // 把当前列表写回 /wifi_config.json
bool wifiConfigAdd(const String& ssid, const String& pass);  // 添加/更新，最多 3 个，成功返回 true
void wifiConfigClear();  // 清空全部并保存
bool wifiConfigRemove(const String& ssid);  // 删除指定 SSID（成功返回 true）
