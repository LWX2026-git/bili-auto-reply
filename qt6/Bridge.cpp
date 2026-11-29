#include "Bridge.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMetaObject>

#include <windows.h>

#include "bf_core.h"
#include "bf_bili.h"
#include "bf_ai.h"
#include "bf_engine.h"
#include "bf_report.h"

// ---------------------------------------------------------------- 工具

QString toUtf8(const QJsonValue& v) {
    if (v.isString()) return v.toString();
    return QString();
}

QJsonObject parseObj(const QString& s) {
    QJsonParseError e{};
    auto d = QJsonDocument::fromJson(s.toUtf8(), &e);
    if (e.error != QJsonParseError::NoError || !d.isObject()) return QJsonObject();
    return d.object();
}

QJsonArray parseArr(const QString& s) {
    QJsonParseError e{};
    auto d = QJsonDocument::fromJson(s.toUtf8(), &e);
    if (e.error != QJsonParseError::NoError || !d.isArray()) return QJsonArray();
    return d.array();
}

// 把 DLL 返回的 char* 接管成 QJsonObject，并保证一定释放。
// 注意：bf_core / bf_bili / bf_ai / bf_engine / bf_report 各有自己的 free，
// 但它们的实现都是 free()，这里统一按来源分派，避免混用导致堆损坏。
namespace {

QString takeCore(char* p) {
    if (!p) return QString();
    QString s = QString::fromUtf8(p);
    bf_core_free(p);
    return s;
}
QString takeBili(char* p) {
    if (!p) return QString();
    QString s = QString::fromUtf8(p);
    bf_bili_free(p);
    return s;
}
QString takeEngine(char* p) {
    if (!p) return QString();
    QString s = QString::fromUtf8(p);
    bf_engine_free(p);
    return s;
}
QString takeReport(char* p) {
    if (!p) return QString();
    QString s = QString::fromUtf8(p);
    bf_report_free(p);
    return s;
}

// QString -> 临时 UTF-8 buffer 的 RAII，避免手写 new/delete 漏掉
struct U8 {
    QByteArray a;
    explicit U8(const QString& s) : a(s.toUtf8()) {}
    const char* c() const { return a.constData(); }
};

} // namespace

// ---------------------------------------------------------------- 引擎回调

// 回调在工作线程触发，必须投回主线程。
// 用 QMetaObject::invokeMethod + Qt::QueuedConnection 是最稳的做法，
// 直接 emit 也行（跨线程 signal 默认 queued），但显式写出来更清楚。
static void onEngineLog(const char* level, const char* msg) {
    QString lv = QString::fromUtf8(level ? level : "");
    QString ms = QString::fromUtf8(msg ? msg : "");
    QMetaObject::invokeMethod(&Bridge::instance(), [lv, ms]() {
        emit Bridge::instance().engineLog(lv, ms);
    }, Qt::QueuedConnection);
}

static void onEngineState(const char* json) {
    QString s = QString::fromUtf8(json ? json : "");
    QMetaObject::invokeMethod(&Bridge::instance(), [s]() {
        emit Bridge::instance().engineState(parseObj(s));
    }, Qt::QueuedConnection);
}

// ---------------------------------------------------------------- 单例 / 初始化

Bridge& Bridge::instance() {
    static Bridge b;
    return b;
}

bool Bridge::init(const QString& dataDir) {
    if (m_inited) return true;

    QString dir = dataDir;
    if (dir.isEmpty()) {
        dir = QCoreApplication::applicationDirPath() + "/data";
    }
    QDir().mkpath(dir);
    m_dataDir = dir;

    U8 u8(dir);
    QJsonObject r = parseObj(takeCore(bf_core_init(u8.c())));
    if (r.contains("error")) {
        qWarning() << "core init failed:" << r.value("error").toString();
        return false;
    }
    // bili 初始化会读已保存的 cookie
    parseObj(takeBili(bf_bili_init(u8.c())));
    m_inited = true;
    return true;
}

// ---------------------------------------------------------------- 通用调用

QJsonObject Bridge::coreCall(const QString& fn, const QVariantList& args) {
    // 业务层没有反射，只能显式分派。集中在这里，页面代码就干净了。
    auto S = [&](int i) { return args.value(i).toString(); };
    auto I = [&](int i) { return args.value(i).toInt(); };

    if (fn == "config.get")      return parseObj(takeCore(bf_core_config_get()));
    if (fn == "config.set")      return parseObj(takeCore(bf_core_config_set(U8(S(0)).c())));
    if (fn == "config.reset")    return parseObj(takeCore(bf_core_config_reset()));
    if (fn == "log.tail")        return QJsonObject{{"lines", parseArr(takeCore(bf_core_log_tail(I(0))))}};
    if (fn == "log.files")       return QJsonObject{{"files", parseArr(takeCore(bf_core_log_files()))}};
    if (fn == "memory.list")     return QJsonObject{{"items", parseArr(takeCore(bf_core_memory_list()))}};
    // 注意：memory.get 返回的是纯文本（记忆文件原文），不是 JSON，单独走 memoryGet()
    if (fn == "stats")           return parseObj(takeCore(bf_core_stats()));
    if (fn == "sensitive.list")  return QJsonObject{{"items", parseArr(takeCore(bf_core_sensitive_list()))}};
    if (fn == "sensitive.add")   return parseObj(takeCore(bf_core_sensitive_add(U8(S(0)).c())));
    if (fn == "sensitive.remove")return parseObj(takeCore(bf_core_sensitive_remove(U8(S(0)).c())));
    if (fn == "seen.load")       return QJsonObject{{"items", parseArr(takeCore(bf_core_seen_load()))}};
    if (fn == "autostart.query") return QJsonObject{{"enabled", bf_core_autostart_query() != 0}};
    if (fn == "autostart.set")   return parseObj(takeCore(bf_core_autostart(I(0))));
    if (fn == "sanitize")        return parseObj(takeCore(bf_core_sanitize(U8(S(0)).c(), I(1))));
    return QJsonObject{{"error", "未知的 core 方法：" + fn}};
}

QJsonObject Bridge::biliCall(const QString& fn, const QVariantList& args) {
    auto S = [&](int i) { return args.value(i).toString(); };

    if (fn == "status")        return parseObj(takeBili(bf_bili_status()));
    if (fn == "login.cookie")  return parseObj(takeBili(bf_bili_login_cookie(U8(S(0)).c())));
    if (fn == "qr.generate")   return parseObj(takeBili(bf_bili_qr_generate()));
    if (fn == "qr.poll")       return parseObj(takeBili(bf_bili_qr_poll(U8(S(0)).c())));
    if (fn == "logout")        return parseObj(takeBili(bf_bili_logout()));
    if (fn == "publish.dynamic") return parseObj(takeBili(bf_bili_publish_dynamic(U8(S(0)).c())));
    return QJsonObject{{"error", "未知的 bili 方法：" + fn}};
}

QJsonObject Bridge::engineCall(const QString& fn, const QVariantList&) {
    if (fn == "start")  return engineStart();
    if (fn == "stop")   return engineStop();
    if (fn == "status") return engineStatus();
    if (fn == "tick")   return engineTickOnce();
    return QJsonObject{{"error", "未知的 engine 方法：" + fn}};
}

QJsonObject Bridge::reportCall(const QString& fn, const QVariantList& args) {
    auto S = [&](int i) { return args.value(i).toString(); };
    auto L = [&](int i) { return args.value(i).toLongLong(); };

    if (fn == "status")        return parseObj(takeReport(bf_report_status()));
    if (fn == "build.daily")   return parseObj(takeReport(bf_report_build_daily()));
    if (fn == "publish.daily") return parseObj(takeReport(bf_report_publish_daily(args.value(0).toInt())));
    if (fn == "build.changelog") return parseObj(takeReport(bf_report_build_changelog(U8(S(0)).c(), L(1))));
    if (fn == "publish.text")  return parseObj(takeReport(bf_report_publish_text(U8(S(0)).c())));
    if (fn == "publish.maintenance") return parseObj(takeReport(bf_report_publish_maintenance()));
    if (fn == "check.version") return parseObj(takeReport(bf_report_check_version(U8(S(0)).c())));
    return QJsonObject{{"error", "未知的 report 方法：" + fn}};
}

// ---------------------------------------------------------------- 常用封装

QJsonObject Bridge::config()            { return coreCall("config.get"); }
QJsonObject Bridge::configSet(const QJsonObject& patch) {
    return coreCall("config.set", {QString::fromUtf8(QJsonDocument(patch).toJson(QJsonDocument::Compact))});
}
QJsonObject Bridge::status()            { return biliCall("status"); }
QJsonObject Bridge::stats()             { return coreCall("stats"); }
QJsonArray  Bridge::logTail(int n)      { return coreCall("log.tail", {n}).value("lines").toArray(); }
QJsonArray  Bridge::memoryList()        { return coreCall("memory.list").value("items").toArray(); }
QJsonArray  Bridge::sensitiveList()     { return coreCall("sensitive.list").value("items").toArray(); }
QJsonArray  Bridge::seenList()          { return coreCall("seen.load").value("items").toArray(); }

void Bridge::log(const QString& level, const QString& msg) {
    U8 l(level), m(msg);
    bf_core_log(l.c(), m.c());
}

QJsonObject Bridge::engineStart() {
    return parseObj(takeEngine(bf_engine_start(onEngineLog, onEngineState)));
}
QJsonObject Bridge::engineStop()  { return parseObj(takeEngine(bf_engine_stop())); }
QJsonObject Bridge::engineStatus(){ return parseObj(takeEngine(bf_engine_status())); }
QJsonObject Bridge::engineTickOnce() { return parseObj(takeEngine(bf_engine_tick_once())); }

QString Bridge::memoryGet(const QString& key, int maxTurns) {
    U8 k(key);
    return takeCore(bf_core_memory_get(k.c(), maxTurns));
}
