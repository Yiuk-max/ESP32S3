// WebProvisioner.h — 配网网页（手机 / 电脑浏览器通用，captive portal 风格）
// AP 模式下在 http://192.168.4.1 提供配网表单：
//   - DNSServer 把任意域名解析到热点 IP → 手机/电脑连上热点后自动弹“登录”配网页
//   - 任意路径 302 重定向到 /（兼容 iOS / Android 的联网探测与 captive portal 检测）
//   - 填好 Wi-Fi 密码点保存 → 写入 /wifi_config.json 并退出热点连接新网络
// 桌面端上位机配网（TCP 9999）保持不变，两者互不冲突。
#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>

class WebProvisioner {
public:
  void begin();            // 开启 DNS + HTTP 服务（AP 启动后调用）
  void handle();           // 主循环调用（非阻塞；未启动时直接返回）
  void stop();             // 停止服务（退出 AP 时调用）
  bool hasClient() const;  // 近期是否有网页访问（配网超时深睡续期用）

private:
  void _handleRoot();      // GET  /     → 配网页
  void _handleSave();      // POST /save → 保存并退出配网
  void _handleNotFound();  // 其他路径    → 302 到 /

  DNSServer _dns;
  WebServer _http = WebServer(80);
  bool      _started = false;
  uint32_t  _lastHitAt = 0;   // 最近一次网页访问时刻（深睡续期用）
  uint32_t  _applyAt = 0;     // 保存成功后延迟退出热点时刻（确保成功页发送完整）
};

// 全局实例（在 WebProvisioner.cpp 中定义）
extern WebProvisioner webProv;
