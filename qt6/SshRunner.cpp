#include "SshRunner.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>

SshRunner::SshRunner(QObject* parent) : QObject(parent) {}

SshRunner::~SshRunner() {
    cancel();
    stopTunnel();
}

// ---------------------------------------------------------------- 探测

QString SshRunner::sshPath() {
    // 优先用安装包内置的那份：版本可控，也不依赖目标机器装没装 OpenSSH。
    // 内置目录是 exe 同级的 ssh\。
    const QString bundled = QDir(QCoreApplication::applicationDirPath())
                                .absoluteFilePath(QStringLiteral("ssh/ssh.exe"));
    if (QFileInfo::exists(bundled)) return bundled;

    // 其次 PATH
    const QString found = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (!found.isEmpty()) return found;

#ifdef Q_OS_WIN
    // Win10+ 的系统自带位置
    const QString sys = qEnvironmentVariable("SystemRoot");
    if (!sys.isEmpty()) {
        const QString p1 = sys + QStringLiteral("\\System32\\OpenSSH\\ssh.exe");
        if (QFileInfo::exists(p1)) return p1;
        const QString p2 = sys + QStringLiteral("\\Sysnative\\OpenSSH\\ssh.exe");
        if (QFileInfo::exists(p2)) return p2;
    }
#endif
    return QString();
}

bool SshRunner::sshAvailable() {
    return !sshPath().isEmpty();
}

QString SshRunner::scpPath() {
    // scp 跟 ssh 在同一个目录：内置包、PATH、系统目录三处顺序一致
    const QString ssh = sshPath();
    if (ssh.isEmpty()) return QString();

    QString scp = ssh;
    if (scp.endsWith(QStringLiteral("ssh.exe"))) {
        scp.chop(7);
        scp += QStringLiteral("scp.exe");
    } else if (scp.endsWith(QStringLiteral("ssh"))) {
        scp.chop(3);
        scp += QStringLiteral("scp");
    } else {
        return QString();
    }
    return QFileInfo::exists(scp) ? scp : QString();
}

// ---------------------------------------------------------------- 参数

QStringList SshRunner::sshBaseArgs(const QString& target, quint16 port,
                                   const QString& identity) const {
    QStringList args;
    // 不要交互式提问：卡住等密码输入会让界面像死机
    args << QStringLiteral("-o") << QStringLiteral("BatchMode=yes");
    args << QStringLiteral("-o") << QStringLiteral("ConnectTimeout=15");
    args << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=accept-new");
    args << QStringLiteral("-o") << QStringLiteral("ServerAliveInterval=30");
    if (port != 22 && port != 0) {
        args << QStringLiteral("-p") << QString::number(port);
    }
    if (!identity.isEmpty()) {
        args << QStringLiteral("-i") << identity;
        args << QStringLiteral("-o") << QStringLiteral("IdentitiesOnly=yes");
    }
    args << target;
    return args;
}

// ---------------------------------------------------------------- 单条命令

void SshRunner::run(const QString& target, const QString& remoteCmd,
                    quint16 port, const QString& identity) {
    if (busy()) {
        emit finished(-1, QStringLiteral("上一条命令还在跑，先等它结束"));
        return;
    }
    const QString ssh = sshPath();
    if (ssh.isEmpty()) {
        emit finished(-1, QStringLiteral("没找到 ssh。请先在「环境自检」里装 OpenSSH"));
        return;
    }
    if (target.trimmed().isEmpty()) {
        emit finished(-1, QStringLiteral("没填服务器地址"));
        return;
    }

    m_buf.clear();
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_proc, &QProcess::readyRead, this, [this]() {
        const QString t = QString::fromUtf8(m_proc->readAll());
        m_buf += t;
        emit output(t);
    });
    connect(m_proc, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError e) {
                if (e == QProcess::FailedToStart) {
                    m_buf += QStringLiteral("\n无法启动 ssh 进程");
                }
            });
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus st) {
                const QString out = m_buf;
                m_proc->deleteLater();
                m_proc = nullptr;
                emit finished(st == QProcess::CrashExit ? -1 : code, out);
            });

    QStringList args = sshBaseArgs(target, port, identity);
    args << remoteCmd;
    m_proc->start(ssh, args);
}

void SshRunner::cancel() {
    if (!m_proc) return;
    m_proc->disconnect(this);
    m_proc->kill();
    m_proc->deleteLater();
    m_proc = nullptr;
}

// ---------------------------------------------------------------- 隧道

bool SshRunner::tunnelRunning() const {
    return m_tunnel && m_tunnel->state() == QProcess::Running;
}

bool SshRunner::startTunnel(const QString& target, quint16 localPort,
                            quint16 remotePort, quint16 sshPort,
                            const QString& identity) {
    stopTunnel();

    const QString ssh = sshPath();
    if (ssh.isEmpty()) {
        emit tunnelStateChanged(false, QStringLiteral("没找到 ssh"));
        return false;
    }
    if (target.trimmed().isEmpty()) {
        emit tunnelStateChanged(false, QStringLiteral("没填服务器地址"));
        return false;
    }

    m_tunnel = new QProcess(this);
    m_tunnel->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_tunnel, &QProcess::readyRead, this, [this]() {
        const QString t = QString::fromUtf8(m_tunnel->readAll());
        emit output(t);
        // ssh 建立成功时会往 stderr 写一行提示，不代表失败
    });
    connect(m_tunnel, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus) {
                const bool wasRunning = (m_tunnel != nullptr);
                if (wasRunning) {
                    emit tunnelStateChanged(
                        false, QStringLiteral("隧道断开（退出码 %1）").arg(code));
                }
            });

    QStringList args;
    // 注意：不能用 -N。有些云厂商的 SSH 网关（例如 Railway 的 dev.new）
    // 会拒绝纯转发会话，报 "port forwarding rides your dev.new session:
    // run ssh -L ... with a shell or command, not -N"。
    // 改成在远端跑一个永远不退出的 sleep，既保持会话又不产生输出。
    args << QStringLiteral("-o") << QStringLiteral("BatchMode=yes");
    args << QStringLiteral("-o") << QStringLiteral("ConnectTimeout=15");
    args << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=accept-new");
    args << QStringLiteral("-o") << QStringLiteral("ExitOnForwardFailure=yes");
    args << QStringLiteral("-o") << QStringLiteral("ServerAliveInterval=30");
    args << QStringLiteral("-o") << QStringLiteral("ServerAliveCountMax=3");
    if (sshPort != 22 && sshPort != 0) {
        args << QStringLiteral("-p") << QString::number(sshPort);
    }
    if (!identity.isEmpty()) {
        args << QStringLiteral("-i") << identity;
        args << QStringLiteral("-o") << QStringLiteral("IdentitiesOnly=yes");
    }
    args << QStringLiteral("-L")
         << QStringLiteral("127.0.0.1:%1:127.0.0.1:%2")
                .arg(localPort)
                .arg(remotePort);
    args << target;
    // 远端保活命令
    args << QStringLiteral("while true; do sleep 3600; done");

    m_tunnelLocal = localPort;
    m_tunnel->start(ssh, args);

    if (!m_tunnel->waitForStarted(5000)) {
        emit tunnelStateChanged(false, QStringLiteral("隧道启动失败"));
        m_tunnel->deleteLater();
        m_tunnel = nullptr;
        return false;
    }

    // 给它两秒确认没立刻挂掉（端口占用会马上退出）
    QTimer::singleShot(2000, this, [this, localPort]() {
        if (!m_tunnel) return;
        if (m_tunnel->state() != QProcess::Running) {
            const QString err = QString::fromUtf8(m_tunnel->readAll());
            emit tunnelStateChanged(
                false,
                QStringLiteral("隧道没建起来：%1")
                    .arg(err.trimmed().isEmpty() ? QStringLiteral("原因未知") : err.trimmed()));
            return;
        }
        emit tunnelStateChanged(
            true,
            QStringLiteral("隧道已建立：本机 127.0.0.1:%1 → 服务器").arg(localPort));
    });
    return true;
}

void SshRunner::stopTunnel() {
    if (!m_tunnel) return;
    QProcess* p = m_tunnel;
    m_tunnel = nullptr;
    p->disconnect(this);
    p->kill();
    p->waitForFinished(2000);
    p->deleteLater();
    m_tunnelLocal = 0;
}

// ---------------------------------------------------------------- 传文件

void SshRunner::upload(const QString& target, const QString& localPath,
                       const QString& remotePath, quint16 port,
                       const QString& identity) {
    if (busy()) {
        emit finished(-1, QStringLiteral("上一条命令还在跑"));
        return;
    }
    const QString ssh = sshPath();
    if (ssh.isEmpty()) {
        emit finished(-1, QStringLiteral("没找到 ssh"));
        return;
    }
    // scp 和 ssh 同目录
    QString scp = ssh;
    scp.replace(QStringLiteral("ssh.exe"), QStringLiteral("scp.exe"));
    if (scp.endsWith(QStringLiteral("/ssh"))) {
        scp.chop(3);
        scp += QStringLiteral("scp");
    }
    if (!QFileInfo::exists(scp)) {
        scp = QStandardPaths::findExecutable(QStringLiteral("scp"));
    }
    if (scp.isEmpty() || !QFileInfo::exists(scp)) {
        emit finished(-1, QStringLiteral("没找到 scp"));
        return;
    }

    QStringList args;
    args << QStringLiteral("-o") << QStringLiteral("BatchMode=yes");
    args << QStringLiteral("-o") << QStringLiteral("ConnectTimeout=15");
    args << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=accept-new");
    if (port != 22 && port != 0) args << QStringLiteral("-P") << QString::number(port);
    if (!identity.isEmpty()) {
        args << QStringLiteral("-i") << identity;
        args << QStringLiteral("-o") << QStringLiteral("IdentitiesOnly=yes");
    }
    args << localPath;
    args << QStringLiteral("%1:%2").arg(target, remotePath);

    m_buf.clear();
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_proc, &QProcess::readyRead, this, [this]() {
        const QString t = QString::fromUtf8(m_proc->readAll());
        m_buf += t;
        emit output(t);
    });
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus st) {
                const QString out = m_buf;
                m_proc->deleteLater();
                m_proc = nullptr;
                emit finished(st == QProcess::CrashExit ? -1 : code, out);
            });
    m_proc->start(scp, args);
}
