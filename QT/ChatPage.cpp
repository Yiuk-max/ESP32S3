// ChatPage.cpp — AI 对话页实现
#include "ChatPage.h"

#include "TelemetryClient.h"

#include <QLineEdit>
#include <QPushButton>
#include <QTextBrowser>
#include <QCheckBox>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonParseError>
#include <QByteArray>
#include <QTimer>
#include <QNetworkProxy>
#include <QDateTime>
#include <QProcess>
#include <QFile>
#include <QDir>
#include <QUuid>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

ChatPage::ChatPage(TelemetryClient* client, QWidget* parent)
    : QWidget(parent)
    , m_client(client)
{
    m_net = new QNetworkAccessManager(this);
    m_net->setProxy(QNetworkProxy::NoProxy);   // 默认直连（可在页面上切“使用系统代理”）
    connect(m_net, &QNetworkAccessManager::finished, this, &ChatPage::onReplyFinished);

    // 单次请求超时兜底：网络卡住时也能恢复界面（防止“思考中”卡死）
    m_reqTimer = new QTimer(this);
    m_reqTimer->setSingleShot(true);
    connect(m_reqTimer, &QTimer::timeout, this, &ChatPage::onRequestTimeout);

    QVBoxLayout* v = new QVBoxLayout(this);

    // ---- 顶部：API Key（本机调 DeepSeek 用）+ 模型 ----
    QHBoxLayout* top = new QHBoxLayout;
    top->addWidget(new QLabel("API Key:", this));
    m_apiKeyEdit = new QLineEdit(this);
    m_apiKeyEdit->setEchoMode(QLineEdit::Password);
    m_apiKeyEdit->setPlaceholderText("留空 = 自动使用板端保存的 Key（可临时填一个覆盖）");
    m_apiKeyEdit->setMinimumWidth(260);
    top->addWidget(m_apiKeyEdit, 1);
    m_showKeyCheck = new QCheckBox("显示", this);
    top->addWidget(m_showKeyCheck);
    top->addSpacing(8);
    // 网络模式：默认直连；某些网络环境（代理/VPN/TUN）下直连能发但响应收不回，
    // 切到“系统代理”可能就通了
    m_proxyCheck = new QCheckBox("使用系统代理", this);
    top->addWidget(m_proxyCheck);
    connect(m_proxyCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_net->setProxy(on ? QNetworkProxy() : QNetworkProxy::NoProxy);
        appendMessage("系统", on ? "已切换为系统代理模式" : "已切换为直连模式");
    });
    top->addSpacing(8);
    // 默认用系统 curl 发送：本机 Qt 网络栈“请求能发出但响应收不回”，curl 正常
    m_useCurlCheck = new QCheckBox("用系统 curl 发送", this);
    m_useCurlCheck->setChecked(true);
    top->addWidget(m_useCurlCheck);
    top->addSpacing(12);
    top->addWidget(new QLabel("模型:", this));
    m_modelLabel = new QLabel(m_model, this);
    m_modelLabel->setStyleSheet(QStringLiteral("color:#2980b9;font-weight:bold;"));
    top->addWidget(m_modelLabel);
    top->addStretch(1);
    v->addLayout(top);

    // ---- 中间：对话区 ----
    m_view = new QTextBrowser(this);
    v->addWidget(m_view, 1);

    // ---- 底部：输入 + 按钮 ----
    QHBoxLayout* bottom = new QHBoxLayout;
    m_input = new QLineEdit(this);
    m_input->setPlaceholderText("输入消息，例如：播放一个开心的表情包（Enter 发送）");
    bottom->addWidget(m_input, 1);
    m_clearBtn = new QPushButton("清空对话", this);
    bottom->addWidget(m_clearBtn);
    m_sendBtn = new QPushButton("发送", this);
    m_sendBtn->setEnabled(false);
    bottom->addWidget(m_sendBtn);
    v->addLayout(bottom);

    connect(m_sendBtn, &QPushButton::clicked, this, &ChatPage::onSendClicked);
    connect(m_input, &QLineEdit::returnPressed, this, &ChatPage::onSendClicked);
    connect(m_input, &QLineEdit::textChanged, this, [this](const QString& t) {
        m_sendBtn->setEnabled(!t.trimmed().isEmpty() && !m_busy);
    });
    connect(m_clearBtn, &QPushButton::clicked, this, [this]() {
        // 清空同时取消在途请求、复位 busy，保证能继续输入
        if (m_currentReply) {
            m_aborting = true;
            m_currentReply->abort();   // 触发 finished → onReplyFinished 复位
        }
        if (m_proc && m_proc->state() != QProcess::NotRunning) {
            m_aborting = true;
            m_proc->kill();            // 触发 finished → curl lambda 复位
        }
        m_reqTimer->stop();
        m_currentReply = nullptr;
        m_history = QJsonArray();
        m_toolRound = 0;
        m_view->clear();
        m_busy = false;
        m_sendBtn->setEnabled(!m_input->text().trimmed().isEmpty());
        appendMessage("系统", "对话已清空");
    });
    connect(m_showKeyCheck, &QCheckBox::toggled, this, &ChatPage::onToggleKeyVisible);

    appendMessage("系统",
                  "AI 对话已就绪。API Key 自动使用板端保存的 Key（可临时填一个覆盖）；"
                  "AI 可通过 play_emoji 工具让板子播放指定表情包（需先连接板子并刷新过动画列表）。");
}

// ---------------------------------------------------------------
// 外部配置注入
// ---------------------------------------------------------------
void ChatPage::applyAiConfig(const QString& baseUrl, const QString& model,
                             const QString& systemPrompt, bool enabled, const QString& apiKey) {
    if (!baseUrl.trimmed().isEmpty()) m_baseUrl = baseUrl.trimmed();
    if (!model.trimmed().isEmpty())   m_model = model.trimmed();
    m_systemPrompt = systemPrompt;
    m_enabled = enabled;
    m_aiKey = apiKey;              // 板端明文 Key，仅存内存用于发请求
    m_modelLabel->setText(m_model);
}

void ChatPage::setAvailableAnims(const QStringList& anims) {
    m_anims = anims;
}

void ChatPage::onBoardAnimList(const QStringList& anims) {
    setAvailableAnims(anims);
}

void ChatPage::notifyPlayAnimResult(bool ok) {
    appendMessage("🎬 板子", ok
        ? QStringLiteral("已开始播放：%1").arg(m_lastPlayAnim)
        : QStringLiteral("播放失败：板端没有“%1”这个动画").arg(m_lastPlayAnim));
}

// ---------------------------------------------------------------
// 发送
// ---------------------------------------------------------------
void ChatPage::onSendClicked() {
    if (m_busy) return;
    const QString text = m_input->text().trimmed();
    if (text.isEmpty()) return;

    if (m_apiKeyEdit->text().trimmed().isEmpty() && m_aiKey.trimmed().isEmpty()) {
        appendMessage("系统", "板端还没有 API Key：请到「AI 设置」页填写并保存，聊天页会自动使用");
        return;
    }
    if (m_model.isEmpty()) {
        appendMessage("系统", "模型未配置，可在“AI 设置”页填写模型后重新连接板子");
        return;
    }

    m_history.append(QJsonObject{{"role", "user"}, {"content", text}});
    appendMessage("我", text);
    m_input->clear();

    m_reqStartMs = QDateTime::currentMSecsSinceEpoch();   // 记录开始时刻（含工具调用轮次）
    m_toolRound = 0;
    setBusy(true);
    sendChatRequest();
}

void ChatPage::sendChatRequest() {
    // 默认走系统 curl（本机 Qt 网络栈请求能发出但响应收不回）；取消勾选则退回 Qt 网络
    if (m_useCurlCheck && m_useCurlCheck->isChecked())
        sendViaCurl();
    else
        sendViaQtNetwork();
}

void ChatPage::sendViaQtNetwork() {
    m_slowWarned = false;
    QJsonObject req;
    req["model"] = m_model;
    req["messages"] = buildMessages();
    req["tools"] = buildTools();
    req["tool_choice"] = "auto";

    // Key：输入框优先（临时覆盖），否则用板端保存的明文 Key
    const QString key = !m_apiKeyEdit->text().trimmed().isEmpty()
                            ? m_apiKeyEdit->text().trimmed() : m_aiKey;

    QNetworkRequest rq(apiEndpoint());
    rq.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    rq.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    // 某些网络（尤其国内经 NAT/运营商/中间设备）对 HTTP/2 响应回程不稳定：
    // 请求能到达 API（后台有 tokens 消耗）但响应传不回来，强制 HTTP/1.1 规避。
    rq.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    rq.setTransferTimeout(120000);   // 给足时间；实际由两段式 QTimer（30s+60s）控制取消
#endif
    m_currentReply = m_net->post(rq, QJsonDocument(req).toJson(QJsonDocument::Compact));
    m_reqTimer->start(30000);      // 第一段 30s：只提示“响应较慢”，不取消
}

// 用系统 curl.exe 发送（绕开 Qt HTTPS 收不回的问题）：请求体写临时文件，
// curl 读 @file，stdout 即响应 body，完成后清理临时文件
void ChatPage::sendViaCurl() {
    m_slowWarned = false;
    QJsonObject req;
    req["model"] = m_model;
    req["messages"] = buildMessages();
    req["tools"] = buildTools();
    req["tool_choice"] = "auto";

    const QString key = !m_apiKeyEdit->text().trimmed().isEmpty()
                            ? m_apiKeyEdit->text().trimmed() : m_aiKey;

    const QString curl = QStandardPaths::findExecutable(
#ifdef Q_OS_WIN
        QStringLiteral("curl.exe"));
#else
        QStringLiteral("curl"));
#endif
    if (curl.isEmpty()) {
        appendMessage("系统", "未找到 curl，请在顶部取消勾选“用系统 curl 发送”");
        setBusy(false);
        return;
    }

    if (m_proc) { delete m_proc; m_proc = nullptr; }   // busy 保护，不应有在途进程
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);
#ifdef Q_OS_WIN
    m_proc->setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
#endif

    const QString json = QString::fromUtf8(
        QJsonDocument(req).toJson(QJsonDocument::Compact));

    const QStringList args = {
        QStringLiteral("-sS"), QStringLiteral("-X"), QStringLiteral("POST"),
        apiEndpoint(),
        QStringLiteral("-H"), QStringLiteral("Content-Type: application/json"),
        QStringLiteral("-H"), QStringLiteral("Authorization: Bearer %1").arg(key),
        QStringLiteral("-d"), json,
        QStringLiteral("--max-time"), QStringLiteral("120")
    };

    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus status) {
        m_reqTimer->stop();
        const QByteArray out = m_proc ? m_proc->readAllStandardOutput() : QByteArray();
        const QByteArray err = m_proc ? m_proc->readAllStandardError() : QByteArray();
        if (status != QProcess::NormalExit || code != 0) {
            if (m_aborting) { m_aborting = false; setBusy(false); return; }
            appendMessage("系统", QStringLiteral("curl 请求失败（exit=%1）：%2")
                                     .arg(code)
                                     .arg(QString::fromUtf8(err).trimmed().right(200)));
            setBusy(false);
            return;
        }
        handleResponseBody(out);
    });

    m_proc->start(curl, args);
    m_reqTimer->start(30000);      // 两段式超时（30s 提示 + 60s 取消）
}

// system 消息 + 会话历史（不含刚追加的 user 消息；它已入历史）
QJsonArray ChatPage::buildMessages() const {
    QJsonArray arr;
    QString sys = m_systemPrompt.trimmed();
    if (sys.isEmpty())
        sys = QStringLiteral("你是这台表情包播放器上的 AI 助手，性格友好。");
    if (!m_anims.isEmpty()) {
        sys += QStringLiteral("\n\n可用表情包（板端 /gifs 目录，调用 play_emoji 时 name 必须与下列之一完全一致）：\n");
        sys += m_anims.join("、");
    }
    arr.append(QJsonObject{{"role", "system"}, {"content", sys}});
    for (const QJsonValue& mv : m_history)
        arr.append(mv.toObject());
    return arr;
}

// function_calling 工具定义
QJsonArray ChatPage::buildTools() const {
    QJsonObject nameProp;
    nameProp["type"] = "string";
    nameProp["description"] =
        "表情包名称（板端 /gifs/<名称> 的文件夹名，必须与系统提示中的可用表情包列表完全一致）";

    QJsonObject properties;
    properties["name"] = nameProp;

    QJsonObject params;
    params["type"] = "object";
    params["properties"] = properties;
    params["required"] = QJsonArray{QStringLiteral("name")};

    QJsonObject func;
    func["name"] = "play_emoji";
    func["description"] =
        "让表情包播放器立即播放指定的表情包动画。"
        "当用户要求播放/展示/调用某个表情包，或用户情绪/语境适合配一个表情包时调用。";
    func["parameters"] = params;

    QJsonObject tool;
    tool["type"] = "function";
    tool["function"] = func;

    return QJsonArray{tool};
}

// ---------------------------------------------------------------
// 响应处理
// ---------------------------------------------------------------
void ChatPage::onReplyFinished() {
    QNetworkReply* reply = qobject_cast<QNetworkReply*>(sender());
    if (!reply) return;
    reply->deleteLater();
    m_reqTimer->stop();
    if (reply == m_currentReply) m_currentReply = nullptr;

    const QByteArray body = reply->readAll();
    if (reply->error() != QNetworkReply::NoError) {
        if (m_aborting) {          // 清空/超时主动取消，不提示“请求失败”
            m_aborting = false;
            setBusy(false);
            return;
        }
        handleRequestError(reply->errorString(), body);
        return;
    }
    handleResponseBody(body);
}

// Qt / curl 共用：HTTP 层错误（网络失败等）
void ChatPage::handleRequestError(const QString& baseMsg, const QByteArray& body) {
    QString msg = baseMsg;
    QJsonParseError pe;
    const QJsonDocument ed = QJsonDocument::fromJson(body, &pe);
    if (pe.error == QJsonParseError::NoError && ed.isObject()) {
        const QJsonObject eo = ed.object().value("error").toObject();
        if (!eo.isEmpty()) {
            msg = eo.value("message").toString(msg);
            const QString code = eo.value("type").toString();
            if (!code.isEmpty()) msg = code + ": " + msg;
        }
    }
    appendMessage("系统", QStringLiteral("请求失败：%1").arg(msg));
    setBusy(false);
}

// Qt / curl 共用：解析 DeepSeek 响应 body
void ChatPage::handleResponseBody(const QByteArray& body) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        appendMessage("系统", "响应解析失败");
        setBusy(false);
        return;
    }
    const QJsonObject root = doc.object();
    // HTTP 200 但 API 返回错误（如 key 无效 401 也在 error 对象里）
    const QJsonObject errObj = root.value("error").toObject();
    if (!errObj.isEmpty()) {
        appendMessage("系统", QStringLiteral("API 错误：%1")
                                  .arg(errObj.value("message")
                                           .toString(QStringLiteral("未知错误"))));
        setBusy(false);
        return;
    }
    const QJsonArray choices = root.value("choices").toArray();
    if (choices.isEmpty()) {
        appendMessage("系统", "模型未返回任何内容");
        setBusy(false);
        return;
    }
    const QJsonObject message = choices.at(0).toObject().value("message").toObject();

    if (message.contains("tool_calls")) {
        processToolCalls(message);
    } else {
        QString content = message.value("content").toString().trimmed();
        if (content.isEmpty())   // deepseek-reasoner 可能只给 reasoning_content
            content = message.value("reasoning_content").toString().trimmed();
        if (content.isEmpty())
            content = QStringLiteral("（模型未给出文字回复）");

        appendMessage("AI", content);
        // 成功拿到最终回复：显示总耗时（从用户发送算起，含可能的工具调用轮次）
        m_view->append(QStringLiteral(
            "<div style='text-align:left;color:#95a5a6;font-size:12px;'>耗时 %1</div>")
            .arg(formatDuration(QDateTime::currentMSecsSinceEpoch() - m_reqStartMs)));
        m_history.append(QJsonObject{{"role", "assistant"}, {"content", content}});
        setBusy(false);
    }
}

// 执行 AI 要求的工具调用，再把结果喂回模型生成最终回复
void ChatPage::processToolCalls(const QJsonObject& message) {
    // assistant 消息（含 tool_calls）必须原样存回历史，模型才能继续
    m_history.append(message);

    const QJsonArray calls = message.value("tool_calls").toArray();
    for (const QJsonValue& cv : calls) {
        const QJsonObject call = cv.toObject();
        const QString id = call.value("id").toString();
        const QJsonObject fn = call.value("function").toObject();
        const QString fname = fn.value("name").toString();
        const QString argsJson = fn.value("arguments").toString();

        QString result;
        if (fname == "play_emoji") {
            QJsonParseError ae;
            const QJsonDocument ad = QJsonDocument::fromJson(argsJson.toUtf8(), &ae);
            const QString name = (ae.error == QJsonParseError::NoError && ad.isObject())
                                     ? ad.object().value("name").toString() : QString();
            if (name.isEmpty()) {
                result = "工具参数缺少 name";
                appendMessage("⚠️ 工具", QStringLiteral("play_emoji 参数无效：%1").arg(argsJson));
            } else if (!m_client->isConnected()) {
                result = "板子未连接，无法播放表情包: " + name;
                appendMessage("⚠️ 工具", QStringLiteral("play_emoji(%1) — 板子未连接").arg(name));
            } else {
                m_lastPlayAnim = name;
                m_client->playAnimation(name);
                result = "已发送播放指令给板子: " + name;
                appendMessage("🎬 工具", QStringLiteral("play_emoji(%1) — 已发送到板子").arg(name));
            }
        } else {
            result = "未知工具: " + fname;
            appendMessage("⚠️ 工具", QStringLiteral("未知工具 %1").arg(fname));
        }

        m_history.append(QJsonObject{
            {"role", "tool"}, {"tool_call_id", id}, {"content", result}});
    }

    // 防无限连环调用：单条消息最多连续 3 轮工具
    if (++m_toolRound >= 3) {
        appendMessage("系统", "工具调用轮次过多，已停止");
        setBusy(false);
        return;
    }
    sendChatRequest();   // 带工具结果再来一轮，让 AI 生成最终文字回复
}

// ---------------------------------------------------------------
// UI 辅助
// ---------------------------------------------------------------
void ChatPage::appendMessage(const QString& who, const QString& text) {
    QString esc = text.toHtmlEscaped();
    esc.replace('\n', "<br>");

    QString color, bg, align;
    if (who == "我")      { color = "#2c3e50"; bg = "#eaf0f6"; align = "right"; }
    else if (who == "AI") { color = "#1a7f37"; bg = "#e6f4ea"; align = "left"; }
    else if (who == "系统"){ color = "#c0392b"; bg = "#fdf0ef"; align = "left"; }
    else                  { color = "#7f8c8d"; bg = "#f4f6f7"; align = "left"; }

    m_view->append(QStringLiteral(
        "<div style='text-align:%3;margin:5px 0;'>"
        "<span style='background:%2;color:%1;padding:6px 10px;border-radius:8px;"
        "display:inline-block;max-width:88%%;'>"
        "<b>%4</b><br>%5</span></div>")
        .arg(color, bg, align, who.toHtmlEscaped(), esc));
}

void ChatPage::setBusy(bool busy) {
    m_busy = busy;
    m_sendBtn->setEnabled(!busy && !m_input->text().trimmed().isEmpty());
    // 输入框始终可用：请求中也能打字；清空/超时可随时恢复
    if (busy)
        appendMessage("系统", "AI 思考中...");
    else
        m_view->append(QString());
}

// 耗时显示：<60s 显示“X.X 秒”，否则“X 分 Y 秒”
QString ChatPage::formatDuration(qint64 ms) const {
    if (ms <= 0) return QStringLiteral("0 秒");
    const qint64 sec = ms / 1000;
    if (sec < 60)
        return QStringLiteral("%1 秒").arg(ms / 1000.0, 0, 'f', 1);
    return QStringLiteral("%1 分 %2 秒").arg(sec / 60).arg(sec % 60);
}

// 两段式超时：第一段 30s 只提示不取消（DeepSeek 高峰期/慢网络可能超 30s）；
// 第二段再等 60s（共 90s）才真正 abort 并恢复界面
void ChatPage::onRequestTimeout() {
    const bool hasReply = m_currentReply != nullptr;
    const bool hasProc  = m_proc && m_proc->state() != QProcess::NotRunning;
    if (!hasReply && !hasProc) return;
    if (!m_slowWarned) {
        m_slowWarned = true;
        m_reqTimer->start(60000);
        appendMessage("系统", "响应较慢，仍在等待（已等 30 秒，最多再等 60 秒）...");
        return;
    }
    // 第二段超时：取消前记录已收到多少数据，便于判断“响应在传输中被中断”
    const qint64 got = m_currentReply ? m_currentReply->bytesAvailable() : 0;
    m_aborting = true;
    if (m_currentReply) m_currentReply->abort();   // 触发 finished → onReplyFinished
    if (hasProc) m_proc->kill();                   // 触发 finished → curl lambda
    const QString msg = got > 0
        ? QStringLiteral("请求超时（90 秒，已收到部分数据 %1 字节后中断）。响应被切断，多因网络中间设备/HTTP2；已强制 HTTP1.1，请重试")
              .arg(got)
        : QStringLiteral("请求超时（90 秒内未收到任何数据）。请检查网络或 API Key 后重试。");
    appendMessage("系统", msg);
}

void ChatPage::onToggleKeyVisible() {
    m_apiKeyEdit->setEchoMode(m_showKeyCheck->isChecked()
                                  ? QLineEdit::Normal : QLineEdit::Password);
}

QString ChatPage::apiEndpoint() const {
    QString base = m_baseUrl.trimmed();
    while (base.endsWith('/')) base.chop(1);
    return base + "/chat/completions";
}
