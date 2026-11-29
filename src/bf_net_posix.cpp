// bf_net_posix.cpp —— Linux/macOS 版网络层（libcurl 实现）
//
// 和 bf_net.cpp（WinHTTP 版）导出完全相同的接口，业务层不用改一行。
// 编译：
//   g++ -std=c++17 -O2 -fPIC -shared -o libbf_net.so bf_net_posix.cpp \
//       -lcurl -DBF_NET_EXPORTS
//
// 依赖：libcurl 开发包
//   Debian/Ubuntu:  apt install libcurl4-openssl-dev
//   RHEL/CentOS:    yum install libcurl-devel
//   macOS:          brew install curl

#include <curl/curl.h>

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "bf_net.h"

// ---------------------------------------------------------------- 工具

static char* Dup(const std::string& s) {
    char* p = (char*)malloc(s.size() + 1);
    if (!p) return nullptr;
    memcpy(p, s.c_str(), s.size() + 1);
    return p;
}

extern "C" void bf_net_free(char* p) {
    if (p) free(p);
}

// libcurl 全局初始化只做一次，且要保证线程安全
static void EnsureCurlInit() {
    static std::once_flag flag;
    std::call_once(flag, []() { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

// ---------------------------------------------------------------- JSON 处理
//
// 这里不引第三方 json 库，只做够用的事：
//   1. 解析请求头对象（扁平结构，值为字符串）
//   2. 拼装返回的 JSON（只负责转义字符串）

static std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 32);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    // 控制字符转成 \u00XX
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    // 高位字节原样保留（调用方传进来的已是 UTF-8）
                    out += (char)c;
                }
        }
    }
    return out;
}

// 极简 JSON 对象解析：只认 {"k":"v","k2":"v2"} 这种扁平结构。
// 够处理请求头，不追求通用性。
static std::vector<std::pair<std::string, std::string>>
ParseFlatObject(const std::string& s) {
    std::vector<std::pair<std::string, std::string>> out;
    size_t i = 0, n = s.size();
    auto skipWs = [&]() { while (i < n && isspace((unsigned char)s[i])) ++i; };

    skipWs();
    if (i >= n || s[i] != '{') return out;
    ++i;

    auto readString = [&](std::string& dst) -> bool {
        skipWs();
        if (i >= n || s[i] != '"') return false;
        ++i;
        dst.clear();
        while (i < n) {
            char c = s[i];
            if (c == '\\' && i + 1 < n) {
                char e = s[i + 1];
                switch (e) {
                    case '"':  dst += '"';  break;
                    case '\\': dst += '\\'; break;
                    case '/':  dst += '/';  break;
                    case 'b':  dst += '\b'; break;
                    case 'f':  dst += '\f'; break;
                    case 'n':  dst += '\n'; break;
                    case 'r':  dst += '\r'; break;
                    case 't':  dst += '\t'; break;
                    case 'u': {
                        // 只处理 BMP，够用了
                        if (i + 5 < n) {
                            unsigned cp = 0;
                            for (int k = 2; k <= 5; ++k) {
                                char h = s[i + k];
                                cp <<= 4;
                                if (h >= '0' && h <= '9') cp |= (h - '0');
                                else if (h >= 'a' && h <= 'f') cp |= (h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') cp |= (h - 'A' + 10);
                            }
                            // UTF-8 编码
                            if (cp < 0x80) {
                                dst += (char)cp;
                            } else if (cp < 0x800) {
                                dst += (char)(0xC0 | (cp >> 6));
                                dst += (char)(0x80 | (cp & 0x3F));
                            } else {
                                dst += (char)(0xE0 | (cp >> 12));
                                dst += (char)(0x80 | ((cp >> 6) & 0x3F));
                                dst += (char)(0x80 | (cp & 0x3F));
                            }
                            i += 4;
                        }
                        break;
                    }
                    default: dst += e; break;
                }
                i += 2;
            } else if (c == '"') {
                ++i;
                return true;
            } else {
                dst += c;
                ++i;
            }
        }
        return false;
    };

    while (i < n) {
        skipWs();
        if (i >= n || s[i] == '}') break;

        std::string key, val;
        if (!readString(key)) break;
        skipWs();
        if (i < n && s[i] == ':') ++i;

        skipWs();
        if (i < n && s[i] == '"') {
            readString(val);
        } else {
            // 非字符串值（数字/布尔/null）原样取到逗号或右括号
            size_t start = i;
            while (i < n && s[i] != ',' && s[i] != '}') ++i;
            val = s.substr(start, i - start);
            // 去尾部空白
            while (!val.empty() && isspace((unsigned char)val.back())) val.pop_back();
        }
        out.emplace_back(key, val);

        skipWs();
        if (i < n && s[i] == ',') { ++i; continue; }
        break;
    }
    return out;
}

// ---------------------------------------------------------------- curl 回调

struct RespBuf {
    std::string body;
    std::vector<std::string> setCookies;
};

static size_t WriteBody(void* ptr, size_t sz, size_t nm, void* ud) {
    auto* b = static_cast<RespBuf*>(ud);
    b->body.append(static_cast<char*>(ptr), sz * nm);
    return sz * nm;
}

static size_t WriteHeader(char* ptr, size_t sz, size_t nm, void* ud) {
    auto* b = static_cast<RespBuf*>(ud);
    size_t len = sz * nm;
    std::string line(ptr, len);

    // 只关心 Set-Cookie
    const char* k = "set-cookie:";
    if (line.size() > 11) {
        std::string low = line.substr(0, 11);
        for (auto& c : low) c = (char)tolower((unsigned char)c);
        if (low == k) {
            std::string v = line.substr(11);
            // 去掉首尾空白和结尾 CRLF
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
            while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();
            if (!v.empty()) b->setCookies.push_back(v);
        }
    }
    return len;
}

// ---------------------------------------------------------------- 主接口

extern "C" char* bf_net_request(const char* method, const char* url,
                                const char* headersJson, const char* body,
                                int timeoutMs) {
    EnsureCurlInit();

    std::string m = method ? method : "GET";
    std::string u = url ? url : "";
    std::string bd = body ? body : "";

    RespBuf buf;
    CURL* h = curl_easy_init();
    if (!h) {
        std::string j = "{\"ok\":false,\"error\":\"curl_easy_init 失败\"}";
        return Dup(j);
    }

    curl_easy_setopt(h, CURLOPT_URL, u.c_str());
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, WriteBody);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, WriteHeader);
    curl_easy_setopt(h, CURLOPT_HEADERDATA, &buf);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    // B站/OpenAI 都需要 TLS，别校验证书路径（系统 CA 一般够）
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 2L);
    // 有些站点对 HTTP/2 支持不好，强制 1.1 更稳
    curl_easy_setopt(h, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);

    int t = timeoutMs > 0 ? timeoutMs : 20000;
    curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, (long)t);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, (long)(t < 10000 ? t : 10000));

    // User-Agent：不带这个 B站会拒
    curl_easy_setopt(h, CURLOPT_USERAGENT,
                     "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 "
                     "(KHTML, like Gecko) Chrome/120.0 Safari/537.36");

    struct curl_slist* hdrs = nullptr;
    std::string hjson = headersJson ? headersJson : "";
    if (!hjson.empty()) {
        for (auto& kv : ParseFlatObject(hjson)) {
            if (kv.first.empty()) continue;
            std::string line = kv.first + ": " + kv.second;
            hdrs = curl_slist_append(hdrs, line.c_str());
        }
    }

    if (m == "POST" || m == "PUT" || m == "PATCH") {
        curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, m.c_str());
        curl_easy_setopt(h, CURLOPT_POSTFIELDS, bd.c_str());
        curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE, (long)bd.size());
        // 默认按 JSON 发，调用方一般也传 JSON
        if (!hjson.empty()) {
            bool hasCt = false;
            for (auto& kv : ParseFlatObject(hjson)) {
                std::string low = kv.first;
                for (auto& c : low) c = (char)tolower((unsigned char)c);
                if (low == "content-type") { hasCt = true; break; }
            }
            if (!hasCt) hdrs = curl_slist_append(hdrs, "Content-Type: application/json");
        } else {
            hdrs = curl_slist_append(hdrs, "Content-Type: application/json");
        }
    } else if (m == "DELETE") {
        curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, "DELETE");
    }

    if (hdrs) curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdrs);

    CURLcode rc = curl_easy_perform(h);

    long status = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);

    std::string err;
    if (rc != CURLE_OK) err = curl_easy_strerror(rc);

    curl_slist_free_all(hdrs);
    curl_easy_cleanup(h);

    // 拼返回 JSON，字段和 WinHTTP 版保持一致
    std::string out = "{";
    out += "\"ok\":";
    out += (rc == CURLE_OK) ? "true" : "false";
    out += ",\"status\":";
    out += std::to_string(status);
    out += ",\"body\":\"";
    out += JsonEscape(buf.body);
    out += "\"";
    if (!buf.setCookies.empty()) {
        out += ",\"setCookie\":[";
        for (size_t i = 0; i < buf.setCookies.size(); ++i) {
            if (i) out += ",";
            out += "\"" + JsonEscape(buf.setCookies[i]) + "\"";
        }
        out += "]";
    }
    if (!err.empty()) {
        out += ",\"error\":\"" + JsonEscape(err) + "\"";
    }
    out += "}";
    return Dup(out);
}

extern "C" char* bf_net_urlencode(const char* s) {
    if (!s) return Dup("");
    EnsureCurlInit();
    CURL* h = curl_easy_init();
    if (!h) return Dup("");
    char* e = curl_easy_escape(h, s, 0);
    std::string r = e ? e : "";
    if (e) curl_free(e);
    curl_easy_cleanup(h);
    return Dup(r);
}
