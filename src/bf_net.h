#pragma once
// bf_net —— 网络层封装（纯 C 导出，跨 DLL 传字符串）
//
// Windows 用 WinHTTP（bf_net.cpp），Linux/macOS 用 libcurl（bf_net_posix.cpp）。
// 两边导出完全相同的接口，业务层不用关心底层。

#if defined(_WIN32)
  #ifdef BF_NET_EXPORTS
    #define NET_API extern "C" __declspec(dllexport)
  #else
    #define NET_API extern "C" __declspec(dllimport)
  #endif
#else
  // Linux/macOS：默认可见性即可，静态链接时也无所谓
  #define NET_API extern "C" __attribute__((visibility("default")))
#endif

// headersJson 形如 {"Cookie":"...","Referer":"..."}，可为空串
// 返回 JSON: {ok,status,body,setCookie:[...],error}
NET_API char* bf_net_request(const char* method, const char* url,
                             const char* headersJson, const char* body,
                             int timeoutMs);
NET_API char* bf_net_urlencode(const char* s);
NET_API void  bf_net_free(char* p);
