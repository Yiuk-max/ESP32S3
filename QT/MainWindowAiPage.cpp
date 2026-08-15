// MainWindowAiPage.cpp — 设置页·AI 设置子页：基础配置读写（存板端 /ai_config.json）
#include "MainWindow.h"
#include "ChatPage.h"

#include <QGroupBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QWidget>

// ---------------------------------------------------------------
// 设置页·子页二：AI 设置（基础配置，存板端 /ai_config.json）
// ---------------------------------------------------------------
QWidget* MainWindow::buildAiPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);

    QGroupBox* box = new QGroupBox("AI 基础配置", page);
    QVBoxLayout* bv = new QVBoxLayout(box);

    // ---- 模型商 / API 地址 / 模型 / API Key ----
    QFormLayout* f = new QFormLayout;
    m_aiVendor = new QComboBox(box);
    m_aiVendor->addItem("DeepSeek", QStringLiteral("deepseek"));
    f->addRow("模型商:", m_aiVendor);

    m_aiBaseUrl = new QLineEdit("https://api.deepseek.com", box);
    f->addRow("API 地址:", m_aiBaseUrl);

    m_aiModel = new QComboBox(box);
    m_aiModel->setEditable(true);       // 可手动输入自定义模型名
    m_aiModel->addItem("deepseek-chat");
    m_aiModel->addItem("deepseek-reasoner");
    f->addRow("模型:", m_aiModel);

    m_aiApiKey = new QLineEdit(box);
    m_aiApiKey->setEchoMode(QLineEdit::Password);
    m_aiApiKey->setPlaceholderText("输入新的 API Key（留空 = 不修改板端已有 Key）");
    f->addRow("API Key:", m_aiApiKey);
    bv->addLayout(f);

    m_aiKeyState = new QLabel("板端未设置 API Key", box);
    m_aiKeyState->setWordWrap(true);
    bv->addWidget(m_aiKeyState);

    // ---- AI 人格/系统提示词 ----
    bv->addWidget(new QLabel("AI 人格/系统提示词（存板端，供后续 AI 对话/function_calling 使用）:", box));
    m_aiPrompt = new QPlainTextEdit(box);
    m_aiPrompt->setPlaceholderText(
        "例如：你是这台表情包播放器上的小助手，负责根据对话内容调用合适的表情包……");
    m_aiPrompt->setFixedHeight(140);
    bv->addWidget(m_aiPrompt);

    v->addWidget(box);

    // ---- 保存（右下角）----
    v->addStretch(1);   // 把保存行推到页面底部
    QHBoxLayout* h = new QHBoxLayout;
    m_aiStatus = new QLabel("未连接：连接后在此修改 AI 配置", page);
    m_aiStatus->setWordWrap(true);
    h->addWidget(m_aiStatus, 1);
    m_aiSaveBtn = new QPushButton("保存", page);
    m_aiSaveBtn->setEnabled(false);
    h->addWidget(m_aiSaveBtn);
    v->addLayout(h);
    return page;
}

// 设置页·AI 设置子页：回读板端配置填充到界面
void MainWindow::onAiConfigReceived(const AiConfigData& cfg) {
    if (!cfg.valid) return;

    const int vi = m_aiVendor->findData(cfg.vendor);
    if (vi >= 0) m_aiVendor->setCurrentIndex(vi);
    else {
        m_aiVendor->addItem(cfg.vendor, cfg.vendor);   // 板端有未知模型商时动态加一项
        m_aiVendor->setCurrentIndex(m_aiVendor->count() - 1);
    }
    m_aiBaseUrl->setText(cfg.baseUrl);

    const int mi = m_aiModel->findText(cfg.model);
    if (mi >= 0) m_aiModel->setCurrentIndex(mi);
    else m_aiModel->setEditText(cfg.model);   // 可编辑 combo：显示自定义模型名

    m_aiApiKey->clear();       // 密码框不留旧值，避免误覆盖
    m_aiKeyState->setText(cfg.apiKeySet
        ? QStringLiteral("板端已设置 Key：%1（输入新 Key 并保存可覆盖）").arg(cfg.apiKeyMasked)
        : QStringLiteral("板端未设置 API Key"));
        m_aiPrompt->setPlainText(cfg.systemPrompt);
    m_aiStatus->setText("✓ 已读取板端配置");   // 连接后回读完成，替换掉旧状态文案
    // 同步到 AI 对话页：API 地址/模型/人格提示词 + 明文 Key（聊天页直接用）
    if (m_chatPage)
        m_chatPage->applyAiConfig(cfg.baseUrl, cfg.model, cfg.systemPrompt, true, cfg.apiKey);
}

// 设置页·AI 设置子页：保存到板子
void MainWindow::onAiSaveClicked() {
    if (!m_client->isConnected()) {
        m_aiStatus->setText("未连接：无法保存");
        return;
    }
    const QString vendor  = m_aiVendor->currentData().toString();
    const QString baseUrl = m_aiBaseUrl->text().trimmed();
    const QString model   = m_aiModel->currentText().trimmed();
    const QString apiKey  = m_aiApiKey->text();   // 空 = 不修改板端已有 key
    const QString prompt  = m_aiPrompt->toPlainText();

    if (baseUrl.isEmpty() || model.isEmpty()) {
        m_aiStatus->setText("API 地址或模型不能为空");
        return;
    }
    m_aiStatus->setText("保存中...");
    m_client->setAiConfig(true, vendor, baseUrl, model, apiKey, prompt);   // AI 功能默认开启
}
