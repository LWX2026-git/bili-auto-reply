#pragma once
// ============================================================================
// SshRunner —— 调本机 ssh / scp 干活
//
// 为什么用命令行而不是 libssh2：
//   1. 用户机器上基本都装了 OpenSSH（Win10+ 自带）；
//   2. 复用用户已有的 ~/.ssh/config 和密钥，不用再教一遍密钥管理；
//   3. 安装包里已经能自动装 OpenSSH，依赖可控。
//
// 所有命令都走 QProcess，输出异步回传，不阻塞界面。
// ============================================================================

#include <QObject>
#include <QString>
#include <QStringList>
#include <QProcess>

class SshRunner : public QObject {
    Q_OBJECT
public:
    explicit SshRunner(QObject* parent = nullptr);
    ~SshRunner() override;

    // OpenSSH 是否可用
    static bool sshAvailable();
    static QString sshPath();
    // scp 跟 ssh 同目录；内置包里两个都带
    static QString scpPath();

    // ---- 单条命令 ----
    // target 形如 "user@host" 或 ssh config 里的别名
    void run(const QString& target, const QString& remoteCmd,
             quint16 port = 22, const QString& identity = QString());
    void cancel();

    bool busy() const { return m_proc != nullptr; }

    // ---- SSH 隧道 ----
    // 把远端 remotePort 映射到本机 localPort，之后连 127.0.0.1:localPort 即可
    bool startTunnel(const QString& target, quint16 localPort, quint16 remotePort,
                     quint16 sshPort = 22, const QString& identity = QString());
    void stopTunnel();
    bool tunnelRunning() const;
    quint16 tunnelLocalPort() const { return m_tunnelLocal; }

    // ---- 传文件 ----
    void upload(const QString& target, const QString& localPath,
                const QString& remotePath, quint16 port = 22,
                const QString& identity = QString());

signals:
    void output(const QString& text);
    void finished(int exitCode, const QString& fullOutput);
    void tunnelStateChanged(bool running, const QString& message);

private:
    QStringList sshBaseArgs(const QString& target, quint16 port,
                            const QString& identity) const;

    QProcess* m_proc = nullptr;
    QProcess* m_tunnel = nullptr;
    quint16 m_tunnelLocal = 0;
    QString m_buf;
};
