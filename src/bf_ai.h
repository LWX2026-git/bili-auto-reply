#pragma once
// bf_ai —— zai（智谱 glm）对话封装
#if defined(_WIN32)
  #ifdef BF_AI_EXPORTS
    #define AI_API extern "C" __declspec(dllexport)
  #else
    #define AI_API extern "C" __declspec(dllimport)
  #endif
#else
  #define AI_API extern "C" __attribute__((visibility("default")))
#endif

// optsJson: {apiKey, baseUrl, model, temperature, maxTokens}
// 返回 {ok, text, error, raw}
AI_API char* bf_ai_chat(const char* systemPrompt, const char* userPrompt, const char* optsJson);
// 测试连通性：发一句 ping
AI_API char* bf_ai_ping(const char* optsJson);
AI_API void  bf_ai_free(char* p);
