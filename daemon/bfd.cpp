// ============================================================================
// bfd —— B站自动回复守护进程（Linux / macOS）
//
// 无界面版：跑自动回复引擎，同时开一个本地 HTTP API 让 Windows 端远程查看。
// 和 Windows 版共用全部业务代码，只是没有 GUI。
//
// 用法：
//   bfd --data /opt/bigfish/data --port 8080 --bind 127.0.0.1
//   bfd --help
//
// HTTP API（全部返回 JSON）：
//   GET  /api/health              存活 + 版本 + 引擎状态
//   GET  /api/status              完整状态（引擎 + 登录 + 统计）
//   GET  /api/stats               统计
//   GET  /api/logs?n=200          日志尾部
//   GET  /api/memory              记忆列表
//   GET  /api/memory/<key>        单个对象的记忆
//   GET  /api/recent              最近处理的消息
//   GET  /api/config              配置（apiKey 会打码）
//   POST /api/engine/start        启动引擎
//   POST /api/engine/stop         停止引擎
//   POST /api/engine/tick         手动跑一轮
//   POST /api/config              改配置（body 是 JSON patch）
//
// 安全：默认只监听 127.0.0.1。要对外必须显式 --bind 0.0.0.0 并设 --token，
//       否则任何能连上的人都能读你的消息和改配置。
// ============================================================================

#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "bf_bili.h"
#include "bf_core.h"
#include "bf_engine.h"
#include "bf_report.h"

// ---------------------------------------------------------------- 版本

#define BFD_VERSION "0.1.3"

// ---------------------------------------------------------------- 全局

static std::atomic<bool> g_running{true};
static std::string g_dataDir;
static std::string g_token;      // 空 = 不校验
static int g_port = 8080;
static std::string g_bind = "127.0.0.1";

// ---------------------------------------------------------------- 日志

static void Say(const char* level, const std::string& msg) {
    bf_core_log(level, msg.c_str());
    // 同时打到 stderr，systemd/journalctl 里能看到
    fprintf(stderr, "[%s] %s\n", level, msg.c_str());
    fflush(stderr);
}

// 引擎回调：在工作线程上被调用
static void OnLog(const char* level, const char* msg) {
    fprintf(stderr, "[engine:%s] %s\n", level ? level : "?", msg ? msg : "");
    fflush(stderr);
}
// 状态回调收到的是完整状态 JSON，不是 (state, note) 两个参数
static void OnState(const char* stateJson) {
    if (!stateJson) return;
    // 只打前 300 字符，免得刷屏
    std::string s = stateJson;
    if (s.size() > 300) s = s.substr(0, 300) + "...";
    fprintf(stderr, "[state] %s\n", s.c_str());
    fflush(stderr);
}

// ---------------------------------------------------------------- HTTP 工具

struct Request {
    std::string method;
    std::string path;
    std::string query;
    std::string body;
    std::string token;
};

static std::string UrlDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            auto hex = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int h = hex(s[i + 1]), l = hex(s[i + 2]);
            if (h >= 0 && l >= 0) {
                out += (char)(h * 16 + l);
                i += 2;
                continue;
            }
        } else if (s[i] == '+') {
            out += ' ';
            continue;
        }
        out += s[i];
    }
    return out;
}

static std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char b[8];
                    snprintf(b, sizeof(b), "\\u%04x", c);
                    out += b;
                } else {
                    out += (char)c;
                }
        }
    }
    return out;
}

static std::string HttpResp(int code, const std::string& body,
                            const char* ctype = "application/json; charset=utf-8") {
    const char* reason = "OK";
    switch (code) {
        case 200: reason = "OK"; break;
        case 400: reason = "Bad Request"; break;
        case 401: reason = "Unauthorized"; break;
        case 404: reason = "Not Found"; break;
        case 405: reason = "Method Not Allowed"; break;
        case 500: reason = "Internal Server Error"; break;
    }
    char head[512];
    snprintf(head, sizeof(head),
             "HTTP/1.1 %d %s\r\n"
             "Content-Type: %s\r\n"
             "Content-Length: %zu\r\n"
             "Access-Control-Allow-Origin: *\r\n"
             "Connection: close\r\n"
             "\r\n",
             code, reason, ctype, body.size());
    return std::string(head) + body;
}

static std::string ErrJson(const std::string& msg) {
    return "{\"ok\":false,\"error\":\"" + JsonEscape(msg) + "\"}";
}

// ---------------------------------------------------------------- 配置打码
//
// /api/config 不能把 apiKey 明文发出去（远程查看时可能被截屏、被代理记录）

static std::string MaskedConfig() {
    char* p = bf_core_config_get();
    std::string raw = p ? p : "{}";
    if (p) bf_core_free(p);

    // 粗暴但安全的做法：找到 "aiApiKey":"..." 整个替换
    const std::string key = "\"aiApiKey\":\"";
    size_t k = raw.find(key);
    while (k != std::string::npos) {
        size_t vstart = k + key.size();
        size_t vend = raw.find('"', vstart);
        if (vend == std::string::npos) break;
        std::string val = raw.substr(vstart, vend - vstart);
        if (!val.empty()) {
            // 只留前 4 位，后面用 *
            std::string masked = val.substr(0, val.size() < 4 ? val.size() : 4);
            masked += std::string(val.size() > 4 ? val.size() - 4 : 0, '*');
            raw.replace(vstart, val.size(), masked);
            vend = vstart + masked.size();
        }
        k = raw.find(key, vend);
    }
    return raw;
}

// ---------------------------------------------------------------- 路由

static std::string HandleApi(const Request& req, int* code) {
    *code = 200;

    // ---- 健康检查（不需要 token，方便监控探活）----
    if (req.path == "/api/health") {
        char* ep = bf_engine_status();
        std::string es = ep ? ep : "{}";
        if (ep) bf_engine_free(ep);
        return "{\"ok\":true,\"service\":\"bfd\",\"version\":\"" BFD_VERSION "\","
               "\"engine\":" + es + "}";
    }

    // ---- 其余都要 token（如果配了）----
    if (!g_token.empty() && req.token != g_token) {
        *code = 401;
        return ErrJson("token 不对");
    }

    // ---- 读 ----
    if (req.path == "/api/status") {
        char* es = bf_engine_status();
        char* bs = bf_bili_status();
        std::string e = es ? es : "{}";
        std::string b = bs ? bs : "{}";
        if (es) bf_engine_free(es);
        if (bs) bf_bili_free(bs);
        return "{\"ok\":true,\"engine\":" + e + ",\"account\":" + b + "}";
    }
    if (req.path == "/api/stats") {
        char* p = bf_core_stats();
        std::string s = p ? p : "{}";
        if (p) bf_core_free(p);
        return s;
    }
    if (req.path == "/api/logs") {
        int n = 200;
        size_t q = req.query.find("n=");
        if (q != std::string::npos) n = atoi(req.query.c_str() + q + 2);
        if (n < 1) n = 1;
        if (n > 5000) n = 5000;
        char* p = bf_core_log_tail(n);
        std::string s = p ? p : "[]";
        if (p) bf_core_free(p);
        return s;
    }
    if (req.path == "/api/memory") {
        char* p = bf_core_memory_list();
        std::string s = p ? p : "[]";
        if (p) bf_core_free(p);
        return s;
    }
    if (req.path.rfind("/api/memory/", 0) == 0) {
        std::string key = UrlDecode(req.path.substr(12));
        if (key.empty()) { *code = 400; return ErrJson("缺 key"); }
        char* p = bf_core_memory_get(key.c_str(), 50);
        std::string s = p ? p : "[]";
        if (p) bf_core_free(p);
        return s;
    }
    if (req.path == "/api/recent") {
        // 从引擎状态里取最近处理的消息
        char* p = bf_engine_status();
        std::string s = p ? p : "{}";
        if (p) bf_engine_free(p);
        return s;
    }
    if (req.path == "/api/config") {
        return MaskedConfig();
    }

    // ---- 写 ----
    if (req.method == "POST") {
        if (req.path == "/api/engine/start") {
            char* p = bf_engine_start(OnLog, OnState);
            std::string s = p ? p : "{}";
            if (p) bf_engine_free(p);
            Say("INFO", "收到远程指令：启动引擎");
            return s;
        }
        if (req.path == "/api/engine/stop") {
            char* p = bf_engine_stop();
            std::string s = p ? p : "{}";
            if (p) bf_engine_free(p);
            Say("INFO", "收到远程指令：停止引擎");
            return s;
        }
        if (req.path == "/api/engine/tick") {
            char* p = bf_engine_tick_once();
            std::string s = p ? p : "{}";
            if (p) bf_engine_free(p);
            Say("INFO", "收到远程指令：手动跑一轮");
            return s;
        }
        if (req.path == "/api/config") {
            if (req.body.empty()) { *code = 400; return ErrJson("body 为空"); }
            char* p = bf_core_config_set(req.body.c_str());
            std::string s = p ? p : "{}";
            if (p) bf_core_free(p);
            Say("INFO", "收到远程指令：更新配置");
            return s;
        }
    }

    *code = 404;
    return ErrJson("没有这个接口：" + req.path);
}

// ---------------------------------------------------------------- 单连接处理

static void ServeConn(int fd) {
    // 读请求头
    std::string raw;
    char buf[8192];
    size_t headerEnd = std::string::npos;

    while (raw.size() < 1024 * 1024) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        raw.append(buf, (size_t)n);
        headerEnd = raw.find("\r\n\r\n");
        if (headerEnd != std::string::npos) break;
    }
    if (headerEnd == std::string::npos) { close(fd); return; }

    // 解析首行
    Request req;
    {
        size_t eol = raw.find("\r\n");
        std::string line = raw.substr(0, eol);
        size_t s1 = line.find(' ');
        size_t s2 = line.find(' ', s1 + 1);
        if (s1 == std::string::npos || s2 == std::string::npos) { close(fd); return; }
        req.method = line.substr(0, s1);
        std::string target = line.substr(s1 + 1, s2 - s1 - 1);
        size_t qm = target.find('?');
        if (qm != std::string::npos) {
            req.path = target.substr(0, qm);
            req.query = target.substr(qm + 1);
        } else {
            req.path = target;
        }
    }

    // 解析 Content-Length / Authorization
    size_t contentLen = 0;
    {
        size_t pos = 0;
        while (pos < headerEnd) {
            size_t eol = raw.find("\r\n", pos);
            if (eol == std::string::npos || eol > headerEnd) break;
            std::string line = raw.substr(pos, eol - pos);
            std::string low = line;
            for (auto& c : low) c = (char)tolower((unsigned char)c);
            if (low.rfind("content-length:", 0) == 0) {
                contentLen = (size_t)atol(line.c_str() + 15);
            } else if (low.rfind("authorization:", 0) == 0) {
                std::string v = line.substr(14);
                while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
                const std::string bearer = "bearer ";
                if (v.size() > bearer.size()) {
                    std::string pfx = v.substr(0, bearer.size());
                    for (auto& c : pfx) c = (char)tolower((unsigned char)c);
                    if (pfx == bearer) v = v.substr(bearer.size());
                }
                req.token = v;
            }
            pos = eol + 2;
        }
    }

    // 读 body
    {
        size_t bodyStart = headerEnd + 4;
        req.body = raw.substr(bodyStart);
        while (req.body.size() < contentLen) {
            ssize_t n = recv(fd, buf, sizeof(buf), 0);
            if (n <= 0) break;
            req.body.append(buf, (size_t)n);
        }
        if (req.body.size() > contentLen) req.body.resize(contentLen);
    }

    // token 也可以走 query，方便浏览器直接点
    if (req.token.empty()) {
        size_t t = req.query.find("token=");
        if (t != std::string::npos) {
            size_t end = req.query.find('&', t);
            req.token = UrlDecode(req.query.substr(t + 6,
                end == std::string::npos ? std::string::npos : end - t - 6));
        }
    }

    int code = 200;
    std::string body;
    try {
        body = HandleApi(req, &code);
    } catch (const std::exception& e) {
        code = 500;
        body = ErrJson(std::string("内部错误：") + e.what());
    } catch (...) {
        code = 500;
        body = ErrJson("内部错误（未知）");
    }

    std::string resp = HttpResp(code, body);
    size_t sent = 0;
    while (sent < resp.size()) {
        ssize_t n = send(fd, resp.data() + sent, resp.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) break;
        sent += (size_t)n;
    }
    close(fd);
}

// ---------------------------------------------------------------- 信号

static void OnSignal(int) {
    g_running.store(false);
}

// ---------------------------------------------------------------- main

static void Usage() {
    printf(
        "bfd —— B站自动回复守护进程 %s\n"
        "\n"
        "用法：\n"
        "  bfd --data <目录> [选项]\n"
        "\n"
        "选项：\n"
        "  --data <dir>     数据目录（必填，放 config.json / 记忆 / 日志）\n"
        "  --port <n>       HTTP 端口，默认 8080\n"
        "  --bind <addr>    监听地址，默认 127.0.0.1\n"
        "                   对外暴露务必同时设 --token\n"
        "  --token <s>      API 令牌，请求带 Authorization: Bearer <s>\n"
        "  --no-engine      只开 API，不自动启动引擎\n"
        "  --version        显示版本\n"
        "  --help           显示本帮助\n"
        "\n"
        "示例：\n"
        "  bfd --data /opt/bigfish/data --port 8080\n"
        "  bfd --data /opt/bigfish/data --bind 0.0.0.0 --token 你的密钥\n",
        BFD_VERSION);
}

int main(int argc, char** argv) {
    bool autoEngine = true;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                fprintf(stderr, "缺少参数值：%s\n", name);
                exit(2);
            }
            return argv[++i];
        };
        if (a == "--data")        g_dataDir = next("--data");
        else if (a == "--port")   g_port = atoi(next("--port").c_str());
        else if (a == "--bind")   g_bind = next("--bind");
        else if (a == "--token")  g_token = next("--token");
        else if (a == "--no-engine") autoEngine = false;
        else if (a == "--version") { printf("bfd %s\n", BFD_VERSION); return 0; }
        else if (a == "--help" || a == "-h") { Usage(); return 0; }
        else {
            fprintf(stderr, "不认识的参数：%s\n", a.c_str());
            Usage();
            return 2;
        }
    }

    if (g_dataDir.empty()) {
        fprintf(stderr, "必须用 --data 指定数据目录\n\n");
        Usage();
        return 2;
    }

    // ---- 初始化各模块 ----
    {
        char* p = bf_core_init(g_dataDir.c_str());
        std::string r = p ? p : "";
        if (p) bf_core_free(p);
        fprintf(stderr, "core: %s\n", r.c_str());
    }
    {
        char* p = bf_bili_init(g_dataDir.c_str());
        if (p) bf_bili_free(p);
    }
    {
        char* p = bf_report_init(g_dataDir.c_str());
        if (p) bf_report_free(p);
    }

    Say("INFO", std::string("bfd ") + BFD_VERSION + " 启动，数据目录 " + g_dataDir);

    // ---- 安全提醒 ----
    if (g_bind != "127.0.0.1" && g_bind != "localhost" && g_token.empty()) {
        Say("WARN", "监听地址不是本机，但没设 --token —— 任何人都能读你的消息和改配置，强烈建议加上");
    }

    // ---- 信号 ----
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, OnSignal);
    signal(SIGTERM, OnSignal);

    // ---- 启动引擎 ----
    //
    // 用一个 RAII 守卫管收尾。原来是在 main 末尾手工调 bf_engine_stop()，
    // 但中间任何一条 return（端口被占、listen 失败等）都会跳过它，
    // 引擎线程仍是 joinable，进程退出时 std::terminate 直接 abort ——
    // 表现就是「Aborted」而不是干净的退出码。
    struct EngineGuard {
        bool active = false;
        ~EngineGuard() {
            if (!active) return;
            char* p = bf_engine_stop();
            if (p) bf_engine_free(p);
            bf_report_stop_scheduler();
        }
    } engineGuard;

    if (autoEngine) {
        char* p = bf_engine_start(OnLog, OnState);
        if (p) {
            fprintf(stderr, "engine: %s\n", p);
            bf_engine_free(p);
        }
        bf_report_start_scheduler();
        engineGuard.active = true;
    }

    // ---- 开 HTTP ----
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        Say("ERROR", "socket 创建失败");
        return 1;
    }
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)g_port);
    if (inet_pton(AF_INET, g_bind.c_str(), &addr.sin_addr) != 1) {
        Say("ERROR", "监听地址不合法：" + g_bind);
        close(srv);
        return 1;
    }
    if (bind(srv, (sockaddr*)&addr, sizeof(addr)) != 0) {
        const int err = errno;
        Say("ERROR", "端口绑定失败：" + std::to_string(g_port) + "（" + strerror(err) + "）");
        if (err == EADDRINUSE) {
            // 提示怎么排查，比只报「地址已被占用」有用
            Say("ERROR", "这个端口已被别的进程占用。查一下是谁：");
            Say("ERROR", "  ss -lntp | grep " + std::to_string(g_port));
            Say("ERROR", "换端口用 --port，或者先停掉旧实例：");
            Say("ERROR", "  pkill -f '/bin/bfd'");
        }
        close(srv);
        return 1;
    }
    if (listen(srv, 64) != 0) {
        Say("ERROR", "listen 失败");
        close(srv);
        return 1;
    }
    Say("INFO", "HTTP API 就绪：http://" + g_bind + ":" + std::to_string(g_port));

    // ---- 接受连接 ----
    while (g_running.load()) {
        sockaddr_in cli{};
        socklen_t clen = sizeof(cli);
        int fd = accept(srv, (sockaddr*)&cli, &clen);
        if (fd < 0) {
            if (!g_running.load()) break;
            continue;
        }
        // 每个请求一个线程。量很小，不搞线程池。
        std::thread(ServeConn, fd).detach();
    }

    // ---- 收尾 ----
    close(srv);
    Say("INFO", "收到停止信号，正在退出");
    // 引擎由 engineGuard 的析构统一停止，这里不再手工调，避免重复 stop
    Say("INFO", "bfd 已停止");
    return 0;
}
