// MainWindowControlPage.cpp — 控制页：背板灯效 / 显示模式 / 背光亮度
#include "MainWindow.h"

#include <QRadioButton>
#include <QButtonGroup>
#include <QSlider>
#include <QComboBox>
#include <QGroupBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QWidget>

// ---------------------------------------------------------------
// 设置页·子页一：背板灯效 + 显示模式 + 背光亮度
// ---------------------------------------------------------------
QWidget* MainWindow::buildControlPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);

    // ---- 背板 RGB 灯 ----
    QGroupBox* ledBox = new QGroupBox("背板 RGB 灯", page);
    QVBoxLayout* ledLay = new QVBoxLayout(ledBox);
    m_ledDefault = new QRadioButton("默认（跟随播放画面主题色）", ledBox);
    m_ledRainbow = new QRadioButton("彩虹渐变", ledBox);
    m_ledWhite   = new QRadioButton("白色渐变（呼吸）", ledBox);
    m_ledOff     = new QRadioButton("关闭", ledBox);
    m_ledDefault->setChecked(true);
    m_ledGroup = new QButtonGroup(page);
    m_ledGroup->addButton(m_ledDefault, 0);
    m_ledGroup->addButton(m_ledRainbow, 1);
    m_ledGroup->addButton(m_ledWhite,   2);
    m_ledGroup->addButton(m_ledOff,     3);
    ledLay->addWidget(m_ledDefault);
    ledLay->addWidget(m_ledRainbow);
    ledLay->addWidget(m_ledWhite);
    ledLay->addWidget(m_ledOff);

    // ---- 显示模式 ----
    QGroupBox* modeBox = new QGroupBox("显示模式", page);
    QVBoxLayout* modeLay = new QVBoxLayout(modeBox);
    m_modeAuto   = new QRadioButton("双模式轮流（表情包 ↔ 时间屏幕）", modeBox);
    m_modeEmoji  = new QRadioButton("表情包轮播", modeBox);
    m_modeClock  = new QRadioButton("时间屏幕", modeBox);
    m_modeSensor = new QRadioButton("传感器面板（需上位机推送数据）", modeBox);
    m_modeClock->setChecked(true);   // 默认时间屏幕（与固件默认一致）
    m_modeGroup = new QButtonGroup(page);
    m_modeGroup->addButton(m_modeAuto,  0);
    m_modeGroup->addButton(m_modeEmoji, 1);
    m_modeGroup->addButton(m_modeClock, 2);
    m_modeGroup->addButton(m_modeSensor, 3);
    modeLay->addWidget(m_modeAuto);
    modeLay->addWidget(m_modeEmoji);
    modeLay->addWidget(m_modeClock);
    modeLay->addWidget(m_modeSensor);

    // ---- 背光亮度 ----
    QGroupBox* brightBox = new QGroupBox("背光亮度", page);
    QVBoxLayout* brightLay = new QVBoxLayout(brightBox);
    QHBoxLayout* brightRow = new QHBoxLayout;
    m_brightnessSlider = new QSlider(Qt::Horizontal, brightBox);
    m_brightnessSlider->setRange(0, 255);
    m_brightnessSlider->setValue(120);   // 与板端 config.h 的 LCD_BRIGHTNESS 默认一致
    m_brightnessSlider->setTickPosition(QSlider::TicksBelow);
    m_brightnessSlider->setTickInterval(51);
    brightRow->addWidget(new QLabel("0", brightBox));
    brightRow->addWidget(m_brightnessSlider, 1);
    brightRow->addWidget(new QLabel("255", brightBox));
    brightLay->addLayout(brightRow);
    m_brightnessLabel = new QLabel(QStringLiteral("亮度: %1 (%2%)")
                                       .arg(120).arg((120 * 100 + 127) / 255), brightBox);
    brightLay->addWidget(m_brightnessLabel);
    brightBox->setMaximumWidth(600);

    // ---- 状态/日志刷新频率 ----
    QGroupBox* freqBox = new QGroupBox("状态/日志刷新频率", page);
    QHBoxLayout* freqLay = new QHBoxLayout(freqBox);
    m_logFreqCombo = new QComboBox(freqBox);
    m_logFreqCombo->addItem(QStringLiteral("关闭自动刷新"), 0);
    m_logFreqCombo->addItem(QStringLiteral("0.5 秒"), 500);
    m_logFreqCombo->addItem(QStringLiteral("1 秒"), 1000);
    m_logFreqCombo->addItem(QStringLiteral("2 秒"), 2000);
    m_logFreqCombo->addItem(QStringLiteral("3 秒（默认）"), 3000);
    m_logFreqCombo->addItem(QStringLiteral("5 秒"), 5000);
    m_logFreqCombo->addItem(QStringLiteral("10 秒"), 10000);
    m_logFreqCombo->setCurrentIndex(4);   // 默认 3 秒
    freqLay->addWidget(m_logFreqCombo);
    freqBox->setMaximumWidth(600);

    // ---- 指令结果 ----
    m_ctrlStatus = new QLabel("未连接：连接后在此控制板端灯效与显示模式", page);
    m_ctrlStatus->setWordWrap(true);

    v->addWidget(ledBox);
    v->addWidget(modeBox);
    v->addWidget(brightBox);
    v->addWidget(freqBox);
    v->addWidget(m_ctrlStatus);
    v->addStretch(1);
    return page;
}

// 控制页：用户点了灯效单选 → 发给板子
void MainWindow::onLedStyleClicked(int id) {
    if (!m_client->isConnected()) {
        onLog(QStringLiteral("[控制] 未连接，无法设置灯效"));
        return;
    }
    static const char* styles[] = {"default", "rainbow", "white_fade", "off"};
    if (id < 0 || id > 3) return;
    m_client->setLedStyle(QString::fromLatin1(styles[id]));
}

// 控制页：用户点了显示模式单选 → 发给板子
void MainWindow::onModeClicked(int id) {
    if (!m_client->isConnected()) {
        onLog(QStringLiteral("[控制] 未连接，无法设置显示模式"));
        return;
    }
    static const char* modes[] = {"auto", "emoji", "clock", "sensor"};
    if (id < 0 || id > 3) return;
    m_client->setDisplayMode(QString::fromLatin1(modes[id]));
}

// 控制页：亮度滑块松手 → 发给板子（拖动过程不发送，只在松手时发一次）
void MainWindow::onBrightnessChanged(int value) {
    if (!m_client->isConnected()) {
        onLog(QStringLiteral("[控制] 未连接，无法设置亮度"));
        return;
    }
    m_client->setBrightness(qBound(0, value, 255));
}
