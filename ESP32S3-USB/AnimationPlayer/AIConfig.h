// AIConfig.h — AI 基础配置（/ai_config.json 持久化）
// 板端存储 Key（用户要求 Key 只存板子）；get_ai_config 回传明文 api_key，
// 上位机聊天页直接使用（日志对含 Key 的包打码）。AI 对话 / function_calling 在上位机完成
// （ChatPage 调 DeepSeek，play_anim 命令让板子播表情包）。右侧文字显示尚未实现。
// 设计要点：
//   - 模型商目前仅 DeepSeek（vendor=deepseek）
//   - API Key 只存在下位机 SD 上，get_ai_config 不回传明文
//     （回 api_key_set + 掩码），上位机输入新 Key 才覆盖
//   - system_prompt（AI 人格提示词）允许任意字符，JSON 写入/回传都做转义
#pragma once

#include <Arduino.h>

struct AIConfig {
  bool    enabled = false;                       // AI 功能总开关
  String  vendor  = "deepseek";                  // 模型商（目前仅 DeepSeek）
  String  baseUrl = "https://api.deepseek.com";  // API 地址
  String  model   = "deepseek-chat";             // 模型名（deepseek-chat / deepseek-reasoner）
  String  apiKey  = "";                          // API Key（仅存下位机，不回传明文）
  String  systemPrompt = "";                     // AI 人格/系统提示词
};

extern AIConfig aiConfig;

// SD 初始化后调用：读取 /ai_config.json（不存在则创建默认），应用到 aiConfig
void aiConfigInit();
// 把当前 aiConfig 写回 /ai_config.json
void aiConfigSave();
// 解析 set_ai_config 指令的 JSON 并保存；返回 true=应用成功
bool aiConfigApplyFromJson(const String& line);
// 组装 get_ai_config 回包的 config 段（不含明文 api_key）
String aiConfigToJson();
