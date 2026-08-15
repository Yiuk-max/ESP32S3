
// Autostart.h — 开机自启动
// 实现方式：在 Windows“启动”文件夹里创建/删除快捷方式（.lnk），
//           完全不修改注册表（绝不碰 HKCU/HKLM 的 Run 键），
//           只增删我们自己的一个 .lnk，不影响用户其它自启动项。
// 快捷方式带 --tray 参数 → 开机后直接进入系统托盘，不弹主窗口。
#pragma once

#include <QString>

namespace Autostart {
    QString shortcutPath();   // 自启动快捷方式完整路径（空 = 当前平台不支持）
    bool isEnabled();         // 快捷方式是否已存在
    bool enable();            // 创建快捷方式（成功返回 true）
    bool disable();           // 删除快捷方式（成功返回 true）
}
