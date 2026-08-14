// MainWindowWifiPage.cpp — 配网页：板端网络配置管理（/wifi_config.json）
// 板端无网络配置/全部连不上时会自动开启配网热点(AP)，LCD 显示 SSID 与 IP；
// 连接设备热点后，在本页添加你的 Wi-Fi（SSID+密码，最多 3 个），
// 板端保存后自动退出热点并连接新网络。
#include "MainWindow.h"

#include <QTableWidget>
#include <QHeaderView>
#include <QAbstractItemView>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QMessageBox>

// ---------------------------------------------------------------
// 第七个页面：配网（板端网络配置管理）
// ---------------------------------------------------------------
QWidget* MainWindow::buildWifiPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);

    // 配网模式提示条
    m_wifiApLabel = new QLabel(QStringLiteral("未连接"), page);
    m_wifiApLabel->setWordWrap(true);
    m_wifiApLabel->setStyleSheet(QStringLiteral("color:#888888;background:#f3f3f5;border-radius:4px;padding:6px 10px;"));
    v->addWidget(m_wifiApLabel);

    // 说明
    QLabel* tip = new QLabel(
        QStringLiteral("板端保存 /wifi_config.json（最多 3 个网络，连接顺序 = 从上到下）。\n"
                       "无配置或全部连不上时，板端自动开热点 esp32s3（开放网络，无密码）并显示在屏幕上；\n"
                       "手机/电脑连上该热点后，浏览器会自动弹出配网页（http://192.168.4.1）即可配网；\n"
                       "本程序也会自动连接 192.168.4.1 进入本页，添加你家/公司 Wi-Fi，板端保存后自动联网。"), page);
    tip->setWordWrap(true);
    tip->setStyleSheet(QStringLiteral("color:#6a6a72;font-size:12px;"));
    v->addWidget(tip);

    // 已有配置表格
    QGroupBox* listBox = new QGroupBox("板端已保存的网络（连接顺序 = 从上到下）", page);
    QVBoxLayout* listLay = new QVBoxLayout(listBox);
    m_wifiTable = new QTableWidget(0, 2, listBox);
    m_wifiTable->setHorizontalHeaderLabels(QStringList() << "SSID" << "密码");
    m_wifiTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_wifiTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_wifiTable->verticalHeader()->setVisible(false);
    m_wifiTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_wifiTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_wifiTable->setMaximumHeight(180);
    listLay->addWidget(m_wifiTable);
    v->addWidget(listBox);

    // 新增 / 更新网络
    QGroupBox* addBox = new QGroupBox("新增 / 更新网络（最多 3 个）", page);
    QHBoxLayout* addLay = new QHBoxLayout(addBox);
    addLay->addWidget(new QLabel("Wi-Fi 名:", addBox));
    m_wifiSsidEdit = new QLineEdit(addBox);
    m_wifiSsidEdit->setPlaceholderText("SSID");
    m_wifiSsidEdit->setMaxLength(32);
    addLay->addWidget(m_wifiSsidEdit, 1);
    addLay->addWidget(new QLabel("密码:", addBox));
    m_wifiPassEdit = new QLineEdit(addBox);
    m_wifiPassEdit->setEchoMode(QLineEdit::Password);
    m_wifiPassEdit->setPlaceholderText("（开放网络可留空）");
    addLay->addWidget(m_wifiPassEdit, 1);
    m_wifiAddBtn = new QPushButton("添加", addBox);
    addLay->addWidget(m_wifiAddBtn);
    v->addWidget(addBox);

    // 操作区
    QHBoxLayout* opLay = new QHBoxLayout;
    m_wifiClearBtn = new QPushButton("清空全部网络（板端将进入配网模式）", page);
    opLay->addWidget(m_wifiClearBtn);
    opLay->addStretch(1);
    v->addLayout(opLay);

    m_wifiStatus = new QLabel(QStringLiteral("未连接：连接后在此管理板端网络配置"), page);
    m_wifiStatus->setWordWrap(true);
    v->addWidget(m_wifiStatus);
    v->addStretch(1);

    // 初始禁用（连接成功后启用）
    m_wifiSsidEdit->setEnabled(false);
    m_wifiPassEdit->setEnabled(false);
    m_wifiAddBtn->setEnabled(false);
    m_wifiClearBtn->setEnabled(false);
    return page;
}

// 板端返回网络配置：刷新表格 + 更新配网模式提示
void MainWindow::onWifiConfigReceived(const QList<WifiConfigItem>& configs, bool apMode) {
    m_wifiTable->setRowCount(configs.size());
    for (int i = 0; i < configs.size(); ++i) {
        m_wifiTable->setItem(i, 0, new QTableWidgetItem(configs.at(i).ssid));
        m_wifiTable->setItem(i, 1, new QTableWidgetItem(configs.at(i).pass));
    }

    if (apMode) {
        m_wifiApLabel->setText(QStringLiteral("⚠ 板端处于配网热点模式（无网络配置或全部连不上）。\n"
                                              "连接设备热点 esp32s3 后，在下方添加你的 Wi-Fi 即可联网。"));
        m_wifiApLabel->setStyleSheet(QStringLiteral("color:#b45309;background:#fef3c7;border-radius:4px;padding:6px 10px;font-weight:600;"));
        m_wifiStatus->setText(QStringLiteral("板端等待配网：添加网络后，板端保存并自动连接（约几秒）。"));
        m_wifiStatus->setStyleSheet(QStringLiteral("color:#b45309;"));
        // 板端处于配网模式 → 自动切到本页，用户可直接输入 Wi-Fi
        if (m_tabs && m_wifiPage) m_tabs->setCurrentWidget(m_wifiPage);
    } else {
        m_wifiApLabel->setText(QStringLiteral("板端已联网（非配网模式），本页可增删板端保存的网络。"));
        m_wifiApLabel->setStyleSheet(QStringLiteral("color:#16a34a;background:#ecfdf5;border-radius:4px;padding:6px 10px;"));
        m_wifiStatus->setText(QStringLiteral("已获取板端网络配置（%1 个）。").arg(configs.size()));
        m_wifiStatus->setStyleSheet(QString());
    }
}

// 添加网络 → 发给板子；板端保存成功后 ack，配网模式下自动连接新网络
void MainWindow::onAddWifiClicked() {
    if (!m_client->isConnected()) {
        onLog(QStringLiteral("[配网] 未连接，无法添加网络"));
        return;
    }
    const QString ssid = m_wifiSsidEdit->text().trimmed();
    if (ssid.isEmpty()) {
        m_wifiStatus->setText(QStringLiteral("✗ Wi-Fi 名不能为空"));
        m_wifiStatus->setStyleSheet(QStringLiteral("color:#e74c3c;"));
        return;
    }
    m_wifiStatus->setText(QStringLiteral("已发送，等待板端保存并回执..."));
    m_wifiStatus->setStyleSheet(QString());
    m_client->addWifiConfig(ssid, m_wifiPassEdit->text());
}

// 清空全部网络配置 → 板端进入配网模式（连接将断开）
void MainWindow::onClearWifiClicked() {
    if (!m_client->isConnected()) {
        onLog(QStringLiteral("[配网] 未连接，无法清除网络配置"));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("清空全部网络配置"),
                              QStringLiteral("确定清空板端保存的全部网络配置？\n"
                                             "清空后板端将进入配网热点模式，当前连接会断开。"),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    m_wifiStatus->setText(QStringLiteral("已发送，板端清空后将进入配网模式..."));
    m_wifiStatus->setStyleSheet(QString());
    m_client->clearWifiConfig();
}
