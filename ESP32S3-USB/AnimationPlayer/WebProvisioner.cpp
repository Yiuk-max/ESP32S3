// WebProvisioner.cpp — 配网网页服务器实现（见 WebProvisioner.h）
#include <Arduino.h>
#include <WiFi.h>

#include "WebProvisioner.h"
#include "config.h"
#include "NetworkConfig.h"
#include "ClockManager.h"

WebProvisioner webProv;   // 全局实例定义

// ---------------------------------------------------------------------------
// 配网页面（内联 HTML，不依赖文件系统；__XX__ 为运行时替换占位符）
// ---------------------------------------------------------------------------
static const char PAGE_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32-S3 配网</title>
<style>
  :root { color-scheme: light dark; }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: -apple-system, "Segoe UI", "PingFang SC", "Microsoft YaHei", sans-serif;
    background: #0f172a; color: #e2e8f0;
    min-height: 100vh; display: flex; align-items: center; justify-content: center;
    padding: 20px;
  }
  .card {
    background: #1e293b; border: 1px solid #334155; border-radius: 16px;
    padding: 28px 24px; width: 100%; max-width: 400px;
    box-shadow: 0 10px 30px rgba(0,0,0,.35);
  }
  h1 { font-size: 20px; margin-bottom: 4px; }
  .sub { color: #94a3b8; font-size: 13px; margin-bottom: 18px; }
  .info {
    background: #0f172a; border: 1px dashed #475569; border-radius: 10px;
    padding: 10px 12px; font-size: 13px; color: #cbd5e1; margin-bottom: 18px; line-height: 1.7;
  }
  .info b { color: #7dd3fc; }
  label { display: block; font-size: 13px; color: #94a3b8; margin: 12px 0 6px; }
  input {
    width: 100%; padding: 12px; border-radius: 10px;
    border: 1px solid #475569; background: #0f172a; color: #e2e8f0;
    font-size: 15px; outline: none;
  }
  input:focus { border-color: #38bdf8; }
  button {
    width: 100%; margin-top: 20px; padding: 13px; border: none; border-radius: 10px;
    background: #38bdf8; color: #082f49; font-size: 15px; font-weight: 700; cursor: pointer;
  }
  button:active { transform: scale(.98); }
  .note { margin-top: 14px; font-size: 12px; color: #64748b; line-height: 1.8; }
  .msg { text-align: center; padding: 8px 0; }
  .msg .big { font-size: 17px; font-weight: 700; color: #4ade80; }
  .msg .bad { font-size: 17px; font-weight: 700; color: #f87171; }
  .msg p { margin-top: 10px; font-size: 13px; color: #cbd5e1; line-height: 1.8; }
  .msg a {
    display: inline-block; margin-top: 18px; padding: 10px 22px; border-radius: 10px;
    background: #38bdf8; color: #082f49; font-size: 14px; font-weight: 700; text-decoration: none;
  }
</style>
</head>
<body>
  <div class="card">
    <h1>ESP32-S3 配网</h1>
    <div class="sub">设备当前处于配网热点模式，请选择要连接的 Wi-Fi</div>
    <div class="info">
      热点：<b>__AP_SSID__</b>（开放网络，无密码）<br>
      配网地址：<b>__AP_IP__</b>
    </div>
    <form method="post" action="/save" autocomplete="off">
      <label for="ssid">Wi-Fi 名称（SSID）</label>
      <input id="ssid" name="ssid" maxlength="32" required placeholder="例如：MyHomeWiFi">
      <label for="pass">密码</label>
      <input id="pass" name="pass" type="password" maxlength="64" placeholder="开放网络可留空">
      <button type="submit">保存并连接</button>
    </form>
    <div class="note">
      · 仅支持 2.4GHz Wi-Fi，5GHz 无法连接<br>
      · 保存后设备自动退出热点并连接该网络，本页随后断开<br>
      · 若连接失败，热点会重新出现，请重试或换一个网络<br>
      · 也可用桌面端上位机配网（同 IP 192.168.4.1，端口 9999）
    </div>
  </div>
</body>
</html>)HTML";

// 保存成功页
static const char SAVE_OK_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>已保存</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: -apple-system, "Segoe UI", "PingFang SC", "Microsoft YaHei", sans-serif;
    background: #0f172a; color: #e2e8f0;
    min-height: 100vh; display: flex; align-items: center; justify-content: center; padding: 20px;
  }
  .card { background: #1e293b; border: 1px solid #334155; border-radius: 16px; padding: 28px 24px; width: 100%; max-width: 400px; }
  .msg { text-align: center; }
  .msg .big { font-size: 18px; font-weight: 700; color: #4ade80; }
  .msg p { margin-top: 12px; font-size: 13px; color: #cbd5e1; line-height: 1.9; text-align: left; }
  .msg p b { color: #7dd3fc; }
  .msg .tip { color: #64748b; font-size: 12px; }
</style>
</head>
<body>
  <div class="card">
    <div class="msg">
      <div class="big">✓ 已保存</div>
      <p>设备正在连接 <b>__SSID__</b>，并自动退出当前热点。</p>
      <p>本页马上会断开；若连接失败（密码错误 / 信号弱 / 5GHz），
         热点会重新出现，请连回热点重试或换一个网络。</p>
      <p class="tip">也可以保持连上热点，用桌面端上位机继续管理网络配置。</p>
    </div>
  </div>
</body>
</html>)HTML";

// 保存失败页
static const char SAVE_ERR_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>保存失败</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: -apple-system, "Segoe UI", "PingFang SC", "Microsoft YaHei", sans-serif;
    background: #0f172a; color: #e2e8f0;
    min-height: 100vh; display: flex; align-items: center; justify-content: center; padding: 20px;
  }
  .card { background: #1e293b; border: 1px solid #334155; border-radius: 16px; padding: 28px 24px; width: 100%; max-width: 400px; }
  .msg { text-align: center; }
  .msg .bad { font-size: 18px; font-weight: 700; color: #f87171; }
  .msg p { margin-top: 12px; font-size: 13px; color: #cbd5e1; line-height: 1.9; }
  .msg a {
    display: inline-block; margin-top: 18px; padding: 10px 22px; border-radius: 10px;
    background: #38bdf8; color: #082f49; font-size: 14px; font-weight: 700; text-decoration: none;
  }
</style>
</head>
<body>
  <div class="card">
    <div class="msg">
      <div class="bad">✗ 保存失败</div>
      <p>Wi-Fi 名称不能为空，或已保存满 3 个网络上限。</p>
      <a href="/">返回重试</a>
    </div>
  </div>
</body>
</html>)HTML";

// HTML 转义（成功页回显用户输入的 SSID 用）
static String htmlEscape(const String& s) {
  String out;
  out.reserve(s.length());
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default:  out += c; break;
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
void WebProvisioner::begin() {
  _lastHitAt = millis();
  if (_started) return;
  _dns.start(53, "*", WiFi.softAPIP());              // 任意域名 → 热点 IP
  _http.on("/", HTTP_GET,  [this]() { _handleRoot(); });
  _http.on("/save", HTTP_POST, [this]() { _handleSave(); });
  _http.onNotFound([this]() { _handleNotFound(); });
  _http.begin();
  _started = true;
  Serial.println("[WebProv] 配网网页已开启: http://" + WiFi.softAPIP().toString());
}

void WebProvisioner::stop() {
  if (!_started) return;
  _http.stop();
  _dns.stop();
  _started = false;
  _applyAt = 0;
  Serial.println("[WebProv] 配网网页已停止");
}

void WebProvisioner::handle() {
  if (!_started) return;
  _dns.processNextRequest();
  _http.handleClient();

  // 保存成功后延迟退出热点（给浏览器一点时间显示成功页）
  if (_applyAt && (int32_t)(millis() - _applyAt) >= 0) {
    _applyAt = 0;
    clockMgr.requestApplyProvisioning();
  }
}

bool WebProvisioner::hasClient() const {
  // 30 秒内有网页访问视为“有客户端在操作”，配网超时深睡时续期
  return _started && (millis() - _lastHitAt < 30000);
}

// GET /：配网表单（动态注入 AP SSID 与 IP）
void WebProvisioner::_handleRoot() {
  _lastHitAt = millis();
  String page = FPSTR(PAGE_HTML);
  page.replace("__AP_SSID__", String(AP_SSID));
  page.replace("__AP_IP__", WiFi.softAPIP().toString());
  _http.send(200, "text/html; charset=utf-8", page);
}

// POST /save：保存网络并退出配网（同上位机 add_wifi_config 逻辑）
void WebProvisioner::_handleSave() {
  _lastHitAt = millis();
  String ssid = _http.arg("ssid");
  String pass = _http.arg("pass");
  ssid.trim();

  if (ssid.isEmpty() || !wifiConfigAdd(ssid, pass)) {
    _http.send(200, "text/html; charset=utf-8", FPSTR(SAVE_ERR_HTML));
    return;
  }

  String page = FPSTR(SAVE_OK_HTML);
  page.replace("__SSID__", htmlEscape(ssid));
  _http.send(200, "text/html; charset=utf-8", page);
  _applyAt = millis() + 1500;   // 1.5s 后退出热点并连接新网络
}

// 其他路径：302 到主页（手机/电脑的 captive portal 检测会被带到这里）
void WebProvisioner::_handleNotFound() {
  _lastHitAt = millis();
  _http.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
  _http.send(302, "text/plain", "");
}
