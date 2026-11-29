#pragma once
// bf_report —— 日报 / 更新日志 / 维护公告
// 依赖 bf_core（配置、统计、日志、记忆）与 bf_ai（文案生成）
#if defined(_WIN32)
  #ifdef BF_REPORT_EXPORTS
    #define REPORT_API extern "C" __declspec(dllexport)
  #else
    #define REPORT_API extern "C" __declspec(dllimport)
  #endif
#else
  #define REPORT_API extern "C" __attribute__((visibility("default")))
#endif

// 初始化，传入数据目录
REPORT_API char* bf_report_init(const char* dataDir);

// 用 AI 生成一份日报草稿（不发布）。
// 返回 {ok, text, date, error}
REPORT_API char* bf_report_build_daily();

// 生成并发布日报（发布到 B 站动态）。
// force=1 时忽略「今天已经发过」的判断
REPORT_API char* bf_report_publish_daily(int force);

// 生成一份更新日志草稿（鲸鱼娘口吻，每次措辞不同）。
// changesJson: ["改动1","改动2",...]；tokenUsed: 本次更新消耗的 token 数
// 返回 {ok, text, error}
REPORT_API char* bf_report_build_changelog(const char* changesJson, long long tokenUsed);

// 发布任意内容到动态（更新日志 / 公告 / 手写内容）
// 返回 {ok, text, dynId, error}
REPORT_API char* bf_report_publish_text(const char* text);

// 维护公告：固定文案，程序更新前发布
REPORT_API char* bf_report_publish_maintenance();

// 状态：今天日报发了没、上次发布时间、下次自动发布时间
REPORT_API char* bf_report_status();

// 后台线程：每天 23:30 自动发日报，错过的下次启动补发
REPORT_API void bf_report_start_scheduler();
REPORT_API void bf_report_stop_scheduler();

// 记录一次「程序版本变更」，用于判断是否需要发维护公告
// 返回 {ok, changed:bool, from, to}
REPORT_API char* bf_report_check_version(const char* version);

REPORT_API void bf_report_free(char* p);
