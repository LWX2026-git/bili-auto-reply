#pragma once
// ============================================================================
// ServerPage —— 服务器部署与远程控制
//
// 三块内容：
//   1. 连接：服务器地址、SSH 端口、密钥；一键检测连通性
//   2. 部署：把 Linux 版推到服务器、装依赖、起服务
//   3. 运行：本地↔服务器切换、远程看状态/日志/记忆、手动同步
//
// 单活原则：两边同时跑会给同一个粉丝回两遍消息。
// 所以切换前必须先停掉另一边，界面上也把这条写死。
// ============================================================================

#include "Pages.h"

#include <QJsonObject>
#include <QJsonArray>

#include <functional>

class QLineEdit;
class QSpinBox;
class QPushButton;
class QLabel;
class QTextEdit;
class QComboBox;
class QCheckBox;
class QTabWidget;
class QTableWidget;

class RemoteClient;
class SshRunner;
class ServerProbe;

class ServerPage : public BasePage {
    Q_OBJECT
public:
    explicit ServerPage(QWidget* parent = nullptr);
    ~ServerPage() override;

    void refresh() override;

private:
    void buildUi();
    QWidget* buildConnectTab();
    QWidget* buildDeployTab();
    QWidget* buildRuntimeTab();
    QWidget* buildDataTab();

    // ---- 连接 ----
    void doTestConnection();
    void applyConnectionToClients();

    // ---- 部署 ----
    void doDeploy();
    void doCheckEnv();

    // ---- 自动获取服务器 ----
    // 一键走完整条链：查密钥（没有就生成）→ ssh 连上 → 查认领状态
    //   · 拿到认领链接 → 显示出来，等人去认领
    //   · 没有认领链接 → 视为已认领，直接自动部署
    void doAutoDetect();

    // ---- 运行 ----
    void doSwitchToLocal();
    void doSwitchToServer();
    void doRemoteStart();
    void doRemoteStop();
    void doRemoteStatus();

    // ---- 数据 ----
    void doPullData();
    void doPushData();
    void doLoadRemoteLogs();
    void doLoadRemoteMemory();

    void appendLog(const QString& text, bool error = false);
    void setBusy(bool busy, const QString& what = QString());

    // 跑一条 SSH 命令，结束回调一次然后自动断开。
    //
    // 必须用这个而不是直接 connect(m_ssh, &SshRunner::finished, ...)：
    // connect 写在成员函数里会随每次调用累积一条新连接，回调里再发命令时
    // 所有历史连接一起触发，次数指数级增长（实测部署一次会重复十几轮）。
    void runSshOnce(const QString& remoteCmd,
                    std::function<void(int code, const QString& out)> onDone);

    // 上传文件，结束回调一次然后自动断开
    void uploadOnce(const QString& localPath, const QString& remotePath,
                    std::function<void(int code, const QString& out)> onDone);

    // 从界面读连接参数
    QString target() const;
    quint16 sshPort() const;
    QString identity() const;
    quint16 tunnelPort() const;
    quint16 remotePort() const;

    // ---- 控件 ----
    QTabWidget* m_tabs = nullptr;

    // 连接
    QLineEdit* m_host = nullptr;
    QSpinBox*  m_sshPort = nullptr;
    QLineEdit* m_identity = nullptr;
    QSpinBox*  m_localPort = nullptr;
    QSpinBox*  m_remotePort = nullptr;
    QLineEdit* m_token = nullptr;
    QPushButton* m_btnTest = nullptr;
    QLabel* m_connState = nullptr;

    // 部署
    QLineEdit* m_installDir = nullptr;
    QCheckBox* m_autoStart = nullptr;
    QPushButton* m_btnCheckEnv = nullptr;
    QPushButton* m_btnDeploy = nullptr;
    QLabel* m_envState = nullptr;

    // 自动获取服务器
    QPushButton* m_btnAuto = nullptr;
    QLabel*      m_probeState = nullptr;
    QLabel*      m_claimLabel = nullptr;
    QLineEdit*   m_claimUrl = nullptr;
    QPushButton* m_btnCopyClaim = nullptr;
    QPushButton* m_btnOpenClaim = nullptr;
    QPushButton* m_btnRecheck = nullptr;

    // 运行
    QPushButton* m_btnToLocal = nullptr;
    QPushButton* m_btnToServer = nullptr;
    QPushButton* m_btnRemoteStart = nullptr;
    QPushButton* m_btnRemoteStop = nullptr;
    QPushButton* m_btnRemoteStatus = nullptr;
    QLabel* m_runState = nullptr;
    QLabel* m_remoteSummary = nullptr;

    // 数据
    QPushButton* m_btnPull = nullptr;
    QPushButton* m_btnPush = nullptr;
    QPushButton* m_btnLogs = nullptr;
    QPushButton* m_btnMem = nullptr;
    QTableWidget* m_memTable = nullptr;
    QTextEdit* m_dataView = nullptr;

    // 日志输出
    QTextEdit* m_log = nullptr;

    RemoteClient* m_remote = nullptr;
    SshRunner* m_ssh = nullptr;
    ServerProbe* m_probe = nullptr;
    bool m_busy = false;
    bool m_tunnelUp = false;
    bool m_onServer = false;
    // 探测完判定为「已认领」时，接着自动部署
    bool m_autoDeployAfterProbe = false;
    // 部署进行中，防重入（用户连点会叠出多轮部署）
    bool m_deploying = false;
};
