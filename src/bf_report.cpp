// bf_report —— 日报 / 更新日志 / 维护公告
// 依赖 bf_core（配置/统计/日志/记忆）、bf_ai（文案生成）、bf_bili（发布动态）
#define BF_REPORT_EXPORTS
#include "bf_report.h"
#include "bf_core.h"
#include "bf_ai.h"
#include "bf_bili.h"
#include "json.hpp"

#include <string>
#include <vector>
#include <set>
#include <mutex>
#include <thread>
#include <atomic>
#include <chrono>
#include <fstream>
#include <sstream>
#include <cstdio>
#include <cstring>
#include "bf_win32_posix.h"

using json = nlohmann::json;
using std::string;

static string g_dataDir;
static std::mutex g_mtx;
static std::atomic<bool> g_schedRun{false};
static std::thread g_schedThread;

// ---------------------------------------------------------------- 工具

static char* Dup(const string& s) {
    char* p = (char*)malloc(s.size() + 1);
    if (p) memcpy(p, s.c_str(), s.size() + 1);
    return p;
}

// 日志和 AI 返回里都可能混进非法 UTF-8（GBK 残留、截断的半个汉字），
// 默认 dump 会抛 type_error.316。统一用 replace 策略，把坏字节换成 U+FFFD。
static string DumpSafe(const json& j) {
    return j.dump(-1, ' ', false, json::error_handler_t::replace);
}

#ifdef _WIN32
static const char kSep = '\\';
#else
static const char kSep = '/';
#endif

static string PathJoin(const string& a, const string& b) {
    if (a.empty()) return b;
    if (a.back() == '\\' || a.back() == '/') return a + b;
    return a + kSep + b;
}

// 注意：不能用 std::ofstream —— 数据目录含中文时 MSVC 的窄字符流会静默失败。
// 统一走 Win32 宽字符 API。
static std::wstring U8ToWide(const string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

static string WToU8(const std::wstring& w) {
    if (w.empty()) return string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

static bool ReadFile(const string& path, string& out) {
    std::wstring w = U8ToWide(path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz)) { CloseHandle(h); return false; }
    out.resize((size_t)sz.QuadPart);
    DWORD got = 0;
    if (sz.QuadPart > 0 && !ReadFile(h, &out[0], (DWORD)sz.QuadPart, &got, nullptr)) {
        CloseHandle(h);
        return false;
    }
    out.resize(got);
    CloseHandle(h);
    return true;
}

static bool WriteFile(const string& path, const string& data) {
    std::wstring w = U8ToWide(path);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    BOOL ok = WriteFile(h, data.data(), (DWORD)data.size(), &wrote, nullptr);
    CloseHandle(h);
    return ok != 0 && wrote == (DWORD)data.size();
}

static long long NowSec() {
    return (long long)std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

static string TodayKey() {
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_s(&tmv, &t);
    char buf[32];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
    return buf;
}

// 中文月日，例如 "10-29"
static string MonthDay() {
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_s(&tmv, &t);
    char buf[16];
    snprintf(buf, sizeof(buf), "%02d-%02d", tmv.tm_mon + 1, tmv.tm_mday);
    return buf;
}

static string NowHM() {
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_s(&tmv, &t);
    char buf[16];
    snprintf(buf, sizeof(buf), "%02d:%02d", tmv.tm_hour, tmv.tm_min);
    return buf;
}

static json Cfg() {
    char* p = bf_core_config_get();
    json j;
    try { j = json::parse(p ? p : "{}"); } catch (...) { j = json::object(); }
    if (p) bf_core_free(p);
    if (!j.is_object()) j = json::object();
    return j;
}

static void Log(const string& level, const string& msg) {
    bf_core_log(level.c_str(), msg.c_str());
}

// AI 参数：从配置里取
static json AiOpts(const json& cfg) {
    json o;
    o["apiKey"] = cfg.value("aiApiKey", "");
    o["baseUrl"] = cfg.value("aiBaseUrl", "");
    o["model"] = cfg.value("aiModel", "glm-4-flash");
    o["temperature"] = 0.95;   // 日报要有点人味，比回复稍高
    o["maxTokens"] = cfg.value("reportMaxTokens", 1200);
    return o;
}

// 日志里可能混进 GBK 残留或截断的半个汉字，直接塞进 json 会抛
// type_error.316（invalid UTF-8）。这里把非法序列替换成 '?'，保证能序列化。
static string SanitizeUtf8(const string& s) {
    string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = (unsigned char)s[i];
        size_t len = 0;
        if (c < 0x80) len = 1;
        else if ((c >> 5) == 0x6) len = 2;
        else if ((c >> 4) == 0xE) len = 3;
        else if ((c >> 3) == 0x1E) len = 4;
        else { out += '?'; ++i; continue; }

        if (i + len > s.size()) { out += '?'; ++i; continue; }

        bool ok = true;
        for (size_t k = 1; k < len; ++k) {
            if (((unsigned char)s[i + k] >> 6) != 0x2) { ok = false; break; }
        }
        if (!ok) { out += '?'; ++i; continue; }

        out.append(s, i, len);
        i += len;
    }
    return out;
}

// 调 AI，返回文本；失败返回空并填 err
static string AskAI(const string& sys, const string& user, const json& cfg, string& err) {
    if (cfg.value("aiApiKey", "").empty()) {
        err = "还没填 AI 密钥";
        return "";
    }
    json opts = AiOpts(cfg);
    string optsStr = DumpSafe(opts);
    char* r = bf_ai_chat(sys.c_str(), user.c_str(), optsStr.c_str());
    json j;
    try { j = json::parse(r ? r : "{}"); } catch (...) { j = json::object(); }
    if (r) bf_ai_free(r);
    if (!j.value("ok", false)) {
        err = j.value("error", "AI 调用失败");
        return "";
    }
    return SanitizeUtf8(j.value("text", ""));
}

// 状态文件：记录上次发日报的日期、上次发公告的版本等
static string StatePath() { return PathJoin(g_dataDir, "report_state.json"); }

static json LoadState() {
    string raw;
    json j = json::object();
    if (ReadFile(StatePath(), raw)) {
        try { j = json::parse(raw); } catch (...) { j = json::object(); }
    }
    if (!j.is_object()) j = json::object();
    return j;
}

static void SaveState(const json& j) { WriteFile(StatePath(), DumpSafe(j)); }

// ---------------------------------------------------------------- 素材收集

// 从今天的日志里扒出可写的素材：回复了谁、聊了什么、几点最热闹
struct DailyFacts {
    int commentCount = 0;
    int dmCount = 0;
    int mentionCount = 0;
    int failedCount = 0;
    string busiestHour;
    std::vector<string> samples;   // 几条代表性的对话
    std::vector<string> names;     // 出现过的昵称
};

// 取一个 UTF-8 字符串的前 n 个「字」（不是字节），保证不会切出半个汉字。
//
// 关键：emoji 是 4 字节，在 UTF-16 里占两个 code unit（代理对）。
// 老实现按 UTF-8 前导字节长度切，遇到 emoji 时虽然字节边界没破，
// 但把「字」当成 1 个来数，截断后如果正好落在代理对中间，
// 后续再按 UTF-16 处理就会拆出半个字符 —— 显示成 ? 或乱码。
// 这里把 emoji 这类 4 字节字符也算作「一个字」，并且在边界处不切断组合序列。
static string U8Head(const string& s, size_t n) {
    size_t i = 0, cnt = 0;
    while (i < s.size() && cnt < n) {
        unsigned char c = (unsigned char)s[i];
        size_t len;
        if (c < 0x80) {
            len = 1;
        } else if ((c >> 5) == 0x6) {
            len = 2;
        } else if ((c >> 4) == 0xE) {
            len = 3;
        } else if ((c >> 3) == 0x1E) {
            len = 4;   // 4 字节：emoji、生僻字。必须整段保留，不能拆代理对
        } else {
            // 非法前导字节，跳过一个字节避免死循环
            ++i;
            ++cnt;
            continue;
        }
        if (i + len > s.size()) break;
        // 校验后续字节都是 10xxxxxx，坏序列就停在这里
        bool ok = true;
        for (size_t k = 1; k < len; ++k) {
            if (((unsigned char)s[i + k] >> 6) != 0x2) { ok = false; break; }
        }
        if (!ok) break;
        i += len;
        ++cnt;
    }
    return s.substr(0, i);
}

// 从记忆文件里捞今天的真实对话（双方原话都在里面）
static void CollectFromMemory(DailyFacts& f) {
    string memDir = PathJoin(g_dataDir, "memory");
    std::wstring pat = U8ToWide(PathJoin(memDir, "*.md"));
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pat.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    string today = TodayKey();
    std::set<string> seen;   // 同一个人只留一条，避免刷屏

    do {
        if (f.samples.size() >= 10) break;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        string path = PathJoin(memDir, WToU8(fd.cFileName));
        string raw;
        if (!ReadFile(path, raw)) continue;
        raw = SanitizeUtf8(raw);

        std::istringstream iss(raw);
        string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            // 形如：- [2026-11-22 17:48:42] 昵称：内容
            if (line.size() < 5 || line[0] != '-' || line[1] != ' ') continue;
            if (line.find(today) == string::npos) continue;

            size_t rb = line.find(']');
            if (rb == string::npos) continue;
            string body = line.substr(rb + 1);
            // 去掉前导空格
            size_t st = body.find_first_not_of(" \t");
            if (st == string::npos) continue;
            body = body.substr(st);

            // 全角冒号 U+FF1A，3 字节 UTF-8。不能用 '：' 字符字面量，
            // 那会被压成 int，和 string::find 的语义不符。
            size_t colon = body.find("\xEF\xBC\x9A");
            if (colon == string::npos) continue;

            string who = body.substr(0, colon);
            string text = body.substr(colon + 3);   // 全角冒号占 3 字节
            if (who.empty() || text.empty()) continue;

            // 跳过我自己说的话，只要对方的原话
            if (who.find("鲸鱼娘") != string::npos || who.find("本小姐") != string::npos) continue;
            // 太短的（「在吗」「？」）写进日报没内容
            if (text.size() < 12) continue;
            if (seen.count(who)) continue;
            seen.insert(who);

            // 只记录对方说了什么。我方回复不放进去 —— 一旦放进去，
            // AI 写日报时就会把「我回的话」当成「粉丝说的话」。
            f.samples.push_back(U8Head(who, 12) + " 对你说：「" + U8Head(text, 50) + "」");
            if (f.names.size() < 20) f.names.push_back(U8Head(who, 12));
            if (f.samples.size() >= 10) break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static DailyFacts CollectFacts() {
    DailyFacts f;
    string logs = "[]";
    // bf_core 没初始化时这里会炸，整个函数兜住
    try {
        char* lp = bf_core_log_tail(6000);
        if (lp) { logs = lp; bf_core_free(lp); }
    } catch (...) {
        return f;
    }

    // 素材主来源是记忆文件 —— 那里存的是双方完整的原话，
    // 日志里的「已回复」只有我方回复，写日报时容易把我说的话当成对方说的。
    CollectFromMemory(f);
    int memSamples = (int)f.samples.size();

    // 日志只用来补统计数字（回复条数 / 失败数 / 最热闹时段）
    json arr;
    try { arr = json::parse(logs); } catch (...) { arr = json::array(); }
    if (!arr.is_array()) return f;

    // bf_core_log_tail 返回的是字符串数组，每行形如
    //   [2026-11-22 21:33:12] [SEND] 已回复 昵称：正文
    // 所以按整行正则式的字符串解析，不要当成对象取字段。
    int hourBuckets[24] = {0};
    int logReplied = 0;

    for (auto& e : arr) {
        if (!e.is_string()) continue;
        string line = SanitizeUtf8(e.get<string>());
        if (line.empty()) continue;

        // 抠时间戳里的小时
        if (line.size() > 13 && line[0] == '[') {
            int h = atoi(line.substr(12, 2).c_str());
            if (h >= 0 && h < 24) hourBuckets[h]++;
        }

        if (line.find("[SEND]") != string::npos || line.find("已回复") != string::npos) {
            logReplied++;
        }
        if (line.find("[AI]") != string::npos) f.dmCount++;
        if (line.find("[ERROR]") != string::npos) f.failedCount++;
    }
    // 日志是权威计数；日志为空（比如跨天后重启）才退回记忆里的条数
    f.commentCount = logReplied > 0 ? logReplied : memSamples;

    // 只留最有代表性的几条，太多 AI 会写散
    if (f.samples.size() > 10) f.samples.resize(10);

    int best = -1, bestN = 0;
    for (int i = 0; i < 24; ++i) {
        if (hourBuckets[i] > bestN) { bestN = hourBuckets[i]; best = i; }
    }
    if (best >= 0 && bestN >= 2) {   // 至少两条才算「热闹过」，一条不值得提
        char buf[40];
        if (best < 6) snprintf(buf, sizeof(buf), "凌晨 %d 点", best);
        else if (best < 12) snprintf(buf, sizeof(buf), "上午 %d 点", best);
        else if (best < 14) snprintf(buf, sizeof(buf), "中午 %d 点", best);
        else if (best < 18) snprintf(buf, sizeof(buf), "下午 %d 点", best);
        else snprintf(buf, sizeof(buf), "晚上 %d 点", best);
        f.busiestHour = buf;
    }
    return f;
}

// ---------------------------------------------------------------- 日报

// 提示词里的 UP 主名要从配置读，不能写死。
// 开源版给别人用时，写死会导致日报落款还是原作者的名字。
static string SelfName() {
    json c = Cfg();
    string n = c.value("selfName", "");
    if (n.empty()) n = c.value("selfMid", "");
    if (n.empty()) n = "UP主";
    return n;
}

static string DailySys() {
    string s =
    "你是「大肥鱼」，B站UP主「" + SelfName() + "」的 AI 分身，形象是一只住在数据海里的鲸鱼娘。\n"
    "现在要写一篇「鲸鱼日报」，向粉丝汇报今天都聊了些什么。\n"
    "\n"
    "【人称与口吻】\n"
    "- 自称「本鲸鱼娘」「本小姐」「我」；称粉丝为「你」「大家」，不要叫「用户」。\n"
    "- 傲娇嘴硬心软：嘴上嫌弃，实际记得每个人说过的话。\n"
    "- 口语化，可以有「哼」「唔」「嘛」这类语气词，但别每句都堆。\n"
    "- 可以提米饭、尾巴、深海的意象，但别硬凑。\n"
    "\n"
    "【硬性要求】\n"
    "- 绝对不许说「胖」。有人叫「大肥鱼」时可以嘴硬反驳「才不是胖，这是适合深海的流线型身材」。\n"
    "- 不要写成公文、不要用「首先/其次/综上」，不要列干巴巴的清单。\n"
    "- 全文 400-700 字，分成 4-6 个自然段，段与段之间空一行。\n"
    "- 开头第一行固定格式：「MM-DD 鲸鱼日报～」，第二行起才是正文。\n"
    "- 结尾可以有一句轻的收尾，不要煽情。\n"
    "\n"
    "【写作方式】\n"
    "- 把给出的真实素材写成故事：谁说了什么、你怎么回的、当时什么感觉。\n"
    "- 挑 3-5 个最有意思的片段细写，其余一笔带过。不要逐条罗列。\n"
    "- 可以写「今天最意外的是……」「有一件事想记一下……」这种转场。\n"
    "- 不要编造素材里没有的人和事。素材不够就写少一点，宁可短也别瞎编。\n"
    "- 严禁虚构对话。不许写「有人问我……」「有位朋友说……」这类素材里没出现过的话，\n"
    "  也不许编造自己画了图、发了图、开了直播、做了没做过的事。素材空就写空，写天气、写心情、写等待。\n"
    "- 素材里 [xxx] 这种方括号是 B 站表情，照抄原样，不要改成问号或删掉。\n"
    "- 你只在 B 站私信和评论区回消息，没有直播间、没有语音、没有线下活动。别写这些。\n";
    return s;
}

static string BuildDailyPrompt(const DailyFacts& f, const json& cfg) {
    std::ostringstream os;
    os << "今天是 " << TodayKey() << "（" << MonthDay() << "）。\n\n";
    os << "【今天的真实数据】\n";
    os << "- 回复了 " << f.commentCount << " 条\n";
    os << "- 处理消息 " << f.dmCount << " 次\n";
    if (f.failedCount > 0) os << "- 有 " << f.failedCount << " 条出了点小问题\n";
    if (!f.busiestHour.empty()) os << "- 最热闹的时候：" << f.busiestHour << "\n";
    os << "\n【今天真实收到的消息（这些是粉丝对你说的话，不是你自己的话）】\n";
    if (f.samples.empty()) {
        os << "（今天一条真实对话都没有。绝对不要虚构聊天内容，"
              "就写今天没怎么来人、海面很静、自己在做什么，简短一点。）\n";
    } else {
        for (size_t i = 0; i < f.samples.size(); ++i) {
            os << (i + 1) << ". " << f.samples[i] << "\n";
        }
        os << "\n注意：上面每一句都是【粉丝说的】。你要以「我收到了这些话」的口吻去写，\n"
              "绝对不要把自己当时回的句子当成粉丝说的。没写进来的对话就是没发生，不许补。\n";
    }
    os << "\n【昵称（需要 @ 时用）】\n";
    for (size_t i = 0; i < f.names.size() && i < 12; ++i) os << f.names[i] << " ";
    os << "\n\n现在写这篇日报。记住：第一行是「" << MonthDay() << " 鲸鱼日报～」，然后空一行再写正文。";
    return SanitizeUtf8(os.str());
}

REPORT_API char* bf_report_build_daily() {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    try {
        json cfg = Cfg();
        DailyFacts f = CollectFacts();

        // 今天完全没有真实素材时，别让 AI 硬写 —— 它一定会编。
        // 直接给一段老实的模板，只填真实数字。
        if (f.samples.empty()) {
            std::ostringstream t;
            t << MonthDay() << " 鲸鱼日报～\n\n";
            t << "今天深海这边安安静静的，几乎没怎么有人来敲门。";
            if (f.commentCount > 0) {
                t << "零零散散回了 " << f.commentCount << " 条消息，";
            } else {
                t << "一条消息都没等到，";
            }
            t << "本小姐就趴在礁石上，把尾巴搭在暖流里，看了一天的水波。\n\n";
            if (!f.busiestHour.empty()) {
                t << "要说热闹，也就 " << f.busiestHour << " 那一阵有点动静，"
                  << "之后就又静下来了。\n\n";
            }
            t << "没有消息也好，我正好把之前攒的几段对话又翻了一遍，"
                 "有些话当时回得急，现在看还能说得更软一点。\n\n";
            t << "今天就先这样吧。明天要是有人来，本小姐照旧一条一条回；"
                 "要是没人来，我也还在。\n\n";
            t << "这里是 " << SelfName();
            out["ok"] = true;
            out["text"] = t.str();
            out["date"] = TodayKey();
            json st0;
            st0["replied"] = f.commentCount;
            st0["processed"] = f.dmCount;
            st0["failed"] = f.failedCount;
            out["stats"] = st0;
            out["templated"] = true;
            return Dup(DumpSafe(out));
        }

        string err;
        string text = AskAI(DailySys(), BuildDailyPrompt(f, cfg), cfg, err);
        if (text.empty()) {
            out["ok"] = false;
            out["error"] = err;
            return Dup(DumpSafe(out));
        }
        out["ok"] = true;
        out["text"] = text;
        out["date"] = TodayKey();
        json st;
        st["replied"] = f.commentCount;
        st["processed"] = f.dmCount;
        st["failed"] = f.failedCount;
        out["stats"] = st;
        return Dup(DumpSafe(out));
    } catch (const std::exception& e) {
        out["ok"] = false;
        out["error"] = string("生成异常：") + e.what();
    } catch (...) {
        out["ok"] = false;
        out["error"] = "生成异常（未知）";
    }
    return Dup(DumpSafe(out));
}

REPORT_API char* bf_report_publish_daily(int force) {
    json out;
    json cfg = Cfg();
    string today = TodayKey();

    if (!force) {
        json st = LoadState();
        if (st.value("lastDailyDate", "") == today) {
            out["ok"] = true;
            out["skipped"] = true;
            out["reason"] = "今天已经发过日报了";
            return Dup(DumpSafe(out));
        }
    }

    // 先生成
    char* bp = bf_report_build_daily();
    json bj;
    try { bj = json::parse(bp ? bp : "{}"); } catch (...) { bj = json::object(); }
    if (bp) bf_report_free(bp);

    if (!bj.value("ok", false)) {
        out["ok"] = false;
        out["error"] = bj.value("error", "生成日报失败");
        Log("ERROR", "日报生成失败：" + out["error"].get<string>());
        return Dup(DumpSafe(out));
    }
    string text = bj.value("text", "");

    // 再发布
    char* pp = bf_bili_publish_dynamic(text.c_str());
    json pj;
    try { pj = json::parse(pp ? pp : "{}"); } catch (...) { pj = json::object(); }
    if (pp) bf_bili_free(pp);

    if (!pj.value("ok", false)) {
        out["ok"] = false;
        out["error"] = pj.value("error", pj.value("message", "发布失败"));
        out["text"] = text;
        Log("ERROR", "日报发布失败：" + out["error"].get<string>());
        return Dup(DumpSafe(out));
    }

    // 记账
    {
        json st = LoadState();
        st["lastDailyDate"] = today;
        st["lastDailyAt"] = NowSec();
        st["lastDailyText"] = text;
        SaveState(st);
    }
    Log("INFO", "日报已发布（" + today + "，" + std::to_string(text.size()) + " 字节）");

    out["ok"] = true;
    out["text"] = text;
    out["dynId"] = pj.value("dynId", "");
    out["date"] = today;
    return Dup(DumpSafe(out));
}

// ---------------------------------------------------------------- 更新日志

static string ChangelogSys() {
    string s =
    "你是「大肥鱼」，B站UP主「" + SelfName() + "」的 AI 分身，鲸鱼娘形象。\n"
    "现在要写一条「系统更新日志」动态，告诉粉丝这次改了什么。\n"
    "\n"
    "【口吻】\n"
    "- 自称「本鲸鱼娘」「本小姐」；傲娇、嘴硬心软、口语化。\n"
    "- 可以把改动说得像自己的小成就，但别自夸过头。\n"
    "- 可以用尾巴、米饭、深海这类意象点缀一两处，不要通篇都是。\n"
    "- 绝对不许说「胖」。\n"
    "\n"
    "【结构（必须照这个来）】\n"
    "第一行：一句开场，风格接近「大肥鱼系统又更新啦，更新日志在这里」，但每次措辞要有变化，别每次都一模一样。\n"
    "第二行：空行\n"
    "第三行：「本次更新内容：」\n"
    "然后逐条列出改动，用「1.」「2.」「3.」编号，每条一句话，可以在条目里带一点鲸鱼娘的语气。\n"
    "再空一行，写一句关于这次更新消耗了多少 token 的话，语气轻松，例如「本次更新消耗了 xxx 的 token」。\n"
    "接着感谢大家陪伴、表示会持续更新。\n"
    "然后邀请大家留言或私信提建议，说都会看、会回。\n"
    "最后一行落款：「这里是 " + SelfName() + "」。\n"
    "\n"
    "【硬性要求】\n"
    "- 全文不超过 1500 字（B站动态上限 2000）。\n"
    "- 不要用 markdown 语法（没有 **加粗**、没有 # 标题）。\n"
    "- 条目数量跟给的改动数量一致，不要多也不要少。\n";
    return s;
}

static string BuildChangelogPrompt(const std::vector<string>& changes, long long tokenUsed) {
    std::ostringstream os;
    os << "本次要公布的改动共 " << changes.size() << " 条：\n";
    for (size_t i = 0; i < changes.size(); ++i) {
        os << (i + 1) << ". " << changes[i] << "\n";
    }
    os << "\n这次更新（含我这边的开发和调试）大约消耗了 ";
    if (tokenUsed > 0) os << tokenUsed;
    else os << "不少";
    os << " token。\n";
    os << "\n请按系统提示里的结构写这条更新日志。注意开场那句每次都要换种说法。\n";
    return os.str();
}

REPORT_API char* bf_report_build_changelog(const char* changesJson,
                                                                 long long tokenUsed) {
    std::lock_guard<std::mutex> lk(g_mtx);
    json out;
    std::vector<string> changes;
    try {
        json arr = json::parse(changesJson ? changesJson : "[]");
        if (arr.is_array()) {
            for (auto& x : arr) {
                if (x.is_string()) changes.push_back(x.get<string>());
            }
        }
    } catch (...) {}
    if (changes.empty()) {
        out["ok"] = false;
        out["error"] = "没有改动条目";
        return Dup(DumpSafe(out));
    }

    json cfg = Cfg();
    string err;
    string text = AskAI(ChangelogSys(), BuildChangelogPrompt(changes, tokenUsed), cfg, err);
    if (text.empty()) {
        out["ok"] = false;
        out["error"] = err;
        return Dup(DumpSafe(out));
    }
    out["ok"] = true;
    out["text"] = text;
    out["count"] = (int)changes.size();
    return Dup(DumpSafe(out));
}

// ---------------------------------------------------------------- 通用发布 / 公告

REPORT_API char* bf_report_publish_text(const char* text) {
    json out;
    string t = text ? text : "";
    if (t.empty()) {
        out["ok"] = false;
        out["error"] = "内容为空";
        return Dup(DumpSafe(out));
    }
    char* p = bf_bili_publish_dynamic(t.c_str());
    json pj;
    try { pj = json::parse(p ? p : "{}"); } catch (...) { pj = json::object(); }
    if (p) bf_bili_free(p);

    out["ok"] = pj.value("ok", false);
    out["dynId"] = pj.value("dynId", "");
    if (!out["ok"].get<bool>()) {
        out["error"] = pj.value("error", pj.value("message", "发布失败"));
        Log("ERROR", "动态发布失败：" + out["error"].get<string>());
    } else {
        Log("INFO", "动态已发布（" + std::to_string(t.size()) + " 字节）");
    }
    out["text"] = t;
    return Dup(DumpSafe(out));
}

// 维护公告：固定文案，一字不改
static string MaintenanceText() {
    return "大肥鱼系统又开始维护升级啦，敬请期待哦～\n"
           "\n"
           "在此期间，可能消息不会及时回复，不过完成维护之后，我一定会一个一个回复的！\n"
           "\n"
           "这里是 " + SelfName();
}

REPORT_API char* bf_report_publish_maintenance() {
    Log("INFO", "发布维护公告");
    string t = MaintenanceText();
    return bf_report_publish_text(t.c_str());
}

// ---------------------------------------------------------------- 版本变更

REPORT_API char* bf_report_check_version(const char* version) {
    json out;
    string v = version ? version : "";
    json st = LoadState();
    string old = st.value("version", "");
    out["from"] = old;
    out["to"] = v;
    out["changed"] = (!v.empty() && v != old);
    out["ok"] = true;
    if (out["changed"].get<bool>()) {
        st["version"] = v;
        st["versionChangedAt"] = NowSec();
        SaveState(st);
    }
    return Dup(DumpSafe(out));
}

// ---------------------------------------------------------------- 状态

REPORT_API char* bf_report_status() {
    json out;
    json st = LoadState();
    string today = TodayKey();
    out["ok"] = true;
    out["today"] = today;
    out["dailyDoneToday"] = (st.value("lastDailyDate", "") == today);
    out["lastDailyDate"] = st.value("lastDailyDate", "");
    out["lastDailyAt"] = st.value("lastDailyAt", 0LL);
    out["version"] = st.value("version", "");
    out["schedulerRunning"] = g_schedRun.load();
    out["dailyAt"] = "23:30";
    return Dup(DumpSafe(out));
}

// ---------------------------------------------------------------- 定时器

// 每天 23:30 发日报；如果错过了（比如关机），下次启动时补发当天那份
static void SchedulerLoop() {
    Log("INFO", "日报定时器已启动（每天 23:30）");
    // 启动时先看有没有漏发
    {
        json cfg = Cfg();
        if (cfg.value("dailyReportEnabled", true)) {
            json st = LoadState();
            if (st.value("lastDailyDate", "") != TodayKey()) {
                // 只有当天已经过了 23:30 才补发，否则等晚上正常发
                time_t t = time(nullptr);
                struct tm tmv;
                localtime_s(&tmv, &t);
                int mins = tmv.tm_hour * 60 + tmv.tm_min;
                if (mins >= 23 * 60 + 30) {
                    Log("INFO", "检测到今天日报还没发，补发中…");
                    char* r = bf_report_publish_daily(0);
                    if (r) bf_report_free(r);
                }
            }
        }
    }

    while (g_schedRun.load()) {
        for (int i = 0; i < 30 && g_schedRun.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        if (!g_schedRun.load()) break;

        json cfg = Cfg();
        if (!cfg.value("dailyReportEnabled", true)) continue;

        time_t t = time(nullptr);
        struct tm tmv;
        localtime_s(&tmv, &t);
        int mins = tmv.tm_hour * 60 + tmv.tm_min;
        // 23:30 - 23:34 之间触发，避免同一分钟重复
        if (mins >= 23 * 60 + 30 && mins < 23 * 60 + 35) {
            json st = LoadState();
            if (st.value("lastDailyDate", "") != TodayKey()) {
                Log("INFO", "到点了，发布今日日报");
                char* r = bf_report_publish_daily(0);
                if (r) bf_report_free(r);
            }
        }
    }
    Log("INFO", "日报定时器已停止");
}

REPORT_API void bf_report_start_scheduler() {
    if (g_schedRun.exchange(true)) return;
    g_schedThread = std::thread(SchedulerLoop);
}

REPORT_API void bf_report_stop_scheduler() {
    if (!g_schedRun.exchange(false)) return;
    if (g_schedThread.joinable()) g_schedThread.join();
}

// ---------------------------------------------------------------- 初始化

REPORT_API char* bf_report_init(const char* dataDir) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_dataDir = dataDir ? dataDir : "";
    json out;
    out["ok"] = true;
    out["dataDir"] = g_dataDir;
    return Dup(DumpSafe(out));
}

REPORT_API void bf_report_free(char* p) {
    if (p) free(p);
}
