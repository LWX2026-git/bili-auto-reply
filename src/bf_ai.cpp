#define BF_AI_EXPORTS
#include "bf_ai.h"
#include "bf_net.h"

#include <string>
#include <vector>
#include <cstdlib>
#include <cstring>

#include "json.hpp"

using nlohmann::json;
using std::string;

static char* Dup(const string& s) {
    char* p = (char*)malloc(s.size() + 1);
    if (!p) return nullptr;
    memcpy(p, s.data(), s.size());
    p[s.size()] = '\0';
    return p;
}
void bf_ai_free(char* p) { if (p) free(p); }

char* bf_ai_chat(const char* systemPrompt, const char* userPrompt, const char* optsJson) {
    json out;
    out["ok"] = false;
    out["text"] = "";
    out["error"] = "";

    json opts;
    try { opts = json::parse(optsJson ? optsJson : "{}"); } catch (...) { opts = json::object(); }

    string apiKey = opts.value("apiKey", "");
    string baseUrl = opts.value("baseUrl", "");
    string model = opts.value("model", "glm-4-flash");
    double temp = opts.value("temperature", 0.85);
    int maxTokens = opts.value("maxTokens", 400);

    if (apiKey.empty()) {
        out["error"] = "还没有填 API 密钥（在设置 → AI 里填 zai 的 Key）";
        return Dup(out.dump());
    }
    if (baseUrl.empty()) baseUrl = "";

    json body;
    body["model"] = model;
    body["messages"] = json::array({
        {{"role", "system"}, {"content", systemPrompt ? systemPrompt : ""}},
        {{"role", "user"}, {"content", userPrompt ? userPrompt : ""}},
    });
    body["temperature"] = temp;
    body["max_tokens"] = maxTokens;
    body["stream"] = false;

    json headers;
    headers["Authorization"] = "Bearer " + apiKey;
    headers["Content-Type"] = "application/json";
    headers["Accept"] = "application/json";
    headers["User-Agent"] = "WhaleReply/1.0";

    char* raw = bf_net_request("POST", baseUrl.c_str(), headers.dump().c_str(),
                               body.dump().c_str(), 60000);
    if (!raw) {
        out["error"] = "请求没有返回";
        return Dup(out.dump());
    }
    json r;
    try { r = json::parse(raw); } catch (...) { r = json::object(); }
    bf_net_free(raw);

    int status = r.value("status", 0);
    string rawBody = r.value("body", "");
    out["status"] = status;
    out["raw"] = rawBody;

    if (!r.value("ok", false)) {
        out["error"] = "HTTP " + std::to_string(status) +
                       (r.value("error", "").empty() ? "" : "：" + r.value("error", ""));
        // 尽量把 API 的错误说明透出来
        try {
            json ej = json::parse(rawBody);
            if (ej.contains("error") && ej["error"].is_object())
                out["error"] = "HTTP " + std::to_string(status) + "：" +
                               ej["error"].value("message", "");
            else if (ej.contains("message"))
                out["error"] = "HTTP " + std::to_string(status) + "：" + ej.value("message", "");
        } catch (...) {}
        if (status == 401 || status == 403)
            out["needKey"] = true;
        return Dup(out.dump());
    }

    json j;
    try { j = json::parse(rawBody); } catch (...) {
        out["error"] = "返回不是 JSON";
        return Dup(out.dump());
    }
    if (j.contains("error") && !j["error"].is_null()) {
        out["error"] = j["error"].is_object() ? j["error"].value("message", "API 报错")
                                              : j["error"].dump();
        return Dup(out.dump());
    }
    if (!j.contains("choices") || !j["choices"].is_array() || j["choices"].empty()) {
        out["error"] = "返回里没有 choices";
        return Dup(out.dump());
    }
    string text;
    try {
        text = j["choices"][0]["message"]["content"].get<string>();
    } catch (...) {
        out["error"] = "取不到回复正文";
        return Dup(out.dump());
    }
    out["ok"] = true;
    out["text"] = text;
    if (j.contains("usage")) out["usage"] = j["usage"];
    return Dup(out.dump());
}

char* bf_ai_ping(const char* optsJson) {
    return bf_ai_chat("你是一个连通性测试助手，只回一个词。", "请只回复两个字：收到", optsJson);
}
