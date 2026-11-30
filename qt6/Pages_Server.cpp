#include "Pages_Server.h"
#include "RemoteClient.h"
#include "ServerProbe.h"
#include "SshRunner.h"
#include "Bridge.h"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>

// ---------------------------------------------------------------- 构造

ServerPage::ServerPage(QWidget* parent) : BasePage(parent) {
    m_remote = new RemoteClient(this);
    m_ssh = new SshRunner(this);
    m_probe = new ServerProbe(this);

    buildUi();

    // ---- 自动探测回调 ----
    connect(m_probe, &ServerProbe::progress, this, [this](const QString& step) {
        m_probeState->setText(step);
        appendLog(QStringLiteral("[探测] %1").arg(step));
    });

    connect(m_probe, &ServerProbe::finished, this,
            [this](const ServerProbe::Result& r) {
                setBusy(false);
                m_btnAuto->setEnabled(true);

                // 失败
                if (!r.error.isEmpty()) {
                    m_probeState->setText(QStringLiteral("失败：%1").arg(r.error));
                    appendLog(QStringLiteral("[探测] 失败：%1").arg(r.error), true);
                    if (!r.rawStatus.isEmpty()) {
                        appendLog(QStringLiteral("[探测] 原始返回：%1").arg(r.rawStatus));
                    }
                    m_autoDeployAfterProbe = false;
                    return;
                }

                if (r.keyGenerated) {
                    appendLog(QStringLiteral("[探测] 已生成新密钥：%1").arg(r.keyPath));
                }

                if (r.verdict == ServerProbe::Verdict::Unclaimed) {
                    // 还没认领：把链接亮出来，等人
                    m_probeState->setText(QStringLiteral("检测到未认领的服务器"));
                    m_claimLabel->setVisible(true);
                    m_claimUrl->setVisible(true);
                    m_claimUrl->setText(r.claimUrl);
                    m_btnCopyClaim->setVisible(true);
                    m_btnOpenClaim->setVisible(true);
                    m_btnRecheck->setVisible(true);
                    appendLog(QStringLiteral("[探测] 认领链接：%1").arg(r.claimUrl));
                    toast(QStringLiteral("这台服务器还没认领，链接已显示"), false);
                    m_autoDeployAfterProbe = false;
                    return;
                }

                // 已认领
                m_probeState->setText(QStringLiteral("已认领，可以部署"));
                m_claimLabel->setVisible(false);
                m_claimUrl->setVisible(false);
                m_btnCopyClaim->setVisible(false);
                m_btnOpenClaim->setVisible(false);
                m_btnRecheck->setVisible(false);
                appendLog(QStringLiteral("[探测] 没有认领链接，判定为已认领"));

                if (m_autoDeployAfterProbe) {
                    m_autoDeployAfterProbe = false;
                    appendLog(QStringLiteral("[探测] 开始自动部署…"));
                    toast(QStringLiteral("服务器已就绪，开始部署"), false);
                    doDeploy();
                } else {
                    toast(QStringLiteral("服务器已认领，点「开始部署」即可"), false);
                }
            });

    // ---- 远程接口回调 ----
    connect(m_remote, &RemoteClient::ok, this,
            [this](const QString& what, const QJsonObject& data) {
                setBusy(false);
                if (what == QLatin1String("/api/status") ||
                    what == QLatin1String("/api/health")) {
                    const QJsonObject eng = data.value(QStringLiteral("engine")).toObject();
                    const bool running = eng.value(QStringLiteral("running")).toBool();
                    const QString state = eng.value(QStringLiteral("state")).toString();
                    const QString err = eng.value(QStringLiteral("lastError")).toString();
                    m_remoteSummary->setText(
                        QStringLiteral("服务器引擎：%1%2")
                            .arg(running ? QStringLiteral("运行中（%1）").arg(state)
                                         : QStringLiteral("已停止"),
                                 err.isEmpty() ? QString() : QStringLiteral("｜%1").arg(err)));
                    appendLog(QStringLiteral("[远程] 状态：%1").arg(
                        QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact))));
                } else if (what == QLatin1String("/api/engine/start")) {
                    appendLog(QStringLiteral("[远程] 引擎已启动"));
                    toast(QStringLiteral("服务器引擎已启动"), false);
                    doRemoteStatus();
                } else if (what == QLatin1String("/api/engine/stop")) {
                    appendLog(QStringLiteral("[远程] 引擎已停止"));
                    toast(QStringLiteral("服务器引擎已停止"), false);
                    doRemoteStatus();
                } else if (what == QLatin1String("/api/engine/tick")) {
                    appendLog(QStringLiteral("[远程] 手动跑了一轮"));
                    toast(QStringLiteral("服务器跑完一轮"), false);
                    doRemoteStatus();
                } else {
                    appendLog(QStringLiteral("[远程] %1：%2").arg(
                        what, QString::fromUtf8(
                                  QJsonDocument(data).toJson(QJsonDocument::Compact))));
                }
            });

    connect(m_remote, &RemoteClient::okArray, this,
            [this](const QString& what, const QJsonArray& arr) {
                setBusy(false);
                if (what == QLatin1String("/api/memory")) {
                    m_memTable->setRowCount(arr.size());
                    for (int i = 0; i < arr.size(); ++i) {
                        const QJsonObject o = arr.at(i).toObject();
                        m_memTable->setItem(i, 0, new QTableWidgetItem(
                            o.value(QStringLiteral("key")).toString()));
                        m_memTable->setItem(i, 1, new QTableWidgetItem(
                            QString::number(o.value(QStringLiteral("size")).toVariant().toLongLong())));
                        m_memTable->setItem(i, 2, new QTableWidgetItem(
                            o.value(QStringLiteral("mtime")).toString()));
                    }
                    appendLog(QStringLiteral("[远程] 记忆 %1 个").arg(arr.size()));
                } else {
                    m_dataView->setPlainText(
                        QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)));
                }
            });

    connect(m_remote, &RemoteClient::okText, this,
            [this](const QString& what, const QString& text) {
                setBusy(false);
                if (what.startsWith(QLatin1String("/api/memory/"))) {
                    m_dataView->setPlainText(text);
                } else {
                    m_dataView->setPlainText(text);
                }
            });

    connect(m_remote, &RemoteClient::failed, this,
            [this](const QString& what, const QString& err) {
                setBusy(false);
                appendLog(QStringLiteral("[远程] %1 失败：%2").arg(what, err), true);
                toast(QStringLiteral("远程请求失败：%1").arg(err), true);
            });

    // ---- SSH 回调 ----
    connect(m_ssh, &SshRunner::output, this,
            [this](const QString& t) { appendLog(t.trimmed()); });
    connect(m_ssh, &SshRunner::finished, this,
            [this](int code, const QString& out) {
                setBusy(false);
                if (code != 0) {
                    appendLog(QStringLiteral("[SSH] 退出码 %1").arg(code), true);
                }
                Q_UNUSED(out)
            });
    connect(m_ssh, &SshRunner::tunnelStateChanged, this,
            [this](bool running, const QString& msg) {
                m_tunnelUp = running;
                m_connState->setText(running ? (QStringLiteral("● ") + msg)
                                             : (QStringLiteral("○ ") + msg));
                m_connState->setStyleSheet(
                    running ? QStringLiteral("color:#4cc9f0;")
                            : QStringLiteral("color:#e5484d;"));
                appendLog(QStringLiteral("[隧道] %1").arg(msg), !running);
                if (running) {
                    m_remote->setBaseUrl(
                        QStringLiteral("http://127.0.0.1:%1").arg(m_localPort->value()));
                    m_remote->setToken(m_token->text().trimmed());
                    doRemoteStatus();
                }
            });
}

ServerPage::~ServerPage() = default;

// ---------------------------------------------------------------- 界面

void ServerPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(12);

    auto* title = new QLabel(QStringLiteral("服务器"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    root->addWidget(title);

    auto* hint = new QLabel(
        QStringLiteral("把自动回复搬到服务器上 7×24 跑，关掉这台电脑也不停。"
                       "两边不能同时开 —— 同一个粉丝会被回复两遍。"),
        this);
    hint->setObjectName(QStringLiteral("pageHint"));
    hint->setWordWrap(true);
    root->addWidget(hint);

    m_tabs = new QTabWidget(this);
    m_tabs->addTab(buildConnectTab(), QStringLiteral("① 连接"));
    m_tabs->addTab(buildDeployTab(), QStringLiteral("② 部署"));
    m_tabs->addTab(buildRuntimeTab(), QStringLiteral("③ 运行"));
    m_tabs->addTab(buildDataTab(), QStringLiteral("④ 数据"));
    root->addWidget(m_tabs, 1);

    // 日志
    QVBoxLayout* logBody = nullptr;
    QWidget* logCard = makeCard(QStringLiteral("操作日志"),
                                QStringLiteral("这里能看到每一步实际执行了什么"), &logBody);
    m_log = new QTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setMinimumHeight(110);
    m_log->setObjectName(QStringLiteral("logView"));
    logBody->addWidget(m_log);
    root->addWidget(logCard);

    // 预填上次的连接信息
    QJsonObject cfg = Bridge::instance().config();
    m_host->setText(cfg.value(QStringLiteral("serverHost")).toString());
    m_sshPort->setValue(cfg.value(QStringLiteral("serverSshPort")).toInt(22));
    m_identity->setText(cfg.value(QStringLiteral("serverIdentity")).toString());
    m_localPort->setValue(cfg.value(QStringLiteral("serverLocalPort")).toInt(18080));
    m_remotePort->setValue(cfg.value(QStringLiteral("serverRemotePort")).toInt(8080));
    m_installDir->setText(cfg.value(QStringLiteral("serverInstallDir"))
                              .toString(QStringLiteral("/opt/bigfish")));
}

QWidget* ServerPage::buildConnectTab() {
    auto* w = new QWidget(this);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 12, 0, 0);
    v->setSpacing(10);

    QVBoxLayout* body = nullptr;
    QWidget* card = makeCard(
        QStringLiteral("服务器信息"),
        QStringLiteral("填你在服务器上 ssh 用的那个地址。密钥留空就用默认的 ~/.ssh/id_*"),
        &body);

    m_host = new QLineEdit(card);
    m_host->setPlaceholderText(QStringLiteral("user@1.2.3.4  或  ssh 配置里的别名"));
    body->addWidget(makeRow(QStringLiteral("地址"), m_host));

    m_sshPort = new QSpinBox(card);
    m_sshPort->setRange(1, 65535);
    m_sshPort->setValue(22);
    body->addWidget(makeRow(QStringLiteral("SSH 端口"), m_sshPort));

    m_identity = new QLineEdit(card);
    m_identity->setPlaceholderText(QStringLiteral("可留空，默认用 ~/.ssh/id_ed25519 或 id_rsa"));
    auto* browse = new QPushButton(QStringLiteral("选…"), card);
    auto* idRow = new QWidget(card);
    auto* idLay = new QHBoxLayout(idRow);
    idLay->setContentsMargins(0, 0, 0, 0);
    idLay->addWidget(m_identity, 1);
    idLay->addWidget(browse);
    connect(browse, &QPushButton::clicked, this, [this]() {
        const QString f = QFileDialog::getOpenFileName(
            this, QStringLiteral("选择私钥"), QDir::homePath() + QStringLiteral("/.ssh"));
        if (!f.isEmpty()) m_identity->setText(f);
    });
    body->addWidget(makeRow(QStringLiteral("私钥"), idRow));

    m_localPort = new QSpinBox(card);
    m_localPort->setRange(1024, 65535);
    m_localPort->setValue(18080);
    body->addWidget(makeRow(QStringLiteral("本机隧道端口"), m_localPort,
                            QStringLiteral("SSH 隧道在这台电脑上开的端口，别和别的程序撞")));

    m_remotePort = new QSpinBox(card);
    m_remotePort->setRange(1, 65535);
    m_remotePort->setValue(8080);
    body->addWidget(makeRow(QStringLiteral("服务器端口"), m_remotePort,
                            QStringLiteral("bfd 在服务器上监听的端口")));

    m_token = new QLineEdit(card);
    m_token->setPlaceholderText(QStringLiteral("部署时自动生成，一般不用手填"));
    m_token->setEchoMode(QLineEdit::Password);
    body->addWidget(makeRow(QStringLiteral("API 令牌"), m_token,
                            QStringLiteral("防止别人连上你的守护进程看消息")));

    auto* btns = new QWidget(card);
    auto* bl = new QHBoxLayout(btns);
    bl->setContentsMargins(0, 0, 0, 0);
    m_btnTest = new QPushButton(QStringLiteral("测试连接并建立隧道"), btns);
    m_btnTest->setObjectName(QStringLiteral("primaryBtn"));
    m_connState = new QLabel(QStringLiteral("○ 未连接"), btns);
    bl->addWidget(m_btnTest);
    bl->addWidget(m_connState, 1);
    body->addWidget(btns);

    connect(m_btnTest, &QPushButton::clicked, this, &ServerPage::doTestConnection);

    v->addWidget(card);

    auto* note = new QLabel(
        QStringLiteral("提示：隧道模式下不需要在服务器防火墙上开任何端口，"
                       "只要 SSH 能连上就行。关掉本程序隧道会自动断开。"),
        w);
    note->setObjectName(QStringLiteral("pageHint"));
    note->setWordWrap(true);
    v->addWidget(note);
    v->addStretch(1);
    return w;
}

QWidget* ServerPage::buildDeployTab() {
    auto* w = new QWidget(this);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 12, 0, 0);
    v->setSpacing(10);

    // ---- 自动获取服务器 ----
    QVBoxLayout* autoBody = nullptr;
    QWidget* autoCard = makeCard(
        QStringLiteral("自动获取服务器"),
        QStringLiteral("点一下就走完整条链：查密钥（没有就生成）→ 连服务器 → "
                       "看认领状态 → 已认领就自动部署"),
        &autoBody);

    auto* autoRow = new QWidget(autoCard);
    auto* arl = new QHBoxLayout(autoRow);
    arl->setContentsMargins(0, 0, 0, 0);
    m_btnAuto = new QPushButton(QStringLiteral("自动获取并部署"), autoRow);
    m_btnAuto->setObjectName(QStringLiteral("primaryBtn"));
    m_probeState = new QLabel(QStringLiteral("还没开始"), autoRow);
    arl->addWidget(m_btnAuto);
    arl->addWidget(m_probeState, 1);
    autoBody->addWidget(autoRow);

    // 认领链接区：只有检测到未认领时才显示
    m_claimLabel = new QLabel(autoCard);
    m_claimLabel->setWordWrap(true);
    m_claimLabel->setVisible(false);
    m_claimLabel->setText(QStringLiteral(
        "这台服务器还没认领。先去下面这个地址认领，认领完点「我认领好了」："));
    autoBody->addWidget(m_claimLabel);

    auto* claimRow = new QWidget(autoCard);
    auto* crl = new QHBoxLayout(claimRow);
    crl->setContentsMargins(0, 0, 0, 0);
    m_claimUrl = new QLineEdit(claimRow);
    m_claimUrl->setReadOnly(true);
    m_claimUrl->setVisible(false);
    m_btnCopyClaim = new QPushButton(QStringLiteral("复制链接"), claimRow);
    m_btnOpenClaim = new QPushButton(QStringLiteral("用浏览器打开"), claimRow);
    m_btnRecheck = new QPushButton(QStringLiteral("我认领好了"), claimRow);
    m_btnCopyClaim->setVisible(false);
    m_btnOpenClaim->setVisible(false);
    m_btnRecheck->setVisible(false);
    crl->addWidget(m_claimUrl, 1);
    crl->addWidget(m_btnCopyClaim);
    crl->addWidget(m_btnOpenClaim);
    crl->addWidget(m_btnRecheck);
    autoBody->addWidget(claimRow);

    v->addWidget(autoCard);

    connect(m_btnAuto, &QPushButton::clicked, this, &ServerPage::doAutoDetect);
    connect(m_btnRecheck, &QPushButton::clicked, this, [this]() {
        // 认领完再探一次：这次应该没有 claim_url 了，探完自动部署
        m_autoDeployAfterProbe = true;
        doAutoDetect();
    });
    connect(m_btnCopyClaim, &QPushButton::clicked, this, [this]() {
        const QString u = m_claimUrl->text().trimmed();
        if (u.isEmpty()) return;
        QGuiApplication::clipboard()->setText(u);
        toast(QStringLiteral("链接已复制"), false);
    });
    connect(m_btnOpenClaim, &QPushButton::clicked, this, [this]() {
        const QString u = m_claimUrl->text().trimmed();
        if (u.isEmpty()) return;
        QDesktopServices::openUrl(QUrl(u));
    });

    // ---- 手动部署 ----
    QVBoxLayout* body = nullptr;
    QWidget* card = makeCard(
        QStringLiteral("手动部署"),
        QStringLiteral("会检查服务器环境、装缺的依赖、把程序传上去、注册成开机自启的服务"),
        &body);

    m_installDir = new QLineEdit(card);
    m_installDir->setText(QStringLiteral("/opt/bigfish"));
    body->addWidget(makeRow(QStringLiteral("安装目录"), m_installDir));

    m_autoStart = new QCheckBox(QStringLiteral("装完自动设为开机自启（systemd）"), card);
    m_autoStart->setChecked(true);
    body->addWidget(m_autoStart);

    auto* btns = new QWidget(card);
    auto* bl = new QHBoxLayout(btns);
    bl->setContentsMargins(0, 0, 0, 0);
    m_btnCheckEnv = new QPushButton(QStringLiteral("只检查环境"), btns);
    m_btnDeploy = new QPushButton(QStringLiteral("开始部署"), btns);
    m_btnDeploy->setObjectName(QStringLiteral("primaryBtn"));
    m_envState = new QLabel(QStringLiteral("还没检查"), btns);
    bl->addWidget(m_btnCheckEnv);
    bl->addWidget(m_btnDeploy);
    bl->addWidget(m_envState, 1);
    body->addWidget(btns);

    connect(m_btnCheckEnv, &QPushButton::clicked, this, &ServerPage::doCheckEnv);
    connect(m_btnDeploy, &QPushButton::clicked, this, &ServerPage::doDeploy);

    v->addWidget(card);

    auto* warn = new QLabel(
        QStringLiteral("部署前请确认：服务器是 64 位 Linux、能用 apt 或 yum、"
                       "当前账号有 sudo 权限。程序会装 libcurl 开发包，"
                       "如果系统没有包管理器就得手动装。"),
        w);
    warn->setObjectName(QStringLiteral("pageHint"));
    warn->setWordWrap(true);
    v->addWidget(warn);
    v->addStretch(1);
    return w;
}

QWidget* ServerPage::buildRuntimeTab() {
    auto* w = new QWidget(this);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 12, 0, 0);
    v->setSpacing(10);

    QVBoxLayout* body = nullptr;
    QWidget* card = makeCard(
        QStringLiteral("在哪台机器上跑"),
        QStringLiteral("切换会自动停掉另一边，避免同一个粉丝被回复两遍"), &body);

    auto* btns = new QWidget(card);
    auto* bl = new QHBoxLayout(btns);
    bl->setContentsMargins(0, 0, 0, 0);
    m_btnToLocal = new QPushButton(QStringLiteral("切到本机跑"), btns);
    m_btnToServer = new QPushButton(QStringLiteral("切到服务器跑"), btns);
    m_btnToServer->setObjectName(QStringLiteral("primaryBtn"));
    m_runState = new QLabel(QStringLiteral("当前：本机"), btns);
    bl->addWidget(m_btnToLocal);
    bl->addWidget(m_btnToServer);
    bl->addWidget(m_runState, 1);
    body->addWidget(btns);

    connect(m_btnToLocal, &QPushButton::clicked, this, &ServerPage::doSwitchToLocal);
    connect(m_btnToServer, &QPushButton::clicked, this, &ServerPage::doSwitchToServer);

    v->addWidget(card);

    QVBoxLayout* body2 = nullptr;
    QWidget* card2 = makeCard(QStringLiteral("远程控制"),
                              QStringLiteral("直接操作服务器上那个守护进程"), &body2);
    auto* btns2 = new QWidget(card2);
    auto* bl2 = new QHBoxLayout(btns2);
    bl2->setContentsMargins(0, 0, 0, 0);
    m_btnRemoteStatus = new QPushButton(QStringLiteral("刷新状态"), btns2);
    m_btnRemoteStart = new QPushButton(QStringLiteral("启动引擎"), btns2);
    m_btnRemoteStop = new QPushButton(QStringLiteral("停止引擎"), btns2);
    bl2->addWidget(m_btnRemoteStatus);
    bl2->addWidget(m_btnRemoteStart);
    bl2->addWidget(m_btnRemoteStop);
    bl2->addStretch(1);
    body2->addWidget(btns2);

    m_remoteSummary = new QLabel(QStringLiteral("还没连上服务器"), card2);
    m_remoteSummary->setWordWrap(true);
    body2->addWidget(m_remoteSummary);

    connect(m_btnRemoteStatus, &QPushButton::clicked, this, &ServerPage::doRemoteStatus);
    connect(m_btnRemoteStart, &QPushButton::clicked, this, &ServerPage::doRemoteStart);
    connect(m_btnRemoteStop, &QPushButton::clicked, this, &ServerPage::doRemoteStop);

    v->addWidget(card2);
    v->addStretch(1);
    return w;
}

QWidget* ServerPage::buildDataTab() {
    auto* w = new QWidget(this);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 12, 0, 0);
    v->setSpacing(10);

    QVBoxLayout* body = nullptr;
    QWidget* card = makeCard(
        QStringLiteral("数据同步"),
        QStringLiteral("配置和记忆会双向同步。两边都改过同一个人时，会停下来问你保留哪份"),
        &body);

    auto* btns = new QWidget(card);
    auto* bl = new QHBoxLayout(btns);
    bl->setContentsMargins(0, 0, 0, 0);
    m_btnPull = new QPushButton(QStringLiteral("从服务器拉到本机"), btns);
    m_btnPush = new QPushButton(QStringLiteral("把本机推到服务器"), btns);
    bl->addWidget(m_btnPull);
    bl->addWidget(m_btnPush);
    bl->addStretch(1);
    body->addWidget(btns);

    connect(m_btnPull, &QPushButton::clicked, this, &ServerPage::doPullData);
    connect(m_btnPush, &QPushButton::clicked, this, &ServerPage::doPushData);

    v->addWidget(card);

    QVBoxLayout* body2 = nullptr;
    QWidget* card2 = makeCard(QStringLiteral("远程数据"), QString(), &body2);
    auto* btns2 = new QWidget(card2);
    auto* bl2 = new QHBoxLayout(btns2);
    bl2->setContentsMargins(0, 0, 0, 0);
    m_btnLogs = new QPushButton(QStringLiteral("看远程日志"), btns2);
    m_btnMem = new QPushButton(QStringLiteral("看远程记忆"), btns2);
    bl2->addWidget(m_btnLogs);
    bl2->addWidget(m_btnMem);
    bl2->addStretch(1);
    body2->addWidget(btns2);

    connect(m_btnLogs, &QPushButton::clicked, this, &ServerPage::doLoadRemoteLogs);
    connect(m_btnMem, &QPushButton::clicked, this, &ServerPage::doLoadRemoteMemory);

    m_memTable = new QTableWidget(card2);
    m_memTable->setColumnCount(3);
    m_memTable->setHorizontalHeaderLabels(
        {QStringLiteral("对象"), QStringLiteral("大小"), QStringLiteral("更新时间")});
    m_memTable->horizontalHeader()->setStretchLastSection(true);
    m_memTable->setEditTriggers(QTableWidget::NoEditTriggers);
    m_memTable->setSelectionBehavior(QTableWidget::SelectRows);
    m_memTable->setMaximumHeight(140);
    body2->addWidget(m_memTable);

    // 双击某一行看具体内容
    connect(m_memTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        QTableWidgetItem* it = m_memTable->item(row, 0);
        if (!it) return;
        setBusy(true, QStringLiteral("读取记忆"));
        m_remote->memoryGet(it->text());
    });

    m_dataView = new QTextEdit(card2);
    m_dataView->setReadOnly(true);
    m_dataView->setMinimumHeight(160);
    m_dataView->setObjectName(QStringLiteral("logView"));
    body2->addWidget(m_dataView);

    v->addWidget(card2, 1);
    return w;
}

// ---------------------------------------------------------------- 参数

QString ServerPage::target() const {
    return m_host->text().trimmed();
}
quint16 ServerPage::sshPort() const {
    return (quint16)m_sshPort->value();
}
QString ServerPage::identity() const {
    return m_identity->text().trimmed();
}
quint16 ServerPage::tunnelPort() const {
    return (quint16)m_localPort->value();
}
quint16 ServerPage::remotePort() const {
    return (quint16)m_remotePort->value();
}

void ServerPage::applyConnectionToClients() {
    m_remote->setBaseUrl(
        QStringLiteral("http://127.0.0.1:%1").arg(m_localPort->value()));
    m_remote->setToken(m_token->text().trimmed());
}

// ---------------------------------------------------------------- 连接

void ServerPage::doTestConnection() {
    if (target().isEmpty()) {
        toast(QStringLiteral("先填服务器地址"), true);
        return;
    }
    if (!SshRunner::sshAvailable()) {
        appendLog(QStringLiteral("本机没装 OpenSSH，无法连接"), true);
        toast(QStringLiteral("没找到 ssh，请先装 OpenSSH"), true);
        return;
    }

    // 先把连接参数存起来，下次打开不用重填
    QJsonObject patch;
    patch[QStringLiteral("serverHost")] = target();
    patch[QStringLiteral("serverSshPort")] = m_sshPort->value();
    patch[QStringLiteral("serverIdentity")] = identity();
    patch[QStringLiteral("serverLocalPort")] = m_localPort->value();
    patch[QStringLiteral("serverRemotePort")] = m_remotePort->value();
    Bridge::instance().configSet(patch);

    setBusy(true, QStringLiteral("测试 SSH 连接"));
    appendLog(QStringLiteral("测试 SSH：%1:%2").arg(target()).arg(sshPort()));

    m_ssh->run(target(), QStringLiteral("echo OK && uname -a"), sshPort(), identity());
}

// ---------------------------------------------------------------- 自动获取服务器

void ServerPage::doAutoDetect() {
    if (m_probe->busy()) {
        toast(QStringLiteral("探测还在跑，稍等"), true);
        return;
    }

    // 第一次点「自动获取」时，默认把主机填成 dev.new（Railway 免费机的固定入口）。
    // 用户自己填了别的地址就按他填的来。
    QString host = m_host->text().trimmed();
    if (host.isEmpty()) {
        host = QStringLiteral("dev.new");
        m_host->setText(host);
    }

    setBusy(true, QStringLiteral("自动获取服务器"));
    m_btnAuto->setEnabled(false);
    m_probeState->setText(QStringLiteral("开始探测…"));
    appendLog(QStringLiteral("=== 自动获取服务器（%1）===").arg(host));

    m_probe->start(host, sshPort());
}

// ---------------------------------------------------------------- 一次性 SSH 回调

void ServerPage::runSshOnce(const QString& remoteCmd,
                            std::function<void(int, const QString&)> onDone) {
    // SingleShotConnection：信号发出一次后自动断开，不会留连接在对象上。
    // 用 QMetaObject::Connection 手动断开也行，但单发连接更难写错。
    connect(m_ssh, &SshRunner::finished, this,
            [onDone](int code, const QString& out) { onDone(code, out); },
            Qt::SingleShotConnection);
    m_ssh->run(target(), remoteCmd, sshPort(), identity());
}

void ServerPage::uploadOnce(const QString& localPath, const QString& remotePath,
                            std::function<void(int, const QString&)> onDone) {
    connect(m_ssh, &SshRunner::finished, this,
            [onDone](int code, const QString& out) { onDone(code, out); },
            Qt::SingleShotConnection);
    m_ssh->upload(target(), localPath, remotePath, sshPort(), identity());
}

// ---------------------------------------------------------------- 部署

void ServerPage::doCheckEnv() {
    if (target().isEmpty()) {
        toast(QStringLiteral("先填服务器地址"), true);
        return;
    }
    setBusy(true, QStringLiteral("检查服务器环境"));
    m_envState->setText(QStringLiteral("检查中…"));
    appendLog(QStringLiteral("=== 检查服务器环境 ==="));

    const QString cmd = QStringLiteral(
        "echo '--- 系统 ---'; "
        "uname -s -m; "
        ". /etc/os-release 2>/dev/null && echo \"$PRETTY_NAME\"; "
        "echo '--- 编译工具 ---'; "
        "for t in gcc g++ make; do "
        "  if command -v $t >/dev/null 2>&1; then echo \"$t: $($t --version 2>&1 | head -1)\"; "
        "  else echo \"$t: 缺失\"; fi; done; "
        "echo '--- libcurl ---'; "
        "if [ -f /usr/include/curl/curl.h ] || [ -f /usr/include/x86_64-linux-gnu/curl/curl.h ]; then "
        "  echo 'libcurl: 有'; else echo 'libcurl: 缺'; fi; "
        "echo '--- 包管理器 ---'; "
        "for p in apt-get yum dnf apk; do "
        "  command -v $p >/dev/null 2>&1 && echo \"$p: 有\"; done; "
        "echo '--- systemd ---'; "
        "if [ -d /run/systemd/system ]; then echo 'systemd: 有'; else echo 'systemd: 无'; fi; "
        "echo '--- 权限 ---'; "
        "id -u; "
        "sudo -n true 2>/dev/null && echo 'sudo: 免密可用' || echo 'sudo: 需要密码或不可用'; "
        "echo '--- 磁盘 ---'; "
        "df -h / | tail -1");

    m_ssh->run(target(), cmd, sshPort(), identity());
}

void ServerPage::doDeploy() {
    // 防重入：部署是异步多步流程，连点会叠出多轮
    if (m_deploying) {
        toast(QStringLiteral("部署正在进行，稍等"), true);
        return;
    }
    if (target().isEmpty()) {
        toast(QStringLiteral("先填服务器地址"), true);
        return;
    }

    const QString dir = m_installDir->text().trimmed();
    if (dir.isEmpty() || !dir.startsWith(QLatin1Char('/'))) {
        toast(QStringLiteral("安装目录要写绝对路径，比如 /opt/bigfish"), true);
        return;
    }

    // 本地 Linux 版构建产物在哪
    const QString localBuild =
        QDir(QCoreApplication::applicationDirPath())
            .absoluteFilePath(QStringLiteral("linux"));
    if (!QDir(localBuild).exists()) {
        QMessageBox::warning(
            this, QStringLiteral("缺少 Linux 版程序"),
            QStringLiteral("没找到 Linux 版构建产物：\n%1\n\n"
                           "请先在项目目录执行 make 生成，"
                           "或从发布页下载带 Linux 版的安装包。")
                .arg(localBuild));
        appendLog(QStringLiteral("缺少 Linux 版产物：") + localBuild, true);
        return;
    }

    setBusy(true, QStringLiteral("部署"));
    m_deploying = true;
    appendLog(QStringLiteral("=== 开始部署到 %1 ===").arg(dir));

    // 令牌：没填就生成一个
    QString token = m_token->text().trimmed();
    if (token.isEmpty()) {
        token = QString::fromUtf8(
            QCryptographicHash::hash(
                QByteArray::number(QDateTime::currentMSecsSinceEpoch()),
                QCryptographicHash::Sha256)
                .toHex()
                .left(32));
        m_token->setText(token);
        appendLog(QStringLiteral("已生成 API 令牌"));
    }

    // 打包本地构建
    const QString tmpTar =
        QDir::temp().absoluteFilePath(QStringLiteral("bigfish-linux.tar.gz"));
    QProcess tar;
    tar.setWorkingDirectory(localBuild);
    tar.start(QStringLiteral("tar"),
              {QStringLiteral("-czf"), tmpTar, QStringLiteral(".")});
    if (!tar.waitForFinished(120000) || tar.exitCode() != 0) {
        m_deploying = false;
        setBusy(false);
        appendLog(QStringLiteral("打包失败：") + QString::fromUtf8(tar.readAllStandardError()), true);
        toast(QStringLiteral("打包本地文件失败"), true);
        return;
    }
    appendLog(QStringLiteral("已打包：%1").arg(tmpTar));

    // 传上去
    const QString remoteTar = QStringLiteral("/tmp/bigfish-linux.tar.gz");
    appendLog(QStringLiteral("上传到服务器…"));

    uploadOnce(tmpTar, remoteTar, [this, dir, token, remoteTar](int code, const QString&) {
        if (code != 0) {
            m_deploying = false;
            setBusy(false);
            toast(QStringLiteral("上传失败，看下面的日志"), true);
            return;
        }
        appendLog(QStringLiteral("上传完成，开始安装…"));

        const QString script = QStringLiteral(
                    "set -e\n"
                    "DIR='%1'\n"
                    "PORT='%3'\n"
                    "TOKEN='%4'\n"
                    "mkdir -p \"$DIR/bin\" \"$DIR/lib\" \"$DIR/data\"\n"
                    "tar -xzf %2 -C \"$DIR/lib\"\n"
                    // 扁平包：bfd 和 .so 都在顶层，把 bfd 挪进 bin
                    "if [ -f \"$DIR/lib/bfd\" ]; then mv -f \"$DIR/lib/bfd\" \"$DIR/bin/bfd\"; fi\n"
                    "if [ -d \"$DIR/lib/bin\" ]; then mv -f \"$DIR/lib/bin/bfd\" \"$DIR/bin/bfd\"; rm -rf \"$DIR/lib/bin\"; fi\n"
                    "if [ -d \"$DIR/lib/lib\" ]; then mv -f \"$DIR/lib/lib/\"*.so \"$DIR/lib/\" 2>/dev/null || true; rm -rf \"$DIR/lib/lib\"; fi\n"
                    "chmod +x \"$DIR/bin/bfd\"\n"
                    "echo '已解压到' \"$DIR\"\n"
                    "if [ ! -f \"$DIR/data/config.json\" ]; then\n"
                    "  printf '{\\n  \"aiBaseUrl\": \"\",\\n  \"aiModel\": \"\",\\n"
                    "  \"aiApiKey\": \"\",\\n  \"pollInterval\": 90,\\n"
                    "  \"dryRun\": false\\n}\\n' > \"$DIR/data/config.json\"\n"
                    "  echo '已生成默认配置'\n"
                    "fi\n"
                    // 先停掉可能在跑的老版本。
                    // 只 sleep 1 秒不够：旧进程收到 SIGTERM 后要收尾，
                    // 端口没释放新进程就 bind 失败（Address already in use）。
                    // 这里最多等 10 秒，等到端口真的空出来为止。
                    "pkill -f \"$DIR/bin/bfd\" 2>/dev/null || true\n"
                    "for i in $(seq 1 20); do\n"
                    "  if command -v ss >/dev/null 2>&1; then\n"
                    "    ss -lnt 2>/dev/null | grep -q \":$PORT \" || break\n"
                    "  elif command -v netstat >/dev/null 2>&1; then\n"
                    "    netstat -lnt 2>/dev/null | grep -q \":$PORT \" || break\n"
                    "  else\n"
                    "    sleep 1; break\n"
                    "  fi\n"
                    "  sleep 0.5\n"
                    "done\n"
                    // 兜底：还占着就强杀
                    "if command -v ss >/dev/null 2>&1 && ss -lnt 2>/dev/null | grep -q \":$PORT \"; then\n"
                    "  echo '端口仍被占用，强制清理'\n"
                    "  pkill -9 -f \"$DIR/bin/bfd\" 2>/dev/null || true\n"
                    "  sleep 2\n"
                    "fi\n"
                    // 起新版本。nohup + setsid 让它脱离 SSH 会话，断开也不死
                    "cd \"$DIR\"\n"
                    "if command -v setsid >/dev/null 2>&1; then\n"
                    "  nohup setsid \"$DIR/bin/bfd\" --data \"$DIR/data\" --port \"$PORT\" "
                    "--bind 127.0.0.1 --token \"$TOKEN\" > \"$DIR/data/bfd.out\" 2>&1 &\n"
                    "else\n"
                    "  nohup \"$DIR/bin/bfd\" --data \"$DIR/data\" --port \"$PORT\" "
                    "--bind 127.0.0.1 --token \"$TOKEN\" > \"$DIR/data/bfd.out\" 2>&1 &\n"
                    "fi\n"
                    "sleep 3\n"
                    // 起来没有
                    "if curl -s --max-time 5 \"http://127.0.0.1:$PORT/api/health\" >/dev/null 2>&1; then\n"
                    "  echo '守护进程已启动，端口' \"$PORT\"\n"
                    "else\n"
                    "  echo '!! 守护进程没起来，最后的输出：'\n"
                    "  tail -20 \"$DIR/data/bfd.out\" 2>/dev/null || true\n"
                    "  exit 1\n"
                    "fi\n"
                    "echo '安装完成'\n")
                    .arg(dir, remoteTar, m_remotePort->text().trimmed().isEmpty()
                                     ? QStringLiteral("8080")
                                     : m_remotePort->text().trimmed(),
                         token);

                runSshOnce(script, [this](int c2, const QString& out2) {
                    m_deploying = false;
                    setBusy(false);
                    if (c2 != 0) {
                        appendLog(QStringLiteral("部署失败（退出码 %1）").arg(c2), true);
                        toast(QStringLiteral("部署失败，看下面的日志"), true);
                    } else {
                        appendLog(QStringLiteral("部署完成"));
                        toast(QStringLiteral("部署完成"), false);
                    }
                    Q_UNUSED(out2)
                });
            });
}

// ---------------------------------------------------------------- 切换

void ServerPage::doSwitchToLocal() {
    // 先停服务器
    if (m_tunnelUp) {
        setBusy(true, QStringLiteral("停止服务器引擎"));
        appendLog(QStringLiteral("切换前先停服务器引擎…"));
        m_remote->engineStop();
    }
    m_onServer = false;
    m_runState->setText(QStringLiteral("当前：本机"));
    appendLog(QStringLiteral("已切到本机。本机引擎请到「概览」页点开始"));
    toast(QStringLiteral("已切到本机，记得在概览页启动"), false);
}

void ServerPage::doSwitchToServer() {
    if (!m_tunnelUp) {
        QMessageBox::information(
            this, QStringLiteral("先连上服务器"),
            QStringLiteral("还没建立隧道。请先到「① 连接」页点「测试连接并建立隧道」。"));
        return;
    }
    setBusy(true, QStringLiteral("停止本机引擎"));
    // 停本机
    Bridge::instance().engineStop();
    appendLog(QStringLiteral("已停本机引擎"));

    m_remote->engineStart();
    m_onServer = true;
    m_runState->setText(QStringLiteral("当前：服务器"));
    appendLog(QStringLiteral("已切到服务器"));
}

void ServerPage::doRemoteStart() {
    if (!m_tunnelUp) {
        toast(QStringLiteral("先建立隧道"), true);
        return;
    }
    setBusy(true, QStringLiteral("远程启动"));
    m_remote->engineStart();
}

void ServerPage::doRemoteStop() {
    if (!m_tunnelUp) {
        toast(QStringLiteral("先建立隧道"), true);
        return;
    }
    setBusy(true, QStringLiteral("远程停止"));
    m_remote->engineStop();
}

void ServerPage::doRemoteStatus() {
    if (!m_tunnelUp) return;
    m_remote->status();
}

// ---------------------------------------------------------------- 数据

void ServerPage::doPullData() {
    if (!m_tunnelUp) {
        toast(QStringLiteral("先建立隧道"), true);
        return;
    }
    setBusy(true, QStringLiteral("从服务器拉取"));
    appendLog(QStringLiteral("=== 从服务器拉取数据 ==="));

    const QString dir = m_installDir->text().trimmed();
    const QString localData = Bridge::instance().dataDir();
    const QString tmpDir = QDir::temp().absoluteFilePath(QStringLiteral("bigfish-pull"));
    const QString tmpTar = QDir(tmpDir).absoluteFilePath(QStringLiteral("bigfish-data.tar.gz"));

    QDir().mkpath(tmpDir);
    QFile::remove(tmpTar);

    // 第一步：服务器上打包。用一次性回调，不会像原来那样累积信号连接。
    const QString packCmd = QStringLiteral(
        "cd '%1/data' 2>/dev/null || exit 1\n"
        "tar -czf /tmp/bigfish-data.tar.gz config.json memory 2>/dev/null\n"
        "echo '打包完成'\n").arg(dir);

    runSshOnce(packCmd, [this, tmpDir, tmpTar, localData](int code, const QString&) {
        if (code != 0) {
            setBusy(false);
            toast(QStringLiteral("服务器上打包失败"), true);
            return;
        }
        appendLog(QStringLiteral("服务器已打包，开始下载…"));

        // 第二步：scp 拉回来。这是同步的，等它结束再继续。
        QString scp = SshRunner::scpPath();
        if (scp.isEmpty()) {
            setBusy(false);
            appendLog(QStringLiteral("找不到 scp"), true);
            toast(QStringLiteral("找不到 scp，请检查 OpenSSH"), true);
            return;
        }

        QStringList args;
        args << QStringLiteral("-o") << QStringLiteral("BatchMode=yes")
             << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=accept-new");
        if (sshPort() != 22) {
            args << QStringLiteral("-P") << QString::number(sshPort());
        }
        if (!identity().isEmpty()) {
            args << QStringLiteral("-i") << identity();
        }
        args << QStringLiteral("%1:/tmp/bigfish-data.tar.gz").arg(target());
        args << tmpDir;

        QProcess dl;
        dl.start(scp, args);
        if (!dl.waitForFinished(180000) || dl.exitCode() != 0) {
            setBusy(false);
            appendLog(QStringLiteral("下载失败：%1")
                          .arg(QString::fromUtf8(dl.readAllStandardError()).trimmed()),
                      true);
            toast(QStringLiteral("下载失败"), true);
            return;
        }
        setBusy(false);
        appendLog(QStringLiteral("下载完成：%1").arg(tmpTar));

        // 第三步：冲突检查。两边都改过的记忆文件不静默覆盖。
        QProcess chk;
        chk.start(QStringLiteral("tar"), {QStringLiteral("-tzf"), tmpTar});
        chk.waitForFinished(30000);
        const QStringList files =
            QString::fromUtf8(chk.readAllStandardOutput())
                .split(QLatin1Char('\n'), Qt::SkipEmptyParts);

        QStringList conflicts;
        for (const QString& f : files) {
            if (!f.contains(QStringLiteral("memory/"))) continue;
            if (QFileInfo::exists(QDir(localData).absoluteFilePath(f))) {
                conflicts << f;
            }
        }

        if (!conflicts.isEmpty()) {
            const auto ret = QMessageBox::question(
                this, QStringLiteral("发现冲突"),
                QStringLiteral("有 %1 个记忆文件两边都改过：\n\n%2\n\n"
                               "「是」= 用服务器的覆盖本机\n"
                               "「否」= 取消，什么也不改")
                    .arg(conflicts.size())
                    .arg(conflicts.mid(0, 10).join(QLatin1Char('\n'))),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ret != QMessageBox::Yes) {
                appendLog(QStringLiteral("用户取消，未覆盖任何文件"));
                toast(QStringLiteral("已取消，没动你的文件"), false);
                return;
            }
            appendLog(QStringLiteral("用户确认用服务器版本覆盖"));
        }

        // 第四步：解压到本地数据目录
        QProcess ex;
        ex.setWorkingDirectory(localData);
        ex.start(QStringLiteral("tar"), {QStringLiteral("-xzf"), tmpTar});
        if (!ex.waitForFinished(60000) || ex.exitCode() != 0) {
            appendLog(QStringLiteral("解压失败：") +
                          QString::fromUtf8(ex.readAllStandardError()),
                      true);
            toast(QStringLiteral("解压失败"), true);
            return;
        }
        appendLog(QStringLiteral("已解压到 %1").arg(localData));
        toast(QStringLiteral("拉取完成，重启程序生效"), false);
    });
}

void ServerPage::doPushData() {
    if (!m_tunnelUp) {
        toast(QStringLiteral("先建立隧道"), true);
        return;
    }
    const auto ret = QMessageBox::question(
        this, QStringLiteral("确认推送"),
        QStringLiteral("会把本机的配置和记忆覆盖到服务器上。\n"
                       "服务器上已有的同名记忆会被替换。\n\n确定吗？"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (ret != QMessageBox::Yes) return;

    setBusy(true, QStringLiteral("推送到服务器"));
    appendLog(QStringLiteral("=== 推送本机数据到服务器 ==="));

    const QString localData = Bridge::instance().dataDir();
    const QString tmpTar =
        QDir::temp().absoluteFilePath(QStringLiteral("bigfish-push.tar.gz"));

    QProcess tar;
    tar.setWorkingDirectory(localData);
    QStringList args{QStringLiteral("-czf"), tmpTar};
    if (QFileInfo::exists(QDir(localData).absoluteFilePath(QStringLiteral("config.json"))))
        args << QStringLiteral("config.json");
    if (QDir(QDir(localData).absoluteFilePath(QStringLiteral("memory"))).exists())
        args << QStringLiteral("memory");
    tar.start(QStringLiteral("tar"), args);
    if (!tar.waitForFinished(60000) || tar.exitCode() != 0) {
        setBusy(false);
        appendLog(QStringLiteral("本地打包失败"), true);
        toast(QStringLiteral("打包失败"), true);
        return;
    }

    const QString dir = m_installDir->text().trimmed();
    const QString remoteTar = QStringLiteral("/tmp/bigfish-push.tar.gz");

    uploadOnce(tmpTar, remoteTar, [this, dir, remoteTar](int code, const QString&) {
        if (code != 0) {
            setBusy(false);
            toast(QStringLiteral("上传失败"), true);
            return;
        }
        // 解压成功才算推送完成 —— 原来先弹「推送完成」再执行解压，
        // 解压失败也显示成功，是假的。
        const QString cmd = QStringLiteral(
            "cd '%1/data' && tar -xzf %2 && echo '已解压'").arg(dir, remoteTar);
        runSshOnce(cmd, [this](int c2, const QString&) {
            setBusy(false);
            if (c2 != 0) {
                appendLog(QStringLiteral("服务器解压失败"), true);
                toast(QStringLiteral("推送失败：服务器解压出错"), true);
                return;
            }
            appendLog(QStringLiteral("推送完成"));
            toast(QStringLiteral("推送完成"), false);
        });
    });
}

void ServerPage::doLoadRemoteLogs() {
    if (!m_tunnelUp) {
        toast(QStringLiteral("先建立隧道"), true);
        return;
    }
    setBusy(true, QStringLiteral("读取远程日志"));
    m_remote->logs(300);
}

void ServerPage::doLoadRemoteMemory() {
    if (!m_tunnelUp) {
        toast(QStringLiteral("先建立隧道"), true);
        return;
    }
    setBusy(true, QStringLiteral("读取远程记忆列表"));
    m_remote->memoryList();
}

// ---------------------------------------------------------------- 杂项

void ServerPage::appendLog(const QString& text, bool error) {
    if (text.trimmed().isEmpty()) return;
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_log->append(QStringLiteral("<span style='color:%1'>[%2] %3</span>")
                      .arg(error ? QStringLiteral("#e5484d") : QStringLiteral("#8fa3b8"),
                           ts,
                           text.toHtmlEscaped().replace(QLatin1Char('\n'),
                                                        QStringLiteral("<br>"))));
}

void ServerPage::setBusy(bool busy, const QString& what) {
    m_busy = busy;
    if (m_btnTest) m_btnTest->setEnabled(!busy);
    if (m_btnDeploy) m_btnDeploy->setEnabled(!busy);
    if (m_btnCheckEnv) m_btnCheckEnv->setEnabled(!busy);
    if (m_btnPull) m_btnPull->setEnabled(!busy);
    if (m_btnPush) m_btnPush->setEnabled(!busy);
    if (m_btnLogs) m_btnLogs->setEnabled(!busy);
    if (m_btnMem) m_btnMem->setEnabled(!busy);
    if (busy && !what.isEmpty()) {
        m_envState->setText(what + QStringLiteral("…"));
    }
}

void ServerPage::refresh() {
    // 刷新时若隧道已建立，顺手更新远程状态
    if (m_tunnelUp) doRemoteStatus();
}
