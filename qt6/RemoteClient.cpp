#include "RemoteClient.h"

#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkRequest>
#include <QUrl>

RemoteClient::RemoteClient(QObject* parent) : QObject(parent) {}

QNetworkRequest RemoteClient::makeRequest(const QString& path) const {
    QUrl url(m_baseUrl + path);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader,
                  QStringLiteral("application/json"));
    req.setRawHeader("Accept", "application/json");
    if (!m_token.isEmpty()) {
        req.setRawHeader("Authorization", ("Bearer " + m_token).toUtf8());
    }
    // 本机/局域网访问，不要走系统代理（否则连 127.0.0.1 也可能被代理拦）
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                     QNetworkRequest::AlwaysNetwork);
    return req;
}

void RemoteClient::request(const QString& what, const QString& path,
                           const QByteArray& method, const QByteArray& body) {
    if (m_baseUrl.isEmpty()) {
        emit failed(what, QStringLiteral("还没填服务器地址"));
        return;
    }

    QNetworkRequest req = makeRequest(path);
    QNetworkReply* reply = nullptr;
    if (method == "POST") {
        reply = m_nam.post(req, body);
    } else {
        reply = m_nam.get(req);
    }

    connect(reply, &QNetworkReply::finished, this, [this, reply, what]() {
        reply->deleteLater();

        const QByteArray raw = reply->readAll();
        const int httpCode =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

        if (reply->error() != QNetworkReply::NoError && httpCode == 0) {
            emit failed(what, reply->errorString());
            return;
        }

        // 401 单独说清楚，免得用户以为是网络问题
        if (httpCode == 401) {
            emit failed(what, QStringLiteral("令牌不对（HTTP 401）"));
            return;
        }
        if (httpCode == 404) {
            emit failed(what, QStringLiteral("服务器上没有这个接口（HTTP 404），"
                                             "可能版本不一致"));
            return;
        }
        if (httpCode >= 500) {
            emit failed(what, QStringLiteral("服务器内部错误（HTTP %1）")
                                  .arg(httpCode));
            return;
        }

        // 容错解析：坏字节不能让界面崩
        QJsonParseError pe{};
        const QJsonDocument doc =
            QJsonDocument::fromJson(raw, &pe);

        if (pe.error != QJsonParseError::NoError) {
            // 不是 JSON 就当纯文本回（比如 /api/logs 有时是文本）
            emit okText(what, QString::fromUtf8(raw));
            return;
        }
        if (doc.isArray()) {
            emit okArray(what, doc.array());
        } else if (doc.isObject()) {
            QJsonObject o = doc.object();
            // 服务端用 {ok:false,error:...} 表达业务错误
            if (o.contains(QStringLiteral("ok")) &&
                !o.value(QStringLiteral("ok")).toBool() &&
                o.contains(QStringLiteral("error"))) {
                emit failed(what, o.value(QStringLiteral("error")).toString());
                return;
            }
            emit ok(what, o);
        } else {
            emit okText(what, QString::fromUtf8(raw));
        }
    });
}

// ---------------------------------------------------------------- 读

void RemoteClient::health()  { get(QStringLiteral("/api/health")); }
void RemoteClient::status()  { get(QStringLiteral("/api/status")); }
void RemoteClient::stats()   { get(QStringLiteral("/api/stats")); }
void RemoteClient::recent()  { get(QStringLiteral("/api/recent")); }
void RemoteClient::config()  { get(QStringLiteral("/api/config")); }
void RemoteClient::memoryList() { get(QStringLiteral("/api/memory")); }

void RemoteClient::logs(int n) {
    get(QStringLiteral("/api/logs?n=%1").arg(n));
}

void RemoteClient::memoryGet(const QString& key) {
    get(QStringLiteral("/api/memory/") +
        QString::fromUtf8(QUrl::toPercentEncoding(key)));
}

// ---------------------------------------------------------------- 写

void RemoteClient::engineStart() { post(QStringLiteral("/api/engine/start")); }
void RemoteClient::engineStop()  { post(QStringLiteral("/api/engine/stop")); }
void RemoteClient::engineTick()  { post(QStringLiteral("/api/engine/tick")); }

void RemoteClient::configSet(const QJsonObject& patch) {
    post(QStringLiteral("/api/config"), patch);
}

// ---------------------------------------------------------------- 通用

void RemoteClient::get(const QString& path) {
    // what 用路径本身，界面按这个分派
    request(path, path, "GET");
}

void RemoteClient::post(const QString& path, const QJsonObject& body) {
    const QByteArray data =
        body.isEmpty() ? QByteArray("{}")
                       : QJsonDocument(body).toJson(QJsonDocument::Compact);
    request(path, path, "POST", data);
}
