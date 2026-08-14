// LocalConfig.h — 上位机本地配置（config.json）
// 保存内容：上次连接用的板子 IP / 端口、状态/日志刷新频率。
// 启动时读取；文件不存在（或损坏）时用默认参数新建一个。
// 配置文件与可执行文件同目录（config.json），跟随程序走，免安装也免写注册表。
#pragma once

#include <QString>

class LocalConfig {
public:
    // 一条本地配置（默认值 = 首次启动的初始参数）
    struct Data {
        QString host      = "192.168.137.2";  // 默认板子 IP（Windows 热点下第一块板一般是 .2）
        int     port      = 9999;             // 默认遥测端口（与固件 TELEMETRY_PORT 一致）
        int     logFreqMs = 3000;             // 默认状态/日志刷新频率（3 秒，0=关闭）
        bool    loaded    = false;   // true=成功从已有配置文件读取（供启动时判断是否自动连接）
    };

    // 配置文件路径：可执行文件旁的 config.json
    static QString filePath();

    // 读取配置；文件不存在/损坏时回退默认值并新建文件
    static Data load();

    // 保存配置到文件；失败返回 false
    static bool save(const Data& data);
};
