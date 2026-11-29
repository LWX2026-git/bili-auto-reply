#pragma once
// ============================================================================
// RemoteClient —— 和服务器上的 bfd 守护进程通信
//
// 两种连接方式：
//   1. 直连 HTTP（服务器已开放端口 / 或有反向代理）
//   2. SSH 隧道（推荐：只需 SSH 权限，不用对外开放任何端口）
//
// 这里只负责 HTTP 部分。SSH 隧道由 SshRunner 负责建立端口转发，
// 建好之后 RemoteClient 就连 127.0.0.1:<本地端口>，对上层完全透明。
// ============================================================================

#include <QObject>
#include <QString>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>

class RemoteClient : public QObject {
    Q_OBJECT
public:
    explicit RemoteClient(QObject* parent = nullptr);

    // baseUrl 形如 http://127.0.0.1:8080
    void setBaseUrl(const QString& url) { m_baseUrl = url; }
    QString baseUrl() const { return m_baseUrl; }
    void setToken(const QString& t) { m_token = t; }

    // ---- 读 ----
    void health();
    void status();
    void stats();
    void logs(int n = 200);
    void memoryList();
    void memoryGet(const QString& key);
    void recent();
    void config();

    // ---- 写 ----
    void engineStart();
    void engineStop();
    void engineTick();
    void configSet(const QJsonObject& patch);

    // 通用 GET / POST（给需要自定义的场景）
    void get(const QString& path);
    void post(const QString& path, const QJsonObject& body = {});

signals:
    // 统一回一个信号，带上接口名，界面自己分派
    void ok(const QString& what, const QJsonObject& data);
    void okArray(const QString& what, const QJsonArray& data);
    void okText(const QString& what, const QString& text);
    void failed(const QString& what, const QString& error);

private:
    void request(const QString& what, const QString& path,
                 const QByteArray& method, const QByteArray& body = {});
    QNetworkRequest makeRequest(const QString& path) const;

    QNetworkAccessManager m_nam;
    QString m_baseUrl;
    QString m_token;
};
