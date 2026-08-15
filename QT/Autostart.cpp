// Autostart.cpp — 开机自启动实现（Windows）
// 用系统 API 在“启动”文件夹里创建/删除快捷方式：
//   · SHGetKnownFolderPath(FOLDERID_Startup)  取真实的“启动”文件夹（多语言系统也正确）
//   · IShellLinkW + IPersistFile              创建/覆盖 .lnk
// 全程不访问注册表；只增删我们自己命名的那个 .lnk，其它自启动项一概不碰。
#include "Autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>       // CoInitializeEx / CoCreateInstance / CoTaskMemFree
#include <shlobj.h>        // SHGetKnownFolderPath
#include <knownfolders.h>  // FOLDERID_Startup
#include <shobjidl.h>      // IShellLinkW / IPersistFile / CLSID_ShellLink
#include <wchar.h>
#endif

namespace Autostart {

#ifdef Q_OS_WIN
// 自启动快捷方式文件名（固定、唯一；删除时也只删它）
static const wchar_t kShortcutName[] = L"ESP32TelemetryPanel.lnk";

// 取系统“启动”文件夹：SHGetKnownFolderPath 返回的是真实路径，
// 中文/英文系统都对（不用拼字符串猜路径，更不用动注册表）。
static QString startupDir() {
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Startup, 0, nullptr, &p))) {
        QString dir = QString::fromWCharArray(p);
        CoTaskMemFree(p);
        if (!dir.isEmpty()) return dir;
    }
    // 兜底：标准位置（正常系统不会走到这里）
    return QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation)
           + QStringLiteral("/Startup");
}
#endif

QString shortcutPath() {
#ifdef Q_OS_WIN
    const QString dir = startupDir();
    return dir.isEmpty() ? QString()
                         : QDir(dir).filePath(QString::fromWCharArray(kShortcutName));
#else
    return QString();
#endif
}

bool isEnabled() {
    const QString p = shortcutPath();
    return !p.isEmpty() && QFile::exists(p);
}

bool enable() {
#ifdef Q_OS_WIN
    const QString exe = QCoreApplication::applicationFilePath();
    if (exe.isEmpty()) return false;

    const QString dir = startupDir();
    if (dir.isEmpty()) return false;
    if (!QDir().mkpath(dir)) return false;          // 防御：确保“启动”文件夹存在

    const QString lnk = QDir(dir).filePath(QString::fromWCharArray(kShortcutName));
    const QString workDir = QDir::toNativeSeparators(QFileInfo(exe).absolutePath());
    const wchar_t* wExe  = reinterpret_cast<const wchar_t*>(exe.utf16());
    const wchar_t* wWork = reinterpret_cast<const wchar_t*>(workDir.utf16());
    const wchar_t* wLnk  = reinterpret_cast<const wchar_t*>(lnk.utf16());

    HRESULT hr = E_FAIL;
    // Qt 若已初始化过 COM 可能报 RPC_E_CHANGED_MODE：此时 COM 已可用，继续执行
    const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comReady = SUCCEEDED(hrCo) || hrCo == RPC_E_CHANGED_MODE;
    if (comReady) {
        IShellLinkW* psl = nullptr;
        hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                              IID_IShellLinkW, reinterpret_cast<void**>(&psl));
        if (SUCCEEDED(hr) && psl) {
            psl->SetPath(wExe);
            psl->SetArguments(L"--tray");                     // 开机直接进系统托盘
            psl->SetWorkingDirectory(wWork);
            psl->SetDescription(L"ESP32-S3 Telemetry Panel (start in tray)");
            psl->SetIconLocation(wExe, 0);

            IPersistFile* ppf = nullptr;
            if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile,
                                              reinterpret_cast<void**>(&ppf)))) {
                hr = ppf->Save(wLnk, TRUE);    // TRUE = 覆盖已存在的同名快捷方式（自愈）
                ppf->Release();
            }
            psl->Release();
        }
        if (SUCCEEDED(hrCo)) CoUninitialize();
    }
    return SUCCEEDED(hr) && QFile::exists(lnk);
#else
    return false;
#endif
}

bool disable() {
    const QString p = shortcutPath();
    return !p.isEmpty() && QFile::remove(p);
}

} // namespace Autostart
