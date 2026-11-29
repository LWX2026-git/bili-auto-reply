#define BF_NET_EXPORTS
#include "bf_net.h"

#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>
#include <cstdlib>
#include <cstring>

#include "json.hpp"

#pragma comment(lib, "winhttp.lib")

using nlohmann::json;

static std::wstring U8ToW(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static std::string WToU8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

static char* Dup(const std::string& s) {
    char* p = (char*)malloc(s.size() + 1);
    if (!p) return nullptr;
    memcpy(p, s.data(), s.size());
    p[s.size()] = '\0';
    return p;
}

void bf_net_free(char* p) { if (p) free(p); }

// 从原始响应头里抠出所有 Set-Cookie 的 name=value 段
static std::vector<std::string> ParseSetCookie(const std::string& raw) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t eol = raw.find("\r\n", pos);
        if (eol == std::string::npos) break;
        std::string line = raw.substr(pos, eol - pos);
        pos = eol + 2;
        if (line.size() > 11) {
            std::string lower = line;
            for (auto& c : lower) c = (char)tolower((unsigned char)c);
            if (lower.rfind("set-cookie:", 0) == 0) {
                std::string v = line.substr(11);
                while (!v.empty() && v.front() == ' ') v.erase(v.begin());
                size_t semi = v.find(';');
                if (semi != std::string::npos) v = v.substr(0, semi);
                if (!v.empty()) out.push_back(v);
            }
        }
    }
    return out;
}

char* bf_net_request(const char* method, const char* url,
                     const char* headersJson, const char* body,
                     int timeoutMs) {
    json result = {{"ok", false}, {"status", 0}, {"body", ""},
                   {"setCookie", json::array()}, {"error", ""}};

    std::string smethod = method ? method : "GET";
    std::string surl = url ? url : "";
    if (surl.empty()) { result["error"] = "empty url"; return Dup(result.dump()); }

    std::wstring wurl = U8ToW(surl);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = (DWORD)-1;
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(wurl.c_str(), (DWORD)wurl.size(), 0, &uc)) {
        result["error"] = "bad url";
        return Dup(result.dump());
    }
    std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength) path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    bool https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    INTERNET_PORT port = uc.nPort;

    HINTERNET session = WinHttpOpen(L"WhaleReply/1.0 (Windows)",
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) session = WinHttpOpen(L"WhaleReply/1.0 (Windows)",
                                        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { result["error"] = "winhttp open failed"; return Dup(result.dump()); }

    if (timeoutMs <= 0) timeoutMs = 30000;
    WinHttpSetTimeouts(session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    HINTERNET conn = WinHttpConnect(session, host.c_str(), port, 0);
    if (!conn) {
        result["error"] = "connect failed";
        WinHttpCloseHandle(session);
        return Dup(result.dump());
    }

    std::wstring wmethod = U8ToW(smethod);
    HINTERNET req = WinHttpOpenRequest(conn, wmethod.c_str(), path.c_str(), nullptr,
                                       WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       https ? WINHTTP_FLAG_SECURE : 0);
    if (!req) {
        result["error"] = "open request failed";
        WinHttpCloseHandle(conn); WinHttpCloseHandle(session);
        return Dup(result.dump());
    }

    // 默认头：模拟浏览器，避免 B 站风控
    WinHttpAddRequestHeaders(req,
        L"Accept: application/json, text/plain, */*\r\n"
        L"Accept-Language: zh-CN,zh;q=0.9\r\n",
        (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);

    if (headersJson && headersJson[0]) {
        try {
            json h = json::parse(headersJson);
            for (auto it = h.begin(); it != h.end(); ++it) {
                std::string name = it.key();
                std::string val = it.value().is_string() ? it.value().get<std::string>()
                                                         : it.value().dump();
                if (name.empty()) continue;
                std::wstring wh = U8ToW(name + ": " + val);
                WinHttpAddRequestHeaders(req, wh.c_str(), (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);
            }
        } catch (...) { /* 头写坏了就当没写 */ }
    }

    std::string bodyStr = body ? body : "";
    LPVOID bodyPtr = bodyStr.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)bodyStr.data();
    DWORD bodyLen = (DWORD)bodyStr.size();

    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, bodyPtr, bodyLen, bodyLen, 0)) {
        result["error"] = "send failed: " + std::to_string(GetLastError());
        WinHttpCloseHandle(req); WinHttpCloseHandle(conn); WinHttpCloseHandle(session);
        return Dup(result.dump());
    }
    if (!WinHttpReceiveResponse(req, nullptr)) {
        result["error"] = "recv failed: " + std::to_string(GetLastError());
        WinHttpCloseHandle(req); WinHttpCloseHandle(conn); WinHttpCloseHandle(session);
        return Dup(result.dump());
    }

    DWORD status = 0, slen = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &slen, WINHTTP_NO_HEADER_INDEX);
    result["status"] = (int)status;

    DWORD hlen = 0;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                        nullptr, &hlen, WINHTTP_NO_HEADER_INDEX);
    std::string rawHeaders;
    if (hlen > 0) {
        std::wstring wh(hlen / sizeof(wchar_t) + 1, L'\0');
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                                &wh[0], &hlen, WINHTTP_NO_HEADER_INDEX)) {
            rawHeaders = WToU8(wh.c_str());
        }
    }
    for (auto& c : ParseSetCookie(rawHeaders)) result["setCookie"].push_back(c);

    std::string out;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail) || avail == 0) break;
        std::vector<char> buf(avail);
        DWORD read = 0;
        if (!WinHttpReadData(req, buf.data(), avail, &read) || read == 0) break;
        out.append(buf.data(), read);
    }

    result["ok"] = (status >= 200 && status < 400);
    result["body"] = out;

    WinHttpCloseHandle(req);
    WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);
    return Dup(result.dump());
}

char* bf_net_urlencode(const char* s) {
    std::string in = s ? s : "";
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : in) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return Dup(out);
}
