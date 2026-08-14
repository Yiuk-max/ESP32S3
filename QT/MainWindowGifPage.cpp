
// MainWindowGifPage.cpp — 表情包管理页：列表 / 预览 / 上传 / 删除 / 重命名
#include "MainWindow.h"

#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QLabel>
#include <QProgressBar>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPixmap>
#include <QDir>
#include <QFileInfo>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// ---------------------------------------------------------------
// 第三个页面：表情包管理（列表 + 预览 + 上传 + 删除）
// ---------------------------------------------------------------
QWidget* MainWindow::buildGifPage() {
    QWidget* page = new QWidget(this);
    QHBoxLayout* h = new QHBoxLayout(page);

    // ---- 左：动画列表 + 操作按钮 ----
    QWidget* left = new QWidget(page);
    QVBoxLayout* lv = new QVBoxLayout(left);
    lv->addWidget(new QLabel("表情包", left));
    m_animList = new QListWidget(left);
    lv->addWidget(m_animList, 1);

    QHBoxLayout* btns = new QHBoxLayout;
    m_refreshBtn = new QPushButton("刷新", left);
    m_playBtn    = new QPushButton("播放", left);
    m_uploadBtn  = new QPushButton("上传 GIF", left);
    m_renameBtn  = new QPushButton("重命名", left);
    m_deleteBtn  = new QPushButton("删除", left);
    m_refreshBtn->setEnabled(false);
    m_playBtn->setEnabled(false);
    m_uploadBtn->setEnabled(false);
    m_renameBtn->setEnabled(false);
    m_deleteBtn->setEnabled(false);
    btns->addWidget(m_refreshBtn);
    btns->addWidget(m_playBtn);
    btns->addWidget(m_uploadBtn);
    btns->addWidget(m_renameBtn);
    btns->addWidget(m_deleteBtn);
    lv->addLayout(btns);

    // ---- 右：预览 + 进度 ----
    QWidget* right = new QWidget(page);
    QVBoxLayout* rv = new QVBoxLayout(right);
    rv->addWidget(new QLabel("预览:", right));
    m_previewLabel = new QLabel("连接板子后点选动画查看预览", right);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setMinimumSize(180, 180);
    m_previewLabel->setFrameShape(QFrame::StyledPanel);
    rv->addWidget(m_previewLabel, 1);

    rv->addSpacing(6);
    m_uploadBar = new QProgressBar(right);
    m_uploadBar->setRange(0, 100);
    m_uploadBar->setValue(0);
    rv->addWidget(m_uploadBar);

    m_animStatus = new QLabel("未连接", right);
    m_animStatus->setWordWrap(true);
    rv->addWidget(m_animStatus);

    h->addWidget(left, 1);
    h->addWidget(right, 1);
    return page;
}

// ---------------------------------------------------------------
// 表情包管理页槽
// ---------------------------------------------------------------
void MainWindow::onAnimListReceived(const QStringList& anims) {
    m_animList->clear();
    m_animList->addItems(anims);
    m_animStatus->setText(QStringLiteral("共 %1 个动画").arg(anims.size()));
    if (!m_pendingSelect.isEmpty()) {
        const int row = anims.indexOf(m_pendingSelect);
        if (row >= 0) {
            m_animList->setCurrentRow(row);
            onAnimSelected(row);
        }
        m_pendingSelect.clear();
    }
}

void MainWindow::onAnimSelected(int row) {
    QListWidgetItem* it = m_animList->item(row);
    if (!it) return;
    m_previewAnim = it->text();
    m_previewFallback = false;
    m_previewLabel->setText("加载预览...");
    m_client->fetchFile(QStringLiteral("/gifs/%1/frames/0000.png").arg(m_previewAnim));
}

void MainWindow::onRefreshAnims() {
    m_client->requestAnimList();
}

// 播放选中动画：板端临时播放 10s 后自动切回原模式（与 AI play_anim 同一逻辑）
void MainWindow::onPlayAnim() {
    if (!m_client->isConnected()) {
        m_animStatus->setText("未连接：先连接板子再播放");
        return;
    }
    QListWidgetItem* it = m_animList->currentItem();
    if (!it) {
        m_animStatus->setText("请先在列表中选择要播放的动画");
        return;
    }
    m_client->playAnimation(it->text());
}

void MainWindow::onDeleteAnim() {
    QListWidgetItem* it = m_animList->currentItem();
    if (!it) {
        m_animStatus->setText("请先在列表中选择要删除的动画");
        return;
    }
    const QString name = it->text();
    const auto ret = QMessageBox::question(this, "删除动画",
                                           QStringLiteral("确定删除 /gifs/%1 吗？").arg(name));
    if (ret != QMessageBox::Yes) return;
    m_client->deleteAnimation(name);
    m_animStatus->setText(QStringLiteral("正在删除 %1 ...").arg(name));
}

void MainWindow::onRenameAnim() {
    QListWidgetItem* it = m_animList->currentItem();
    if (!it) {
        m_animStatus->setText("请先在列表中选择要重命名的动画");
        return;
    }
    const QString oldName = it->text();
    const QString rawName = QInputDialog::getText(this, "重命名动画",
                                                  QStringLiteral("板端文件夹名（/gifs/<名称>），当前：%1")
                                                      .arg(oldName),
                                                  QLineEdit::Normal, oldName);
    if (rawName.isEmpty() || rawName == oldName) return;
    // 与板端校验一致：允许中文等 UTF-8 名称和空格，
    // 只去掉路径分隔符 / FAT 非法字符 / 控制字符
    QString name;
    for (const QChar& c : rawName) {
        const ushort u = c.unicode();
        if (u < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            continue;
        name += c;
    }
    if (name.trimmed().isEmpty()) {
        m_animStatus->setText("名称不合法（不能为空/仅空白）");
        return;
    }
    m_pendingSelect = name;                    // 刷新列表后自动选中新名称
    m_animStatus->setText(QStringLiteral("正在重命名 %1 → %2 ...").arg(oldName, name));
    m_client->renameAnimation(oldName, name);
}

void MainWindow::onUploadAnim() {
    if (!m_client->isConnected()) {
        m_animStatus->setText("未连接：先连接板子再上传");
        return;
    }
    const QString gif = QFileDialog::getOpenFileName(this, "选择原始 GIF", QString(),
                                                     "GIF 动画 (*.gif);;所有文件 (*.*)");
    if (gif.isEmpty()) return;

    // 默认名字 = GIF 文件名，只保留安全字符，避免 SD 路径出问题
    QString safe;
    for (const QChar& c : QFileInfo(gif).completeBaseName()) {
        if (c.isLetterOrNumber() || c == '_' || c == '-') safe += c;
    }
    if (safe.isEmpty()) safe = QStringLiteral("anim");
    const QString rawName = QInputDialog::getText(this, "动画名称",
                                                  "板端文件夹名（/gifs/<名称>）：",
                                                  QLineEdit::Normal, safe);
    if (rawName.isEmpty()) return;
    // 用户可能输入了空格/引号等，统一过滤成安全字符，避免 SD 路径和 JSON 出问题
    QString name;
    for (const QChar& c : rawName) {
        if (c.isLetterOrNumber() || c == '_' || c == '-') name += c;
    }
    if (name.isEmpty()) name = QStringLiteral("anim");

    const QString outDir = toolsDir() + "/output/" + name;
    QDir(outDir).removeRecursively();          // 清掉旧输出，避免混入旧帧

    m_uploadNamePending = name;
    m_pendingSelect = name;
    m_animStatus->setText("正在调用 run.bat 处理 GIF...（需已安装 Python + Pillow + numpy）");

    if (m_proc) {
        if (m_proc->state() != QProcess::NotRunning) m_proc->kill();
        delete m_proc;
    }
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);
#ifdef Q_OS_WIN
    // 隐藏 run.bat 的控制台黑窗（GUI 程序启动 .bat 默认会弹 cmd 窗口）
    m_proc->setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
#endif
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &MainWindow::onProcessFinished);
    m_proc->start(toolsDir() + "/run.bat", QStringList() << gif << outDir);
}

void MainWindow::onProcessFinished(int exitCode, QProcess::ExitStatus status) {
    const QByteArray out = m_proc ? m_proc->readAllStandardOutput() : QByteArray();
    const QByteArray err = m_proc ? m_proc->readAllStandardError() : QByteArray();
    const QString text = QString::fromLocal8Bit(out + err).trimmed();

    if (exitCode == 0 && status == QProcess::NormalExit) {
        const QString outDir = toolsDir() + "/output/" + m_uploadNamePending;
        if (QFileInfo::exists(outDir + "/manifest.txt")) {
            m_animStatus->setText("处理完成，正在上传到板子...");
            m_client->uploadAnimation(m_uploadNamePending, outDir);
        } else {
            m_animStatus->setText(QStringLiteral("处理失败：未生成 manifest.txt\n%1")
                                      .arg(text.right(300)));
        }
    } else {
        m_animStatus->setText(QStringLiteral("处理失败（exit=%1）\n%2")
                                  .arg(exitCode).arg(text.right(300)));
    }
}

void MainWindow::onUploadProgress(int done, int total) {
    m_uploadBar->setRange(0, qMax(1, total));
    m_uploadBar->setValue(done);
    m_animStatus->setText(QStringLiteral("上传中 %1 / %2 ...").arg(done).arg(total));
}

void MainWindow::onUploadFinished(const QString& name, bool ok, const QString& msg) {
    m_uploadBar->setValue(0);
    if (ok) {
        m_animStatus->setText(QStringLiteral("✓ %1 已上传到板子").arg(name));
        m_client->requestAnimList();        // 刷新列表（会自动选中刚上传的）
    } else {
        m_animStatus->setText(QStringLiteral("✗ %1 上传失败：%2").arg(name, msg));
    }
}

void MainWindow::onFileReceived(const QString& path, const QByteArray& data) {
    Q_UNUSED(path)
    QPixmap pm;
    if (!pm.loadFromData(data, "PNG")) {
        m_previewLabel->setText("无法解析 PNG 预览");
        return;
    }
    m_previewLabel->setPixmap(pm.scaled(m_previewLabel->size(),
                                        Qt::KeepAspectRatio, Qt::SmoothTransformation));
}
