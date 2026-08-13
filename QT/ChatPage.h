// ChatPage.h — AI 对话页：DeepSeek 聊天 + function_calling（play_emoji → 板子播表情包）
// 对话由上位机(PC)直接 HTTPS 调用 DeepSeek /chat/completions，
// AI 返回工具调用时解析出表情包名，经 TelemetryClient::playAnimation 发给板子。
#pragma once

#include <QWidget>
#include <QJsonArray>

class QPushButton;
class QTextBrowser;
class QTextEdit;
class QLabel;
class QToolButton;
class QMenu;
class QAction;
class QActionGroup;
class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QProcess;
class TelemetryClient;

class ChatPage : public QWidget {
    Q_OBJECT
public:
    explicit ChatPage(TelemetryClient* client, QWidget* parent = nullptr);

    // 板端 AI 配置同步（API 地址/模型/人格提示词/总开关/明文 Key，Key 来自板端 get_ai_config）
    void applyAiConfig(const QString& baseUrl, const QString& model,
                       const QString& systemPrompt, bool enabled, const QString& apiKey);
    // 板端可用表情包列表（/gifs 目录，注入 system prompt 供 AI 准确调用）
    void setAvailableAnims(const QStringList& anims);
    // 板子对 play_anim 的确认结果（MainWindow 收到 ack 后转达）
    void notifyPlayAnimResult(bool ok);
    // 请求主窗口在“程序右上角”弹 toast（error=true 红色，否则绿色）
    void showToast(const QString& text, bool error = false);

signals:
    void toastRequested(const QString& text, bool error);   // → MainWindow::showToast

public slots:
    void onBoardAnimList(const QStringList& anims);   // connect(client, animListReceived, ...)

private slots:
    void onSendClicked();
    void onReplyFinished();
    void onRequestTimeout();   // 单次请求超时兜底（防止网络卡住后界面一直禁用）

private:
    bool eventFilter(QObject* obj, QEvent* ev) override;  // Enter 发送 / Shift+Enter 换行
    void appendRichText(const QString& html);   // 追加 HTML 前复位格式，避免样式残留到下一行
    void sendChatRequest();        // 分发：默认走系统 curl，可退回 Qt 网络
    void sendViaCurl();            // 用系统 curl.exe 发送（绕开 Qt HTTPS 收不回的问题）
    void sendViaQtNetwork();       // 原 QNetworkAccessManager 路径
    void processToolCalls(const QJsonObject& message);
    void handleRequestError(const QString& baseMsg, const QByteArray& body);
    void handleResponseBody(const QByteArray& body);   // Qt / curl 共用响应解析
    void finishReply(QNetworkReply* reply, const QByteArray& body); // 收尾：停表/复位/删除 reply
    void appendMessage(const QString& who, const QString& text);
    void setBusy(bool busy);
    QString formatDuration(qint64 ms) const;
    QString apiEndpoint() const;
    QJsonArray buildMessages() const;
    QJsonArray buildTools() const;

    TelemetryClient* m_client = nullptr;
    QNetworkAccessManager* m_net = nullptr;

    // 会话配置（来自板端 AI 设置；api_key 为板端明文，仅存内存用于发请求，不回显）
    QString     m_baseUrl = "https://api.deepseek.com";
    QString     m_model = "deepseek-chat";
    QString     m_systemPrompt;
    bool        m_enabled = false;
    QString     m_aiKey;              // 板端保存的明文 API Key（get_ai_config 回传）
    QStringList m_anims;              // 板端可用表情包

    // 会话状态
    QJsonArray  m_history;            // 已发送的消息（system 之外）
    int         m_toolRound = 0;      // 当前轮次已连续工具调用次数（防死循环）
    bool        m_busy = false;
    QString     m_lastPlayAnim;       // 最近一次发给板子的动画名（ack 反馈显示用）
    qint64      m_reqStartMs = 0;     // 本次对话请求的开始时刻（算总耗时用）

    // 请求超时保护（防止网络卡住后界面一直禁用）
    QTimer*         m_reqTimer = nullptr;
    QNetworkReply*  m_currentReply = nullptr;
    bool            m_aborting = false;  // 主动取消（清空/超时）时抑制“请求失败”提示
    bool            m_slowWarned = false; // 已提示过“响应较慢”（两段式超时第一段）
    // 容错：chunked 结束标志（0\r\n\r\n）可能被中间设备吞掉，JSON 闭合即视为响应完整
    bool            m_earlyDone = false;
    QByteArray      m_earlyBody;

    // UI（无临时 API Key 输入框：Key 只从板端读取，避免明文 Key 在 PC 侧被临时输入/暴露）
    QLabel*       m_modelLabel = nullptr;   // 顶部模型显示（固定 deepseek）
    QLabel*       m_thinkingLabel = nullptr;// 顶部模型右侧：AI 思考状态（●●● 正在思考）
    QTimer*       m_thinkTimer = nullptr;   // 思考动画定时器（点点循环）
    int           m_thinkFrame = 0;         // 思考动画帧
    QToolButton*  m_moreBtn = nullptr;      // “更多设置”下拉（收纳不常用网络选项）
    QAction*      m_proxyAction = nullptr;  // 更多设置：使用系统代理
    QAction*      m_useCurlAction = nullptr;// 更多设置：用系统 curl 发送
    QActionGroup* m_sslGroup = nullptr;     // 更多设置：TLS 模式（Schannel/关校验/OpenSSL）
    QTextBrowser* m_view = nullptr;
    QTextEdit*    m_input = nullptr;        // 底部多行输入框（web 聊天风格）
    QPushButton*  m_sendBtn = nullptr;
    QPushButton*  m_clearBtn = nullptr;

    // 系统 curl 发送（QProcess 方式）
    QProcess*     m_proc = nullptr;
};
