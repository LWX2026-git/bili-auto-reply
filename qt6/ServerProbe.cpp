#include "ServerProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

// ---------------------------------------------------------------- 路径探测

QString ServerProbe::defaultKeyPath() {
    return QDir::home().absoluteFilePath(QStringLiteral(".ssh/id_ed25519"));
}

bool ServerProbe::keyExists() {
    const QString k = defaultKeyPath();
    return QFileInfo::exists(k) && QFileInfo::exists(k + QStringLiteral(".pub"));
}

// 安装包内置的 OpenSSH 放在 exe 同级的 ssh\ 目录里。
// 这样即使目标机器是精简版 Windows、没有 OpenSSH 客户端，也能直接跑。
static QString bundledDir() {
    return QDir(QCoreApplication::applicationDirPath())
        .absoluteFilePath(QStringLiteral("ssh"));
}

static QString pickFrom(const QString& exeName, const QString& sysFallback) {
    // 1. 内置优先 —— 版本和行为都可控
    const QString bundled = QDir(bundledDir()).absoluteFilePath(exeName);
    if (QFileInfo::exists(bundled)) return bundled;

    // 2. PATH
    QString bare = exeName;
    if (bare.endsWith(QStringLiteral(".exe"))) bare.chop(4);
    const QString found = QStandardPaths::findExecutable(bare);
    if (!found.isEmpty()) return found;

    // 3. 系统自带位置
#ifdef Q_OS_WIN
    const QString root = qEnvironmentVariable("SystemRoot");
    if (!root.isEmpty()) {
        const QString p = root + QStringLiteral("\\System32\\OpenSSH\\") + exeName;
        if (QFileInfo::exists(p)) return p;
    }
#endif
    Q_UNUSED(sysFallback)
    return QString();
}

QString ServerProbe::sshPath() {
    return pickFrom(QStringLiteral("ssh.exe"), QString());
}

QString ServerProbe::sshKeygenPath() {
    return pickFrom(QStringLiteral("ssh-keygen.exe"), QString());
}

QString ServerProbe::scpPath() {
    return pickFrom(QStringLiteral("scp.exe"), QString());
}

// ---------------------------------------------------------------- 密钥

bool ServerProbe::ensureKey(QString* errOut, bool* generatedOut) {
    if (generatedOut) *generatedOut = false;
    if (keyExists()) return true;

    const QString keygen = sshKeygenPath();
    if (keygen.isEmpty()) {
        if (errOut) *errOut = QStringLiteral("找不到 ssh-keygen");
        return false;
    }

    const QString dir = QDir::home().absoluteFilePath(QStringLiteral(".ssh"));
    QDir().mkpath(dir);

    const QString key = defaultKeyPath();
    QProcess p;
    // -N "" 表示不加口令：程序要非交互调用，带口令的密钥每次都要输密码，
    // BatchMode 下会直接失败。
    p.start(keygen, {QStringLiteral("-t"), QStringLiteral("ed25519"),
                     QStringLiteral("-f"), key,
                     QStringLiteral("-N"), QString(),
                     QStringLiteral("-C"), QStringLiteral("bigfish-autoreply")});
    if (!p.waitForFinished(60000)) {
        p.kill();
        if (errOut) *errOut = QStringLiteral("ssh-keygen 超时");
        return false;
    }
    if (p.exitCode() != 0) {
        const QString e = QString::fromUtf8(p.readAllStandardError()).trimmed();
        if (errOut) *errOut = QStringLiteral("ssh-keygen 失败：%1").arg(e);
        return false;
    }
    if (generatedOut) *generatedOut = true;
    return true;
}

// ---------------------------------------------------------------- 构造

ServerProbe::ServerProbe(QObject* parent) : QObject(parent) {}

ServerProbe::~ServerProbe() {
    cancel();
}

void ServerProbe::cancel() {
    if (!m_proc) return;
    m_proc->disconnect(this);
    m_proc->kill();
    m_proc->deleteLater();
    m_proc = nullptr;
}

// ---------------------------------------------------------------- 解析

ServerProbe::Result ServerProbe::parseStatus(const QString& raw) {
    Result r;
    r.rawStatus = raw.trimmed();

    const QString t = r.rawStatus;
    if (t.isEmpty()) {
        r.error = QStringLiteral("服务器没有返回内容");
        return r;
    }

    // 输出里可能混着 banner / 警告，取最后一个 JSON 对象
    const int open = t.indexOf(QLatin1Char('{'));
    const int close = t.lastIndexOf(QLatin1Char('}'));
    if (open < 0 || close <= open) {
        r.error = QStringLiteral("返回内容里没有 JSON：%1")
                      .arg(t.left(160));
        return r;
    }

    QJsonParseError perr{};
    const QJsonDocument doc =
        QJsonDocument::fromJson(t.mid(open, close - open + 1).toUtf8(), &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        r.error = QStringLiteral("JSON 解析失败：%1").arg(perr.errorString());
        return r;
    }

    const QJsonObject o = doc.object();
    const QString claim = o.value(QStringLiteral("claim_url")).toString().trimmed();
    if (!claim.isEmpty()) {
        // 有认领链接 = 还没认领
        r.verdict = Verdict::Unclaimed;
        r.claimUrl = claim;
    } else {
        // 没有认领链接 = 已认领（或本来就不是试用机）
        r.verdict = Verdict::Claimed;
    }
    return r;
}

// ---------------------------------------------------------------- 主流程

void ServerProbe::start(const QString& host, quint16 port) {
    cancel();
    m_buf.clear();
    m_result = Result();
    m_result.keyPath = defaultKeyPath();

    if (sshPath().isEmpty()) {
        m_result.error = QStringLiteral("找不到 ssh 客户端");
        finish(m_result);
        return;
    }

    emit progress(QStringLiteral("检查 SSH 密钥…"));
    QString err;
    bool generated = false;
    if (!ensureKey(&err, &generated)) {
        m_result.error = err;
        finish(m_result);
        return;
    }
    m_result.keyGenerated = generated;
    if (generated) {
        emit progress(QStringLiteral("已生成新密钥：%1").arg(m_result.keyPath));
    } else {
        emit progress(QStringLiteral("复用已有密钥：%1").arg(m_result.keyPath));
    }

    const QString target = host.trimmed().isEmpty() ? QStringLiteral("dev.new")
                                                    : host.trimmed();
    emit progress(QStringLiteral("连接 %1 …").arg(target));

    // 远端取 Railway 的试用状态。
    //
    // 命令走 base64 传输：SSH 会把命令行拼成一个字符串交给远端 shell，
    // 里面的引号、$ 变量在多层转义里非常容易被打散（实测用普通引号传，
    // curl 收到的 authorization 头会被拆开，返回 {"error":"invalid token"}）。
    // base64 之后远端只做一次 decode，变量由远端 shell 展开，干净可靠。
    const QString script = QStringLiteral(
        "curl -s -m 10 -H \"authorization: Bearer $AI_AGENT_KEY\" "
        "\"${AI_GATEWAY_URL%/}/status\"");
    const QByteArray b64 = script.toUtf8().toBase64();
    const QString cmd = QStringLiteral("echo %1 | base64 -d | bash")
                            .arg(QString::fromLatin1(b64));

    runSsh(target, port, cmd);
}

void ServerProbe::runSsh(const QString& host, quint16 port, const QString& cmd) {
    const QString ssh = sshPath();
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);

    QStringList args;
    args << QStringLiteral("-T")
         << QStringLiteral("-o") << QStringLiteral("BatchMode=yes")
         << QStringLiteral("-o") << QStringLiteral("ConnectTimeout=20")
         << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=accept-new")
         << QStringLiteral("-o") << QStringLiteral("ServerAliveInterval=15");
    if (port != 22 && port != 0) {
        args << QStringLiteral("-p") << QString::number(port);
    }
    // 指定私钥，避免 ssh-agent 里别的 key 抢在前面
    args << QStringLiteral("-i") << m_result.keyPath
         << QStringLiteral("-o") << QStringLiteral("IdentitiesOnly=yes");
    args << host << cmd;

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("TERM"), QStringLiteral("dumb"));
    m_proc->setProcessEnvironment(env);

    connect(m_proc, &QProcess::readyRead, this, [this]() {
        if (!m_proc) return;
        m_buf += QString::fromUtf8(m_proc->readAll());
    });

    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        if (m_proc) {
            m_proc->deleteLater();
            m_proc = nullptr;
        }
        Result r = m_result;
        r.error = QStringLiteral("ssh 进程启动失败");
        finish(r);
    });

    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus st) {
                const QString out = m_buf;
                if (m_proc) {
                    m_proc->deleteLater();
                    m_proc = nullptr;
                }

                if (st == QProcess::CrashExit) {
                    Result r = m_result;
                    r.error = QStringLiteral("ssh 异常退出");
                    finish(r);
                    return;
                }
                if (code == 255) {
                    // ssh 自己的错误（连不上 / 认证失败），不是远端命令的问题
                    Result r = m_result;
                    const QString tail = out.trimmed().right(300);
                    r.error = QStringLiteral("SSH 连接失败：%1")
                                  .arg(tail.isEmpty() ? QStringLiteral("原因未知") : tail);
                    finish(r);
                    return;
                }

                emit progress(QStringLiteral("查询服务器状态…"));
                Result r = parseStatus(out);
                r.keyGenerated = m_result.keyGenerated;
                r.keyPath = m_result.keyPath;
                if (r.verdict == Verdict::Claimed) {
                    emit progress(QStringLiteral("没有认领链接，判定为已认领"));
                } else if (r.verdict == Verdict::Unclaimed) {
                    emit progress(QStringLiteral("检测到认领链接，等待认领"));
                }
                finish(r);
            });

    m_proc->start(ssh, args);
}

void ServerProbe::finish(const Result& r) {
    m_result = r;
    emit finished(r);
}
