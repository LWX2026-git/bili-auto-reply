#define BF_BILI_EXPORTS
#include "bf_bili.h"
#include "bf_net.h"

#include "bf_win32_posix.h"
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <algorithm>

#include "json.hpp"

using nlohmann::json;
using std::string;

static std::mutex g_mtx;
static string g_cookie;      // 完整 Cookie 头
static string g_csrf;        // bili_jct
static long long g_mid = 0;
static string g_uname;
static string g_face;
static string g_devId;
static string g_dataDir;

static const char* UA =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/126.0.0.0 Safari/537.36";

static char* Dup(const string& s) {
    char* p = (char*)malloc(s.size() + 1);
    if (!p) return nullptr;
    memcpy(p, s.data(), s.size());
    p[s.size()] = '\0';
    return p;
}
void bf_bili_free(char* p) { if (p) free(p); }

static string WToU8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
static std::wstring U8ToW(const string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
#ifdef _WIN32
static const char kSep = '\\';
#else
static const char kSep = '/';
#endif

static string Join(const string& a, const string& b) {
    if (a.empty()) return b;
    if (a.back() == '\\' || a.back() == '/') return a + b;
    return a + kSep + b;
}
static string ReadText(const string& path) {
    std::wstring w = U8ToW(path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "";
    LARGE_INTEGER sz{};
    GetFileSizeEx(h, &sz);
    string out((size_t)sz.QuadPart, '\0');
    DWORD rd = 0;
    if (sz.QuadPart) ReadFile(h, &out[0], (DWORD)sz.QuadPart, &rd, nullptr);
    out.resize(rd);
    CloseHandle(h);
    return out;
}
static void WriteText(const string& path, const string& data) {
    std::wstring w = U8ToW(path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD wr = 0;
    if (!data.empty()) WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr);
    CloseHandle(h);
}

static string CookiePath() { return Join(g_dataDir, "bili_cookie.json"); }

static void SaveCookie() {
    json j;
    j["cookie"] = g_cookie;
    j["csrf"] = g_csrf;
    j["mid"] = g_mid;
    j["uname"] = g_uname;
    j["face"] = g_face;
    j["devId"] = g_devId;
    WriteText(CookiePath(), j.dump(2));
}
static void LoadCookie() {
    string raw = ReadText(CookiePath());
    if (raw.empty()) return;
    try {
        json j = json::parse(raw);
        g_cookie = j.value("cookie", "");
        g_csrf = j.value("csrf", "");
        g_mid = j.value("mid", 0LL);
        g_uname = j.value("uname", "");
        g_face = j.value("face", "");
        g_devId = j.value("devId", "");
    } catch (...) {}
}

// ---------------------------------------------------------------- HTTP 辅助

static json Req(const string& method, const string& url, const string& body,
                const string& contentType = "", int timeoutMs = 25000) {
    json headers;
    headers["User-Agent"] = UA;
    headers["Referer"] = "https://www.bilibili.com/";
    headers["Origin"] = "https://www.bilibili.com";
    if (!g_cookie.empty()) headers["Cookie"] = g_cookie;
    if (!contentType.empty()) headers["Content-Type"] = contentType;

    char* raw = bf_net_request(method.c_str(), url.c_str(), headers.dump().c_str(),
                               body.c_str(), timeoutMs);
    json r;
    r["ok"] = false;
    r["status"] = 0;
    r["body"] = "";
    r["error"] = "no response";
    if (raw) {
        try { r = json::parse(raw); } catch (...) {}
        bf_net_free(raw);
    }
    json out;
    out["httpOk"] = r.value("ok", false);
    out["status"] = r.value("status", 0);
    out["raw"] = r.value("body", "");
    out["error"] = r.value("error", "");
    // 把 Set-Cookie 合并进现有 cookie（登录轮询用）
    if (r.contains("setCookie") && r["setCookie"].is_array()) {
        json arr = json::array();
        for (auto& c : r["setCookie"]) if (c.is_string()) arr.push_back(c);
        out["setCookie"] = arr;
    }
    try {
        out["json"] = json::parse(out["raw"].get<string>());
    } catch (...) {
        out["json"] = json::object();
    }
    return out;
}

static string FormEncode(const std::vector<std::pair<string, string>>& kv) {
    string out;
    for (auto& p : kv) {
        if (!out.empty()) out += "&";
        out += p.first + "=" + p.second;
    }
    return out;
}

static string UrlEnc(const string& s) {
    char* p = bf_net_urlencode(s.c_str());
    string r = p ? p : "";
    if (p) bf_net_free(p);
    return r;
}

static long long NowSec() { return (long long)time(nullptr); }

static string NowISO() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    char b[40];
    snprintf(b, sizeof(b), "%04d-%02d-%02dT%02d:%02d:%02d",
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return b;
}

// ---------------------------------------------------------------- 登录

static void EnsureBuvid() {
    if (g_cookie.find("buvid3=") != string::npos) return;
    json r = Req("GET", "https://api.bilibili.com/x/frontend/finger/spi", "");
    if (r.value("httpOk", false)) {
        auto& j = r["json"];
        if (j.contains("data")) {
            string b3 = j["data"].value("b_3", "");
            string b4 = j["data"].value("b_4", "");
            if (!b3.empty()) g_cookie += "; buvid3=" + b3;
            if (!b4.empty()) g_cookie += "; buvid4=" + b4;
        }
    }
}

char* bf_bili_qr_generate() {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    json r = Req("GET", "https://passport.bilibili.com/x/passport-login/web/qrcode/generate", "");
    if (!r.value("httpOk", false)) {
        out["ok"] = false;
        out["error"] = "网络请求失败：" + r.value("error", "");
        return Dup(out.dump());
    }
    auto& j = r["json"];
    if (j.value("code", -1) != 0) {
        out["ok"] = false;
        out["error"] = j.value("message", "生成二维码失败");
        return Dup(out.dump());
    }
    out["ok"] = true;
    out["url"] = j["data"].value("url", "");
    out["qrcodeKey"] = j["data"].value("qrcode_key", "");
    return Dup(out.dump());
}

static void ParseCookieStr(const string& c) {
    // 拆出 bili_jct 和 DedeUserID
    size_t pos = 0;
    while (pos < c.size()) {
        size_t end = c.find(';', pos);
        if (end == string::npos) end = c.size();
        string kv = c.substr(pos, end - pos);
        while (!kv.empty() && kv.front() == ' ') kv.erase(kv.begin());
        size_t eq = kv.find('=');
        if (eq != string::npos) {
            string k = kv.substr(0, eq), v = kv.substr(eq + 1);
            if (k == "bili_jct") g_csrf = v;
            else if (k == "DedeUserID") { try { g_mid = std::stoll(v); } catch (...) {} }
        }
        pos = end + 1;
    }
}

char* bf_bili_qr_poll(const char* qrcodeKey) {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    string key = qrcodeKey ? qrcodeKey : "";
    if (key.empty()) {
        out["ok"] = false;
        out["state"] = "error";
        out["error"] = "缺少 qrcode_key";
        return Dup(out.dump());
    }
    json r = Req("GET", "https://passport.bilibili.com/x/passport-login/web/qrcode/poll?qrcode_key=" + key, "");
    if (!r.value("httpOk", false)) {
        out["ok"] = false;
        out["state"] = "error";
        out["error"] = "网络请求失败：" + r.value("error", "");
        return Dup(out.dump());
    }
    auto& j = r["json"];
    int code = j.value("code", -1);
    if (code != 0) {
        out["ok"] = false;
        out["state"] = "error";
        out["error"] = j.value("message", "轮询失败");
        return Dup(out.dump());
    }
    int sc = j["data"].value("code", -1);
    string msg = j["data"].value("message", "");
    // 86101 未扫码 / 86090 已扫码未确认 / 86038 已过期 / 0 成功
    if (sc == 86101) { out["ok"] = true; out["state"] = "waiting"; out["message"] = msg; return Dup(out.dump()); }
    if (sc == 86090) { out["ok"] = true; out["state"] = "scanned"; out["message"] = msg; return Dup(out.dump()); }
    if (sc == 86038) { out["ok"] = true; out["state"] = "expired"; out["message"] = msg; return Dup(out.dump()); }
    if (sc != 0) {
        out["ok"] = false;
        out["state"] = "error";
        out["error"] = msg;
        return Dup(out.dump());
    }

    // 成功：从 Set-Cookie 里拼 Cookie
    string cookie;
    if (r.contains("setCookie")) {
        for (auto& c : r["setCookie"]) {
            if (!c.is_string()) continue;
            string v = c.get<string>();
            if (v.rfind("SESSDATA=", 0) == 0 || v.rfind("bili_jct=", 0) == 0 ||
                v.rfind("DedeUserID=", 0) == 0 || v.rfind("buvid3=", 0) == 0 ||
                v.rfind("buvid4=", 0) == 0 || v.rfind("sid=", 0) == 0) {
                if (!cookie.empty()) cookie += "; ";
                cookie += v;
            }
        }
    }
    // 兜底：从 data.url 里取
    if (cookie.find("SESSDATA=") == string::npos) {
        string u = j["data"].value("url", "");
        size_t q = u.find('?');
        if (q != string::npos) {
            string qs = u.substr(q + 1);
            size_t p = 0;
            while (p < qs.size()) {
                size_t e = qs.find('&', p);
                if (e == string::npos) e = qs.size();
                string kv = qs.substr(p, e - p);
                size_t eq = kv.find('=');
                if (eq != string::npos) {
                    string k = kv.substr(0, eq), v = kv.substr(eq + 1);
                    if (k == "SESSDATA" || k == "bili_jct" || k == "DedeUserID" ||
                        k == "DedeUserID__ckMd5" || k == "sid" || k == "buvid3" || k == "buvid4") {
                        if (!cookie.empty()) cookie += "; ";
                        cookie += k + "=" + v;
                    }
                }
                p = e + 1;
            }
        }
    }
    if (cookie.find("SESSDATA=") == string::npos) {
        out["ok"] = false;
        out["state"] = "error";
        out["error"] = "登录成功但没拿到 Cookie，请改用 Cookie 登录";
        return Dup(out.dump());
    }
    g_cookie = cookie;
    ParseCookieStr(g_cookie);
    EnsureBuvid();

    // 拉用户信息
    json nav = Req("GET", "https://api.bilibili.com/x/web-interface/nav", "");
    if (nav.value("httpOk", false)) {
        auto& n = nav["json"];
        if (n.value("code", -1) == 0 && n["data"].value("isLogin", false)) {
            g_uname = n["data"].value("uname", "");
            g_face = n["data"].value("face", "");
            g_mid = n["data"].value("mid", g_mid);
        }
    }
    SaveCookie();

    out["ok"] = true;
    out["state"] = "ok";
    out["mid"] = g_mid;
    out["uname"] = g_uname;
    out["face"] = g_face;
    return Dup(out.dump());
}

char* bf_bili_login_cookie(const char* cookie) {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    string c = cookie ? cookie : "";
    // 允许直接贴整段 Cookie，也允许只贴 SESSDATA 值
    if (c.find('=') == string::npos && c.size() > 20) c = "SESSDATA=" + c;
    // 去掉换行
    c.erase(std::remove(c.begin(), c.end(), '\n'), c.end());
    c.erase(std::remove(c.begin(), c.end(), '\r'), c.end());
    while (!c.empty() && (c.front() == ' ')) c.erase(c.begin());
    if (c.find("SESSDATA=") == string::npos) {
        out["ok"] = false;
        out["error"] = "Cookie 里没有 SESSDATA，请从浏览器 F12 → Application → Cookies 里复制完整 Cookie";
        return Dup(out.dump());
    }
    string saved = g_cookie;
    g_cookie = c;
    ParseCookieStr(g_cookie);
    EnsureBuvid();

    json nav = Req("GET", "https://api.bilibili.com/x/web-interface/nav", "");
    if (!nav.value("httpOk", false)) {
        g_cookie = saved;
        out["ok"] = false;
        out["error"] = "网络请求失败：" + nav.value("error", "");
        return Dup(out.dump());
    }
    auto& n = nav["json"];
    if (n.value("code", -1) != 0 || !n["data"].value("isLogin", false)) {
        g_cookie = saved;
        out["ok"] = false;
        out["error"] = "Cookie 无效或已过期（" + n.value("message", "未登录") + "）";
        return Dup(out.dump());
    }
    g_uname = n["data"].value("uname", "");
    g_face = n["data"].value("face", "");
    g_mid = n["data"].value("mid", 0LL);
    SaveCookie();

    out["ok"] = true;
    out["mid"] = g_mid;
    out["uname"] = g_uname;
    out["face"] = g_face;
    out["level"] = n["data"].contains("level_info") ? n["data"]["level_info"].value("current_level", 0) : 0;
    return Dup(out.dump());
}

char* bf_bili_status() {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    // hasCookie 表示「本地是否存着登录凭证」，和 signedIn（凭证当前是否有效）分开。
    // 界面靠它判断要不要弹登录窗：网络抖动导致的 signedIn=false 不该让用户重新登录。
    out["hasCookie"] = !g_cookie.empty();
    if (g_cookie.empty()) {
        out["ok"] = true;
        out["signedIn"] = false;
        return Dup(out.dump());
    }
    json nav = Req("GET", "https://api.bilibili.com/x/web-interface/nav", "");
    if (!nav.value("httpOk", false)) {
        out["ok"] = false;
        out["signedIn"] = false;
        out["error"] = "网络请求失败：" + nav.value("error", "");
        return Dup(out.dump());
    }
    auto& n = nav["json"];
    bool in = n.value("code", -1) == 0 && n["data"].value("isLogin", false);
    if (in) {
        g_uname = n["data"].value("uname", "");
        g_face = n["data"].value("face", "");
        g_mid = n["data"].value("mid", g_mid);
    }
    out["ok"] = true;
    out["signedIn"] = in;
    out["mid"] = g_mid;
    out["uname"] = g_uname;
    out["face"] = g_face;
    if (!in) out["error"] = "登录已失效，请重新扫码或填 Cookie";
    return Dup(out.dump());
}

char* bf_bili_logout() {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_cookie.clear();
    g_csrf.clear();
    g_mid = 0;
    g_uname.clear();
    g_face.clear();
    DeleteFileW(U8ToW(CookiePath()).c_str());
    json out;
    out["ok"] = true;
    return Dup(out.dump());
}

// ---------------------------------------------------------------- 拉消息

// 用户名片缓存：私信的 account_info 常年为空，得单独查 card 接口
static std::map<long long, std::pair<string, string>> g_userCache;  // uid -> (name, face)

static std::pair<string, string> ResolveUser(long long uid) {
    if (uid <= 0) return {"", ""};
    auto it = g_userCache.find(uid);
    if (it != g_userCache.end()) return it->second;

    std::pair<string, string> res{"", ""};
    json r = Req("GET", "https://api.bilibili.com/x/web-interface/card?mid=" + std::to_string(uid), "");
    if (r.value("httpOk", false)) {
        auto& j = r["json"];
        if (j.value("code", -1) == 0 && j["data"].contains("card")) {
            res.first = j["data"]["card"].value("name", "");
            res.second = j["data"]["card"].value("face", "");
        }
    }
    g_userCache[uid] = res;
    return res;
}

static json FetchCommentReplies(int limit) {
    json arr = json::array();
    json r = Req("GET", "https://api.bilibili.com/x/msgfeed/reply?platform=web&build=0&mobi_app=web", "");
    if (!r.value("httpOk", false)) return arr;
    auto& j = r["json"];
    if (j.value("code", -1) != 0) return arr;
    if (!j["data"].contains("items")) return arr;
    int n = 0;
    for (auto& it : j["data"]["items"]) {
        if (n++ >= limit) break;
        json o;
        o["id"] = "c" + std::to_string(it.value("id", 0LL));
        o["kind"] = "comment";
        o["uid"] = it["user"].value("mid", 0LL);
        o["name"] = it["user"].value("nickname", "");
        o["avatar"] = it["user"].value("avatar", "");
        o["text"] = it["item"].value("source_content", "");
        o["quote"] = it["item"].value("target_reply_content", "");
        o["rootText"] = it["item"].value("root_reply_content", "");
        o["title"] = it["item"].value("title", "");
        o["url"] = it["item"].value("uri", "");
        o["bvid"] = "";
        string uri = it["item"].value("uri", "");
        size_t p = uri.find("/video/");
        if (p != string::npos) o["bvid"] = uri.substr(p + 7);
        o["oid"] = it["item"].value("subject_id", 0LL);
        o["rpid"] = it["item"].value("source_id", 0LL);
        o["root"] = it["item"].value("root_id", 0LL);
        o["time"] = it.value("reply_time", 0LL);
        o["timeText"] = NowISO();
        arr.push_back(o);
    }
    return arr;
}

static json FetchMentions(int limit) {
    json arr = json::array();
    json r = Req("GET", "https://api.bilibili.com/x/msgfeed/at?platform=web&build=0&mobi_app=web", "");
    if (!r.value("httpOk", false)) return arr;
    auto& j = r["json"];
    if (j.value("code", -1) != 0) return arr;
    if (!j["data"].contains("items")) return arr;
    int n = 0;
    for (auto& it : j["data"]["items"]) {
        if (n++ >= limit) break;
        json o;
        o["id"] = "a" + std::to_string(it.value("id", 0LL));
        o["kind"] = "mention";
        o["uid"] = it["user"].value("mid", 0LL);
        o["name"] = it["user"].value("nickname", "");
        o["avatar"] = it["user"].value("avatar", "");
        o["text"] = it["item"].value("source_content", "");
        o["quote"] = "";
        o["title"] = it["item"].value("title", "");
        o["url"] = it["item"].value("uri", "");
        o["bvid"] = "";
        string uri = it["item"].value("uri", "");
        size_t p = uri.find("/video/");
        if (p != string::npos) o["bvid"] = uri.substr(p + 7);
        o["oid"] = it["item"].value("subject_id", 0LL);
        o["rpid"] = it["item"].value("source_id", 0LL);
        o["root"] = it["item"].value("root_id", 0LL);
        o["time"] = it.value("at_time", 0LL);
        o["timeText"] = NowISO();
        arr.push_back(o);
    }
    return arr;
}

static json FetchDms(int limit) {
    json arr = json::array();
    json r = Req("GET",
        "https://api.vc.bilibili.com/session_svr/v1/session_svr/get_sessions"
        "?session_type=1&group_id=0&end_duration=0&build=0&mobi_app=web", "");
    if (!r.value("httpOk", false)) return arr;
    auto& j = r["json"];
    if (j.value("code", -1) != 0) return arr;
    if (!j["data"].contains("session_list")) return arr;

    int n = 0;
    for (auto& s : j["data"]["session_list"]) {
        if (n >= limit) break;
        long long talker = s.value("talker_id", 0LL);
        if (talker == g_mid) continue;
        if (s.value("session_type", 1) != 1) continue;   // 只要单聊
        // 系统通知（创作助手/社区中心等）：system_msg_type 非 0 一律跳过
        if (s.value("system_msg_type", 0) != 0) continue;
        if (s.value("group_type", 0) != 0) continue;
        auto& lm = s["last_msg"];
        long long sender = lm.value("sender_uid", 0LL);
        if (sender == g_mid) continue;                    // 最后一条是我发的，不用回
        long long seqno = lm.value("msg_seqno", 0LL);
        string content = lm.value("content", "");
        string text;
        int msgType = lm.value("msg_type", 0);
        try {
            json cj = json::parse(content);
            if (cj.contains("content")) text = cj["content"].get<string>();
        } catch (...) { text = content; }
        if (msgType != 1) continue;   // 只要文本消息（图片/表情等跳过）

        // 昵称/头像：优先 account_info，空了就去查 card
        string name, face;
        if (s.contains("account_info") && s["account_info"].is_object()) {
            name = s["account_info"].value("name", "");
            face = s["account_info"].value("pic_url", "");
        }
        if (name.empty()) {
            auto u = ResolveUser(talker);
            name = u.first;
            if (face.empty()) face = u.second;
        }
        if (name.empty()) name = "UID" + std::to_string(talker);

        json o;
        o["id"] = "d" + std::to_string(talker) + "_" + std::to_string(seqno);
        o["kind"] = "dm";
        o["uid"] = talker;
        o["name"] = name;
        o["avatar"] = face;
        o["text"] = text;
        o["quote"] = "";
        o["title"] = "";
        o["url"] = "";
        o["bvid"] = "";
        o["oid"] = 0;
        o["rpid"] = 0;
        o["root"] = 0;
        o["ackSeqno"] = seqno;
        o["unread"] = s.value("unread_count", 0);
        o["time"] = lm.value("timestamp", 0LL);
        o["timeText"] = NowISO();
        arr.push_back(o);
        ++n;
    }
    return arr;
}

char* bf_bili_fetch(int wantComment, int wantMention, int wantDm, int maxItems) {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    json items = json::array();
    json errors = json::array();

    if (g_cookie.empty()) {
        out["ok"] = false;
        out["items"] = items;
        out["errors"] = errors;
        out["error"] = "未登录";
        return Dup(out.dump());
    }
    if (maxItems <= 0) maxItems = 20;

    if (wantComment) {
        json a = FetchCommentReplies(maxItems);
        if (a.empty()) errors.push_back("评论回复为空或拉取失败");
        for (auto& x : a) items.push_back(x);
    }
    if (wantMention) {
        json a = FetchMentions(maxItems);
        for (auto& x : a) items.push_back(x);
    }
    if (wantDm) {
        json a = FetchDms(maxItems);
        if (a.empty()) errors.push_back("私信为空或拉取失败");
        for (auto& x : a) items.push_back(x);
    }

    // 按时间倒序
    std::sort(items.begin(), items.end(), [](const json& a, const json& b) {
        return a.value("time", 0LL) > b.value("time", 0LL);
    });
    if ((int)items.size() > maxItems * 3) {
        json cut = json::array();
        for (int i = 0; i < maxItems * 3; ++i) cut.push_back(items[i]);
        items = cut;
    }

    out["ok"] = true;
    out["items"] = items;
    out["errors"] = errors;
    out["mid"] = g_mid;
    return Dup(out.dump());
}

// ---------------------------------------------------------------- 发消息

char* bf_bili_reply_comment(const char* itemJson, const char* text) {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    out["ok"] = false;
    try {
        json item = json::parse(itemJson ? itemJson : "{}");
        string msg = text ? text : "";
        if (msg.empty()) { out["error"] = "回复内容为空"; return Dup(out.dump()); }
        long long oid = item.value("oid", 0LL);
        long long rpid = item.value("rpid", 0LL);
        long long root = item.value("root", 0LL);
        if (!oid || !rpid) { out["error"] = "缺少 oid / rpid"; return Dup(out.dump()); }

        std::vector<std::pair<string, string>> kv = {
            {"oid", std::to_string(oid)},
            {"type", "1"},
            {"root", std::to_string(root)},
            {"parent", std::to_string(rpid)},
            {"message", UrlEnc(msg)},
            {"csrf", g_csrf},
            {"plat", "1"},
            {"from_spmid", "main.comment"},
        };
        json r = Req("POST", "https://api.bilibili.com/x/v2/reply/add",
                     FormEncode(kv), "application/x-www-form-urlencoded");
        if (!r.value("httpOk", false)) {
            out["error"] = "网络错误：" + r.value("error", "");
            return Dup(out.dump());
        }
        auto& j = r["json"];
        int code = j.value("code", -1);
        out["code"] = code;
        out["message"] = j.value("message", "");
        if (code == 0) {
            out["ok"] = true;
            if (j["data"].is_object() && j["data"].contains("rpid"))
                out["newRpid"] = j["data"].value("rpid", 0LL);
        } else {
            out["error"] = j.value("message", "发送失败");
            // 风控 / 验证码 / 限流 标记出来，交给上层退避
            if (code == -412 || code == -352 || code == -509) out["risk"] = true;
            if (code == 12002 || code == -101) out["needLogin"] = true;
        }
    } catch (...) {
        out["error"] = "解析失败";
    }
    return Dup(out.dump());
}

char* bf_bili_send_dm(const char* uid, const char* text) {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    out["ok"] = false;
    try {
        string suid = uid ? uid : "";
        string msg = text ? text : "";
        if (suid.empty() || msg.empty()) { out["error"] = "缺少 uid 或内容"; return Dup(out.dump()); }
        long long rid = std::stoll(suid);

        if (g_devId.empty()) {
            // 生成一个稳定的 dev_id
            GUID g{};
            CoCreateGuid(&g);
            char buf[64];
            snprintf(buf, sizeof(buf), "%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                     g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1],
                     g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
            g_devId = buf;
            SaveCookie();
        }

        json content;
        content["content"] = msg;
        std::vector<std::pair<string, string>> kv = {
            {"msg[sender_uid]", std::to_string(g_mid)},
            {"msg[receiver_id]", std::to_string(rid)},
            {"msg[receiver_type]", "1"},
            {"msg[msg_type]", "1"},
            {"msg[msg_status]", "0"},
            {"msg[content]", UrlEnc(content.dump())},
            {"msg[timestamp]", std::to_string(NowSec())},
            {"msg[dev_id]", g_devId},
            {"csrf", g_csrf},
            {"csrf_token", g_csrf},
            {"build", "0"},
            {"mobi_app", "web"},
            {"platform", "web"},
        };
        json r = Req("POST", "https://api.vc.bilibili.com/web_im/v1/web_im/send_msg",
                     FormEncode(kv), "application/x-www-form-urlencoded");
        if (!r.value("httpOk", false)) {
            out["error"] = "网络错误：" + r.value("error", "");
            return Dup(out.dump());
        }
        auto& j = r["json"];
        int code = j.value("code", -1);
        out["code"] = code;
        out["message"] = j.value("message", j.value("msg", ""));
        if (code == 0) {
            out["ok"] = true;
        } else {
            out["error"] = j.value("message", j.value("msg", "发送失败"));
            if (code == 21027 || code == 21026) out["rejected"] = true;   // 被拒/不能发自己
            if (code == -412 || code == -509) out["risk"] = true;
            if (code == -101) out["needLogin"] = true;
        }
    } catch (...) {
        out["error"] = "解析失败";
    }
    return Dup(out.dump());
}

char* bf_bili_mark_read(const char* itemJson) {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    out["ok"] = false;
    try {
        json item = json::parse(itemJson ? itemJson : "{}");
        string kind = item.value("kind", "");
        if (kind != "dm") { out["ok"] = true; out["skipped"] = true; return Dup(out.dump()); }
        long long talker = item.value("uid", 0LL);
        long long ack = item.value("ackSeqno", 0LL);
        if (!talker || !ack) { out["ok"] = true; out["skipped"] = true; return Dup(out.dump()); }
        std::vector<std::pair<string, string>> kv = {
            {"talker_id", std::to_string(talker)},
            {"session_type", "1"},
            {"ack_seqno", std::to_string(ack)},
            {"csrf", g_csrf},
            {"csrf_token", g_csrf},
            {"build", "0"},
            {"mobi_app", "web"},
            {"platform", "web"},
        };
        json r = Req("POST", "https://api.vc.bilibili.com/session_svr/v1/session_svr/update_ack",
                     FormEncode(kv), "application/x-www-form-urlencoded");
        auto& j = r["json"];
        out["ok"] = j.value("code", -1) == 0;
        out["code"] = j.value("code", -1);
    } catch (...) {
        out["error"] = "解析失败";
    }
    return Dup(out.dump());
}

// ---------------------------------------------------------------- 动态发布

// 按 UTF-8 字符数截断，不切坏多字节
static string U8TruncLocal(const string& s, int maxChars) {
    if (maxChars <= 0) return "";
    int n = 0;
    size_t i = 0;
    while (i < s.size() && n < maxChars) {
        unsigned char c = (unsigned char)s[i];
        size_t step = 1;
        if (c < 0x80) step = 1;
        else if ((c >> 5) == 0x6) step = 2;
        else if ((c >> 4) == 0xE) step = 3;
        else if ((c >> 3) == 0x1E) step = 4;
        if (i + step > s.size()) break;
        i += step;
        ++n;
    }
    return s.substr(0, i);
}

// 发一条图文动态（纯文字）。text 超过 2000 字会被截断，B 站上限就是 2000。
BILI_API char* bf_bili_publish_dynamic(const char* text) {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    string t = text ? text : "";
    if (t.empty()) {
        out["ok"] = false;
        out["error"] = "内容为空";
        return Dup(out.dump());
    }
    if (g_csrf.empty()) {
        out["ok"] = false;
        out["error"] = "未登录或缺少 bili_jct，请重新登录";
        return Dup(out.dump());
    }
    try {
        string content = U8TruncLocal(t, 2000);
        // B 站新版动态接口：JSON body，内容要嵌在 dyn_req.content.contents 里
        json para;
        para["raw_text"] = content;
        para["type"] = 1;
        para["biz_id"] = "";

        json body;
        body["dyn_req"]["content"]["contents"] = json::array({para});
        body["dyn_req"]["scene"] = 1;
        body["dyn_req"]["meta"]["app_meta"]["from"] = "create.dynamic.web";
        body["dyn_req"]["meta"]["app_meta"]["mobi_app"] = "web";
        body["csrf"] = g_csrf;

        string url = "https://api.bilibili.com/x/dynamic/feed/create/dyn?platform=web&csrf=" +
                     g_csrf;
        json r = Req("POST", url, body.dump(), "application/json");
        if (!r.value("httpOk", false)) {
            out["ok"] = false;
            out["error"] = "网络错误：" + r.value("error", "");
            return Dup(out.dump());
        }
        auto& j = r["json"];
        int code = j.value("code", -1);
        out["code"] = code;
        out["message"] = j.value("message", j.value("msg", ""));
        out["ok"] = (code == 0);
        if (code == 0) {
            if (j.contains("data") && j["data"].is_object()) {
                auto& dd = j["data"];
                if (dd.contains("dyn_id")) {
                    out["dynId"] = dd["dyn_id"].is_string() ? dd["dyn_id"].get<string>()
                                                            : dd["dyn_id"].dump();
                }
            }
            out["text"] = content;
        }
        return Dup(out.dump());
    } catch (const std::exception& e) {
        out["ok"] = false;
        out["error"] = e.what();
    } catch (...) {
        out["ok"] = false;
        out["error"] = "未知错误";
    }
    return Dup(out.dump());
}

// ---------------------------------------------------------------- 初始化

BILI_API char* bf_bili_init(const char* dataDir) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_dataDir = dataDir ? dataDir : "";
    LoadCookie();
    json out;
    out["ok"] = true;
    out["hasCookie"] = !g_cookie.empty();
    out["mid"] = g_mid;
    out["uname"] = g_uname;
    out["face"] = g_face;
    return Dup(out.dump());
}
