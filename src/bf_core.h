#pragma once
// bf_core —— 配置 / 日志 / 记忆 / 敏感词 / 统计
#if defined(_WIN32)
  #ifdef BF_CORE_EXPORTS
    #define CORE_API extern "C" __declspec(dllexport)
  #else
    #define CORE_API extern "C" __declspec(dllimport)
  #endif
#else
  #define CORE_API extern "C" __attribute__((visibility("default")))
#endif

CORE_API char* bf_core_init(const char* dataDir);
CORE_API char* bf_core_data_dir();
CORE_API char* bf_core_config_get();
CORE_API char* bf_core_config_set(const char* patchJson);
CORE_API char* bf_core_config_reset();
CORE_API void  bf_core_log(const char* level, const char* msg);
CORE_API char* bf_core_log_tail(int n);
CORE_API char* bf_core_log_files();
CORE_API char* bf_core_sanitize(const char* text, int maxLen);
CORE_API char* bf_core_memory_get(const char* key, int maxTurns);
CORE_API char* bf_core_memory_append(const char* key, const char* who, const char* text);
CORE_API char* bf_core_memory_list();
CORE_API char* bf_core_seen_load();
CORE_API char* bf_core_seen_add(const char* id);
CORE_API char* bf_core_stats();
CORE_API void  bf_core_stats_bump(const char* key, int delta);
CORE_API char* bf_core_autostart(int enable);
CORE_API int   bf_core_autostart_query();
CORE_API char* bf_core_sensitive_list();
CORE_API char* bf_core_sensitive_add(const char* word);
CORE_API char* bf_core_sensitive_remove(const char* word);
CORE_API void  bf_core_free(char* p);
