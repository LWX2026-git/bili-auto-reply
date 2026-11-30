#pragma once
// ============================================================================
// ServerProbe —— 自动探测服务器：找密钥、连 dev.new、看认领状态
//
// 目的：让「服务器」页不再要人先填一堆东西，点一下就走完整条链：
//
//   1. 查 ~/.ssh 有没有密钥；没有就 ssh-keygen -t ed25519 现生成
//   2. ssh dev.new 连上去（用 ~/.ssh/config 里已有的别名，或直连主机名）
//   3. 在远端查 Railway 的 /status
//        - 返回 claim_url  → 还没认领，把链接交给界面，停下来等人
//        - 只返回 trial:false → 已经认领（或不是试用机），可以直接部署
//
// 关于「没有认领地址 = 已认领」：
//   Railway 的 /status 对已认领的机器只返回 {"trial":false}，不带 claim_url。
//   所以判断依据是「有没有 claim_url」，而不是 trial 字段本身 ——
//   某些非试用环境压根不返回 trial，那时同样应当按已认领处理。
//
// 所有命令都走 QProcess，异步回传，不阻塞界面。
// ============================================================================

#include <QObject>
#include <QString>
#include <QStringList>

class QProcess;

class ServerProbe : public QObject {
    Q_OBJECT
public:
    enum class Verdict {
        Unknown,     // 还没结论
        Unclaimed,   // 拿到认领链接，等用户去认领
        Claimed,     // 没有认领链接，视为已认领，可以部署
    };

    struct Result {
        Verdict verdict = Verdict::Unknown;
        QString claimUrl;      // Unclaimed 时有效
        QString rawStatus;     // /status 的原始返回，便于排查
        QString error;         // 失败原因
        bool    keyGenerated = false;   // 本次是否新生成密钥
        QString keyPath;                // 实际用的私钥路径
    };

    explicit ServerProbe(QObject* parent = nullptr);
    ~ServerProbe() override;

    // 标准密钥位置：~/.ssh/id_ed25519
    static QString defaultKeyPath();
    static bool    keyExists();
    // 没有就生成；返回是否成功（已存在也算成功）
    static bool    ensureKey(QString* errOut, bool* generatedOut);

    // ssh 可执行文件：优先安装包内置，其次系统
    static QString sshPath();
    static QString sshKeygenPath();
    static QString scpPath();

    // 开始探测。host 为空时用 "dev.new"
    void start(const QString& host = QString(), quint16 port = 22);

    void cancel();
    bool busy() const { return m_proc != nullptr; }

    // 从 /status 的原始输出判断状态（也用于自检）
    static Result parseStatus(const QString& raw);

signals:
    void progress(const QString& step);          // 给界面显示进度
    void finished(const ServerProbe::Result& r);

private:
    void runSsh(const QString& host, quint16 port, const QString& cmd);
    void finish(const Result& r);

    QProcess* m_proc = nullptr;
    QString   m_buf;
    Result    m_result;
};
