#pragma once
// bf_bili —— B 站接口封装（WinHTTP 走 bf_net，不依赖第三方）
#if defined(_WIN32)
  #ifdef BF_BILI_EXPORTS
    #define BILI_API extern "C" __declspec(dllexport)
  #else
    #define BILI_API extern "C" __declspec(dllimport)
  #endif
#else
  #define BILI_API extern "C" __attribute__((visibility("default")))
#endif

// 初始化（传入数据目录），会加载已保存的 Cookie
BILI_API char* bf_bili_init(const char* dataDir);

// 二维码登录
BILI_API char* bf_bili_qr_generate();
BILI_API char* bf_bili_qr_poll(const char* qrcodeKey);
// Cookie 登录（传入 "SESSDATA=xx; bili_jct=yy; DedeUserID=zz"），返回登录用户信息
BILI_API char* bf_bili_login_cookie(const char* cookie);
// 当前登录状态
BILI_API char* bf_bili_status();
// 清空登录
BILI_API char* bf_bili_logout();

// 拉一轮新消息（聚合 评论回复 / @ / 私信），返回 {ok, items:[...], errors:[...]}
BILI_API char* bf_bili_fetch(int wantComment, int wantMention, int wantDm, int maxItems);

// 回评论（item 用 bf_bili_fetch 返回的 JSON 片段）
BILI_API char* bf_bili_reply_comment(const char* itemJson, const char* text);
// 发私信
BILI_API char* bf_bili_send_dm(const char* uid, const char* text);
// 把某条消息标记已读（评论 / @ 走 msgfeed，私信走 session ack）
BILI_API char* bf_bili_mark_read(const char* itemJson);

// 发一条纯文字动态（公告 / 更新日志 / 日报）
BILI_API char* bf_bili_publish_dynamic(const char* text);

BILI_API void bf_bili_free(char* p);
