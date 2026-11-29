#pragma once
// bf_net —— WinHTTP 封装（纯 C 导出，跨 DLL 传字符串）
#ifdef BF_NET_EXPORTS
#define NET_API extern "C" __declspec(dllexport)
#else
#define NET_API extern "C" __declspec(dllimport)
#endif

// headersJson 形如 {"Cookie":"...","Referer":"..."}，可为空串
// 返回 JSON: {ok,status,body,setCookie:[...],error}
NET_API char* bf_net_request(const char* method, const char* url,
                             const char* headersJson, const char* body,
                             int timeoutMs);
NET_API char* bf_net_urlencode(const char* s);
NET_API void  bf_net_free(char* p);
