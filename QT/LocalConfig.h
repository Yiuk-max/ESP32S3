// LocalConfig.h — 上位机本地配置（config.json）
// 保存内容：上次连接用的板子 IP / 端口、状态/日志刷新频率、
// 传感器面板的 LHM 地址 / 推送周期 / 各显示位置（cpu/gpu/ram/disk）指派了哪个传感器。
// 启动时读取；文件不存在（或损坏）时用默认参数新建一个。
// 配置文件与可执行文件同目录（config.json），跟随程序走，免安装也免写注册表。
#pragma once

#include <QString>
#include <QMap>

class LocalConfig {
public:
    // 预览面板一个位置（cpu/gpu/ram/disk）的指派
    struct SlotAssignment {
        QString sensorId;    // 空 = 未指派
        QString sensorName;  // 显示名（清洗/截断后的，与板端规则一致）
        double  minV = 0;    // 量程下限
        double  maxV = 100;  // 量程上限
    };

    // 一条本地配置（默认值 = 首次启动的初始参数）
    struct Data {
        QString host      = "192.168.137.2";  // 默认板子 IP（Windows 热点下第一块板一般是 .2）
        int     port      = 9999;             // 默认遥测端口（与固件 TELEMETRY_PORT 一致）
        int     logFreqMs = 3000;             // 默认状态/日志刷新频率（3 秒，0=关闭）
        QString lhmUrl    = "http://localhost:8085/data.json";  // LHM Web 服务地址
        int     sensorPushPeriodMs = 1000;    // 传感器推送周期（默认 1 秒）
        QMap<QString, SlotAssignment> sensorSlots;  // 槽位指派（键 cpu/gpu/ram/disk）
        bool    loaded    = false;   // true=成功从已有配置文件读取（供启动时判断是否自动连接）
    };

    // 配置文件路径：可执行文件旁的 config.json
    static QString filePath();

    // 读取配置；文件不存在/损坏时回退默认值并新建文件
    static Data load();

    // 保存配置到文件；失败返回 false
    static bool save(const Data& data);
};
