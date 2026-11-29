#pragma once
// bf_engine —— 自动回复调度引擎（工作线程）
#if defined(_WIN32)
  #ifdef BF_ENGINE_EXPORTS
    #define ENGINE_API extern "C" __declspec(dllexport)
  #else
    #define ENGINE_API extern "C" __declspec(dllimport)
  #endif
#else
  #define ENGINE_API extern "C" __attribute__((visibility("default")))
#endif

// 日志回调：level = INFO / WARN / ERROR / SEND / SKIP / AI
typedef void (*BF_LOG_CB)(const char* level, const char* msg);
// 状态回调：每次轮询结束后推一份状态 JSON 给界面
typedef void (*BF_STATE_CB)(const char* stateJson);

ENGINE_API char* bf_engine_start(BF_LOG_CB logCb, BF_STATE_CB stateCb);
ENGINE_API char* bf_engine_stop();
ENGINE_API char* bf_engine_status();
// 立即跑一轮（不管轮询计时器）
ENGINE_API char* bf_engine_tick_once();
// 只预览：拉取待回消息 + 生成草稿，但不发送
ENGINE_API char* bf_engine_preview();
ENGINE_API void  bf_engine_free(char* p);
