// ChatPage.cpp — AI 对话页实现
#include "ChatPage.h"

#include "TelemetryClient.h"

#include <QPushButton>
#include <QTextBrowser>
#include <QTextEdit>
#include <QTextDocument>
#include <QTextCursor>
#include <QTextCharFormat>
#include <QScrollBar>
#include <QtMath>
#include <QFrame>
#include <QLabel>
#include <QToolButton>
#include <QMenu>
#include <QAction>
#include <QActionGroup>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QSslError>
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
    m_net->setProxy(QNetworkProxy::NoProxy);   // 默认直连（可在页面上切“使用系统代理”)
    // 注意：不再用 manager 的 finished 统一分发，改为每个 QNetworkReply 单独 connect
    // （这样 readyRead 提前完成时可安全 disconnect，避免依赖 abort→finished 的时序）

    // 单次请求超时兜底：网络卡住时也能恢复界面（防止“思考中”卡死）
    m_reqTimer = new QTimer(this);
    m_reqTimer->setSingleShot(true);
    connect(m_reqTimer, &QTimer::timeout, this, &ChatPage::onRequestTimeout);

    QVBoxLayout* v = new QVBoxLayout(this);
    v->setContentsMargins(14, 10, 14, 14);
    v->setSpacing(8);

    // ---- 顶部：模型选择 + 更多设置 + 清空（常用项留在主栏，不常用项收进“更多”） ----
    QFrame* header = new QFrame(this);
    header->setObjectName("chatHeader");
    QHBoxLayout* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(10, 6, 10, 6);
    headerLayout->setSpacing(8);

    QLabel* modelLabel = new QLabel("模型", header);
    modelLabel->setObjectName("connectionLabel");
    headerLayout->addWidget(modelLabel);
    m_modelLabel = new QLabel(QStringLiteral("deepseek"), header);
    m_modelLabel->setObjectName("chatModelValue");
    headerLayout->addWidget(m_modelLabel);

    // AI 思考状态指示：位于模型名右侧，请求在途时显示“●●● 正在思考”并带动画
    m_thinkingLabel = new QLabel(header);
    m_thinkingLabel->setObjectName("thinkingLabel");
    m_thinkingLabel->hide();
    headerLayout->addWidget(m_thinkingLabel);
    m_thinkTimer = new QTimer(this);
    m_thinkTimer->setInterval(400);
    connect(m_thinkTimer, &QTimer::timeout, this, [this]() {
        static const QStringList frames = {
            QStringLiteral("●●● 正在思考"),
            QStringLiteral("●●○ 正在思考"),
            QStringLiteral("●○○ 正在思考"),
            QStringLiteral("○○○ 正在思考")
        };
        m_thinkingLabel->setText(frames[m_thinkFrame % frames.size()]);
        ++m_thinkFrame;
    });

    headerLayout->addStretch(1);

    // 更多设置：把不常用的网络选项收进下拉，避免主栏太挤
    m_moreBtn = new QToolButton(header);
    m_moreBtn->setObjectName("chatMoreBtn");
    m_moreBtn->setText("⚙ 更多");
    m_moreBtn->setToolTip("更多设置");
    m_moreBtn->setPopupMode(QToolButton::InstantPopup);
    m_moreBtn->setCursor(Qt::PointingHandCursor);
    QMenu* moreMenu = new QMenu(m_moreBtn);
    moreMenu->setObjectName("chatMoreMenu");
    m_proxyAction = moreMenu->addAction("使用系统代理");
    m_proxyAction->setCheckable(true);
    m_proxyAction->setToolTip("某些网络环境（代理/VPN/TUN）下直连能发但响应收不回，切换后可能就通了");
    connect(m_proxyAction, &QAction::toggled, this, [this](bool on) {
        m_net->setProxy(on ? QNetworkProxy() : QNetworkProxy::NoProxy);
        appendMessage("系统", on ? "已切换为系统代理模式" : "已切换为直连模式");
    });
    m_useCurlAction = moreMenu->addAction("用系统 curl 发送");
    m_useCurlAction->setCheckable(true);
    m_useCurlAction->setToolTip("默认 Qt 原生网络（gzip/HTTP2 问题已修复）；仍异常时可勾选改用系统 curl 兜底");
    moreMenu->addSeparator();
    m_sslGroup = new QActionGroup(this);
    const auto addSslAction = [this, moreMenu](const QString& label, int mode, bool checked) {
        QAction* a = moreMenu->addAction(label);
        a->setCheckable(true);
        a->setData(mode);
        a->setChecked(checked);
        m_sslGroup->addAction(a);
    };
    addSslAction("TLS：Qt 原生（Schannel）", 0, true);
    addSslAction("TLS：关闭证书校验（诊断）", 1, false);
    addSslAction("TLS：OpenSSL 后端", 2, false);
    m_moreBtn->setMenu(moreMenu);
    headerLayout->addWidget(m_moreBtn);

    m_clearBtn = new QPushButton("清空", header);
    m_clearBtn->setObjectName("clearChatBtn");
    m_clearBtn->setCursor(Qt::PointingHandCursor);
    headerLayout->addWidget(m_clearBtn);
    v->addWidget(header);

    // ---- 中间：无边框、留白充足的阅读区 ----
    QWidget* chatArea = new QWidget(this);
    chatArea->setObjectName("chatArea");
    QVBoxLayout* chatLay = new QVBoxLayout(chatArea);
    chatLay->setContentsMargins(4, 2, 4, 2);
    chatLay->setSpacing(0);

    m_view = new QTextBrowser(chatArea);
    m_view->setObjectName("chatView");
    m_view->setOpenExternalLinks(true);
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->document()->setDocumentMargin(8);   // 气泡与圆角边框留白，避免贴边
    chatLay->addWidget(m_view, 1);
    v->addWidget(chatArea, 1);

    // ---- 底部：web 聊天风格输入框（圆角容器 + 内置发送按钮） ----
    QFrame* inputBox = new QFrame(this);
    inputBox->setObjectName("chatInputBox");
    QHBoxLayout* ib = new QHBoxLayout(inputBox);
    ib->setContentsMargins(16, 7, 7, 7);
    ib->setSpacing(6);

    m_input = new QTextEdit(inputBox);
    m_input->setObjectName("chatInput");
    m_input->setPlaceholderText("给 AI 发送消息…");
    m_input->setAcceptRichText(false);
    m_input->setFrameShape(QFrame::NoFrame);
    m_input->setFixedHeight(44);
    m_input->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    // placeholder 颜色对比度：暗色背景上默认占位文字太浅，单独抬高
    {
        QPalette pal = m_input->palette();
        pal.setColor(QPalette::PlaceholderText, QColor(0x8f, 0x8f, 0x99));
        m_input->setPalette(pal);
    }
    ib->addWidget(m_input, 1);

    m_sendBtn = new QPushButton(inputBox);
    m_sendBtn->setObjectName("chatSendBtn");
    m_sendBtn->setText(QStringLiteral("Enter"));
    m_sendBtn->setFixedSize(84, 38);
    m_sendBtn->setEnabled(false);
    m_sendBtn->setCursor(Qt::PointingHandCursor);
    ib->addWidget(m_sendBtn, 0, Qt::AlignBottom);
    v->addWidget(inputBox);

    // 层次配色：标题栏最深 → 消息区中等 → 输入框最浅；整体用纵向渐变拉开层级。
    setStyleSheet(QStringLiteral(R"(
        * { font-family: "Microsoft YaHei UI", "Microsoft YaHei", "Segoe UI", "PingFang SC", sans-serif; }
        ChatPage {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                                        stop:0 #202024, stop:0.5 #1b1b1f, stop:1 #151518);
        }
        QFrame#chatHeader {
            background:#232328;
            border: 1px solid #34343b; border-radius: 10px;
        }
        QLabel#connectionLabel { color:#8a8a93; font-size:12px; }
        QLabel#chatModelValue {
            color:#e4e4e7; font-size:13px; font-weight:600;
            background:#26262c; border:1px solid #3f3f48;
            border-radius:8px; padding:5px 12px;
        }
        QLabel#thinkingLabel {
            color:#f5b64c; font-size:13px; font-weight:600;
            background:#2a2418; border:1px solid #5a4a22;
            border-radius:8px; padding:5px 12px;
        }
        QToolButton#chatMoreBtn {
            color:#c4c4cc; background:#26262c; border:1px solid #3f3f48;
            border-radius:8px; padding:5px 10px; font-size:13px;
        }
        QToolButton#chatMoreBtn:hover { background:#303038; color:#f4f4f5; }
        QToolButton#chatMoreBtn::menu-indicator { image:none; width:0; }
        QMenu#chatMoreMenu {
            background:#1e1e23; color:#e4e4e7; border:1px solid #3a3a42;
            border-radius:8px; padding:4px;
        }
        QMenu#chatMoreMenu::item { padding:6px 20px 6px 28px; border-radius:5px; }
        QMenu#chatMoreMenu::item:selected { background:#2d5aa0; color:#ffffff; }
        QMenu#chatMoreMenu::indicator { width:14px; height:14px; }
        QPushButton#clearChatBtn {
            color:#a1a1aa; background:transparent; border:1px solid #3a3a42;
            border-radius:8px; padding:5px 12px; font-size:13px;
        }
        QPushButton#clearChatBtn:hover { color:#fca5a5; border-color:#6b3a3a; background:#2a2023; }
        QTextBrowser#chatView {
            background:#1e1e23;
            color:#e4e4e7; font-size:14px; selection-background-color:#365a91;
            border:1px solid #2c2c31; border-radius:10px;
        }
        QScrollBar:vertical { background:transparent; width:10px; margin:4px 0; }
        QScrollBar::handle:vertical { background:#3f3f46; min-height:26px; border-radius:5px; }
        QScrollBar::handle:vertical:hover { background:#52525b; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
        QFrame#chatInputBox {
            background:#28282e;
            border:1px solid #3a3a42; border-radius:18px;
        }
        QTextEdit#chatInput {
            background:transparent; border:none;
            color:#f4f4f5; font-size:14px; padding:6px 4px;
            selection-background-color:#365a91;
        }
        QPushButton#chatSendBtn {
            background:#3b82f6;
            color:#ffffff; font-size:14px; font-weight:600;
            border:none; border-radius:10px; padding:0 14px;
        }
        QPushButton#chatSendBtn:hover:enabled { background:#4b82dc; }
        QPushButton#chatSendBtn:pressed:enabled{ background:#2e61b4; }
        QPushButton#chatSendBtn:disabled { background:#3f3f46; color:#8a8a93; }
    )"));

    // 输入框自动增高（web 聊天习惯）：多行时随内容长高，封顶 ~5 行
    connect(m_input, &QTextEdit::textChanged, this, [this]() {
        QTimer::singleShot(0, this, [this]() {
            const int h = qBound(44, qCeil(m_input->document()->size().height()) + 16, 112);
            m_input->setFixedHeight(h);
        });
    });

    connect(m_sendBtn, &QPushButton::clicked, this, &ChatPage::onSendClicked);
    connect(m_input, &QTextEdit::textChanged, this, [this]() {
        m_sendBtn->setEnabled(!m_input->toPlainText().trimmed().isEmpty() && !m_busy);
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
        setBusy(false);
        appendMessage("系统", "对话已清空");
    });

    // Enter 发送 / Shift+Enter 换行
    m_input->installEventFilter(this);
}

// ---------------------------------------------------------------
// 外部配置注入
// ---------------------------------------------------------------
void ChatPage::applyAiConfig(const QString& baseUrl, const QString& model,
                             const QString& systemPrompt, bool enabled, const QString& apiKey) {
    if (!baseUrl.trimmed().isEmpty()) m_baseUrl = baseUrl.trimmed();
    // 模型固定为 deepseek（请求内部用 deepseek-chat），忽略板端 model 参数
    Q_UNUSED(model);
    m_systemPrompt = systemPrompt;
    m_enabled = enabled;
    m_aiKey = apiKey;              // 板端明文 Key，仅存内存用于发请求
}

void ChatPage::setAvailableAnims(const QStringList& anims) {
    m_anims = anims;
}

void ChatPage::onBoardAnimList(const QStringList& anims) {
    setAvailableAnims(anims);
}

void ChatPage::notifyPlayAnimResult(bool ok) {
    // 播放成功属内部工具执行结果，不再在聊天区展示；仅失败时提示（红色）
    if (!ok)
        appendMessage("⚠️ 板子", QStringLiteral("播放失败：板端没有“%1”这个动画").arg(m_lastPlayAnim));
}

// ---------------------------------------------------------------
// 发送
// ---------------------------------------------------------------
void ChatPage::onSendClicked() {
    if (m_busy) return;
    const QString text = m_input->toPlainText().trimmed();
    if (text.isEmpty()) return;

    if (!m_client->isConnected()) {
        showToast("未连接", true);   // 红色 toast，弹在主窗口右上角
        return;
    }
    if (m_aiKey.trimmed().isEmpty()) {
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
    // 默认 Qt 原生网络；“更多设置”里勾选“用系统 curl 发送”才走 curl 兜底
    if (m_useCurlAction && m_useCurlAction->isChecked())
        sendViaCurl();
    else
        sendViaQtNetwork();
}

void ChatPage::sendViaQtNetwork() {
    m_slowWarned = false;
    m_earlyDone = false;
    m_earlyBody.clear();
    QJsonObject req;
    req["model"] = m_model;
    req["messages"] = buildMessages();
    req["tools"] = buildTools();
    req["tool_choice"] = "auto";

    // Key：只使用板端「AI 设置」页保存的明文 Key（无临时覆盖输入框）
    const QString key = m_aiKey;

    // TLS 模式（“更多设置”里选择）：0=Qt 原生(Schannel)  1=关闭证书校验(诊断)  2=OpenSSL 后端
    const int sslMode = (m_sslGroup && m_sslGroup->checkedAction())
                            ? m_sslGroup->checkedAction()->data().toInt() : 0;
    if (sslMode == 2) {
        static bool applied = false;
        if (!applied) {
            const QStringList backends = QSslSocket::availableBackends();
            appendMessage("系统", QStringLiteral("可用 TLS 后端：%1").arg(backends.join(", ")));
            if (backends.contains("openssl"))
                QSslSocket::setActiveBackend("openssl");
            else
                appendMessage("系统", "未找到 OpenSSL 后端，无法切换（需将 libssl-3-x64.dll / libcrypto-3-x64.dll 放到 exe 旁）");
            applied = true;
        }
    }

    QNetworkRequest rq(apiEndpoint());
    rq.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    rq.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    if (sslMode == 1) {   // 诊断：跳过证书验证（含吊销检查），仅用于定位问题
        QSslConfiguration cfg = rq.sslConfiguration();
        cfg.setPeerVerifyMode(QSslSocket::VerifyNone);
        cfg.setOcspStaplingEnabled(false);
        rq.setSslConfiguration(cfg);
    }
    // 关键修复（已实测）：Qt 默认会发 Accept-Encoding: gzip，本网络环境下中间设备会把
    // gzip 响应/Content-Length 改坏，Qt 解压永远等不满而超时（curl 默认不带此头所以秒回）。
    // 强制 identity（不压缩），Qt 原生网络即恢复正常。
    rq.setRawHeader("Accept-Encoding", "identity");
    // 某些网络（尤其国内经 NAT/运营商/中间设备）对 HTTP/2 响应回程不稳定：
    // 请求能到达 API（后台有 tokens 消耗）但响应传不回来，强制 HTTP/1.1 规避。
    rq.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    rq.setTransferTimeout(120000);   // 给足时间；实际由两段式 QTimer（30s+60s）控制取消
#endif
    m_currentReply = m_net->post(rq, QJsonDocument(req).toJson(QJsonDocument::Compact));
    connect(m_currentReply, &QNetworkReply::finished, this, &ChatPage::onReplyFinished);
    connect(m_currentReply, &QNetworkReply::readyRead, this, [this]() {
        if (!m_currentReply) return;
        // 容错：chunked 响应可能被中间设备吞掉结束标志（0\r\n\r\n），Qt 会一直等 finished。
        // 只要已收到的数据本身就是完整 JSON（结尾闭合），响应即已完整，提前完成。
        const qint64 avail = m_currentReply->bytesAvailable();
        const QByteArray all = m_currentReply->peek(avail);
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(all, &pe);
        if (pe.error == QJsonParseError::NoError && doc.isObject()) {
            QNetworkReply* done = m_currentReply;
            m_earlyBody = done->readAll();
            m_earlyDone = true;
            // 不再依赖 abort→finished 的时序：先断开 finished，再 abort 释放底层连接，直接手动完成
            disconnect(done, &QNetworkReply::finished, this, &ChatPage::onReplyFinished);
            done->abort();
            finishReply(done, m_earlyBody);
        }
    });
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

    // Key：只使用板端「AI 设置」页保存的明文 Key
    const QString key = m_aiKey;

    const QString curl = QStandardPaths::findExecutable(
#ifdef Q_OS_WIN
        QStringLiteral("curl.exe"));
#else
        QStringLiteral("curl"));
#endif
    if (curl.isEmpty()) {
        appendMessage("系统", "未找到 curl，请在「更多设置」里取消勾选“用系统 curl 发送”");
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
    QByteArray body = reply->readAll();
    // 容错：JSON 已闭合完整但 chunked 终止符被吞掉导致 abort，按成功处理
    if (m_earlyDone) {
        m_earlyDone = false;
        finishReply(reply, m_earlyBody.isEmpty() ? body : m_earlyBody);
        return;
    }
    if (reply->error() != QNetworkReply::NoError) {
        if (m_aborting) {          // 清空/超时主动取消，不提示“请求失败”
            m_aborting = false;
            setBusy(false);
            reply->deleteLater();
            return;
        }
        handleRequestError(reply->errorString(), body);
        reply->deleteLater();
        return;
    }
    finishReply(reply, body);
}

// Qt / curl 共用：收尾——停超时表、复位在途指针、处理 body、删除 reply
void ChatPage::finishReply(QNetworkReply* reply, const QByteArray& body) {
    if (reply == m_currentReply) m_currentReply = nullptr;
    m_reqTimer->stop();
    handleResponseBody(body);
    reply->deleteLater();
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
        appendRichText(QStringLiteral(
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
                // 内部工具调用（成功）不再写入聊天区展示给用户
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

    // 气泡化：用户消息右对齐（蓝）、AI 消息左对齐（灰），圆角 + 底部小尾巴方向区分；
    // 系统/工具提示用居中小条；消息间上下 margin 拉开呼吸感。
    QString html;
    if (who == "我") {
        html = QStringLiteral(
            "<table width='100%%' cellspacing='0' cellpadding='0' style='margin:20px 0 26px 0;'><tr>"
            "<td align='right'><span style='background:#2563eb;color:#ffffff;padding:12px 15px;"
            "border-radius:18px 18px 6px 18px;display:inline-block;line-height:1.7;max-width:78%%;"
            "font-size:14px;'>%1</span></td>"
            "</tr></table>").arg(esc);
    } else if (who == "AI") {
        html = QStringLiteral(
            "<table width='100%%' cellspacing='0' cellpadding='0' style='margin:20px 0 26px 0;'><tr>"
            "<td valign='top'><span style='background:#2a2a30;color:#ececef;padding:12px 15px;"
            "border-radius:18px 18px 18px 6px;display:inline-block;line-height:1.8;max-width:82%%;"
            "font-size:14px;border:1px solid #36363d;'>%1</span></td>"
            "</tr></table>").arg(esc);
    } else {
        const bool isError = who == "系统" || who.startsWith("⚠");
        const QString color = isError ? "#fca5a5" : "#a1a1aa";
        const QString bg = isError ? "#3a2024" : "#27272a";
        html = QStringLiteral(
            "<div style='margin:22px 0 26px 0;color:%1;background:%2;border:1px solid #3a3a40;border-radius:10px;"
            "padding:9px 12px;line-height:1.65;font-size:12px;'>"
            "<b>%3</b><span style='margin-left:6px;'>%4</span></div>")
            .arg(color, bg, who.toHtmlEscaped(), esc);
    }
    appendRichText(html);
    m_view->verticalScrollBar()->setValue(m_view->verticalScrollBar()->maximum());
}

void ChatPage::setBusy(bool busy) {
    m_busy = busy;
    m_sendBtn->setEnabled(!busy && !m_input->toPlainText().trimmed().isEmpty());
    // 输入框始终可用：请求中也能打字；清空/超时可随时恢复
    if (busy) {
        // 思考状态在顶部（模型名右侧）展示，不写入聊天区
        m_thinkFrame = 0;
        m_thinkingLabel->setText(QStringLiteral("●●● 正在思考"));
        m_thinkingLabel->show();
        m_thinkTimer->start();
    } else {
        m_thinkTimer->stop();
        m_thinkingLabel->hide();
    }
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

// Enter 发送 / Shift+Enter 换行（web 聊天框行为）
bool ChatPage::eventFilter(QObject* obj, QEvent* ev) {
    if (obj == m_input && ev->type() == QEvent::KeyPress) {
        QKeyEvent* ke = static_cast<QKeyEvent*>(ev);
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (ke->modifiers() & Qt::ShiftModifier) {
                ke->accept();
                m_input->insertPlainText(QStringLiteral("\n"));
                return true;
            }
            onSendClicked();
            return true;   // 空文本/请求中由 onSendClicked 内部拦截
        }
    }
    return QWidget::eventFilter(obj, ev);
}

// 以默认字符格式向消息区追加 HTML：先复位文档末尾格式，
// 避免上一条（尤其红色系统提示）的样式残留导致耗时行/空行被标红
void ChatPage::appendRichText(const QString& html) {
    QTextCursor cur(m_view->document());
    cur.movePosition(QTextCursor::End);
    cur.setCharFormat(QTextCharFormat());
    m_view->setTextCursor(cur);
    m_view->append(html);
}

// toast 弹窗统一由主窗口（MainWindow）显示，确保出现在“程序最右上角”
void ChatPage::showToast(const QString& text, bool error) {
    emit toastRequested(text, error);
}

QString ChatPage::apiEndpoint() const {
    QString base = m_baseUrl.trimmed();
    while (base.endsWith('/')) base.chop(1);
    return base + "/chat/completions";
}
