#pragma once
// Bridge —— Qt 与业务层 DLL 之间的唯一通道。
//
// 设计要点：
//   1. 所有 DLL 返回的 char* 都必须立刻接管并 free，绝不能泄漏；
//   2. DLL 返回的 JSON 一律容错解析（error_handler_t::replace），
//      坏字节不能把整个界面拖崩；
//   3. 引擎的日志/状态回调跑在工作线程上，必须用 Qt::QueuedConnection
//      投回主线程再碰任何 QWidget —— 直接在回调里更新界面是崩溃的经典来源。

#include <QObject>
#include <QString>
#include <QJsonObject>
#include <QJsonArray>
#include <QVariant>

class Bridge : public QObject {
    Q_OBJECT
public:
    static Bridge& instance();

    // 初始化：dataDir 为空则自动用 <exeDir>\data
    bool init(const QString& dataDir = QString());
    QString dataDir() const { return m_dataDir; }

    // ---- 通用调用 ----
    QJsonObject coreCall(const QString& fn, const QVariantList& args = {});
    QJsonObject biliCall(const QString& fn, const QVariantList& args = {});
    QJsonObject engineCall(const QString& fn, const QVariantList& args = {});
    QJsonObject reportCall(const QString& fn, const QVariantList& args = {});

    // ---- 常用封装 ----
    QJsonObject config();
    QJsonObject configSet(const QJsonObject& patch);
    QJsonObject status();
    QJsonArray  logTail(int n);
    QJsonObject stats();
    QJsonArray  memoryList();
    // memory.get 返回的是记忆文件原文（纯文本），不是 JSON
    QString     memoryGet(const QString& key, int maxTurns = 100);
    QJsonArray  sensitiveList();
    QJsonArray  seenList();

    void log(const QString& level, const QString& msg);

    // 引擎
    QJsonObject engineStart();
    QJsonObject engineStop();
    QJsonObject engineStatus();
    QJsonObject engineTickOnce();

signals:
    void engineLog(const QString& level, const QString& msg);
    void engineState(const QJsonObject& state);

private:
    Bridge() = default;
    QString m_dataDir;
    bool m_inited = false;
};

// ---------------------------------------------------------------- 小工具
QString  toUtf8(const QJsonValue& v);
QJsonObject parseObj(const QString& s);
QJsonArray  parseArr(const QString& s);
