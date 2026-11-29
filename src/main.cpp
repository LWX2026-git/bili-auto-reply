// 鲸鱼娘 · B站消息自动回复 —— WebView2 宿主
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>
#include <string>
#include <exception>
#include <cstdlib>
#include <vector>
#include <map>
#include <mutex>
#include <thread>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "json.hpp"
#include "bf_core.h"
#include "bf_bili.h"
#include "bf_ai.h"
#include "bf_engine.h"
#include "bf_report.h"

// 每次改了功能就把这里 +1，程序启动时检测到变化会自动发维护公告
#define BF_APP_VERSION "1.4.1"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "WebView2Loader.dll.lib")

using namespace Microsoft::WRL;
using nlohmann::json;
using std::string;

static const wchar_t* kClassName = L"WhaleReplyMainWnd";
static const wchar_t* kTitle = L"鲸鱼娘 · B站消息自动回复";

static HWND g_hwnd = nullptr;
static ComPtr<ICoreWebView2Controller> g_controller;
static ComPtr<ICoreWebView2> g_webview;
static string g_dataDir;
static string g_uiDir;
static string g_exeDir;
static bool g_maximized = false;
static RECT g_restoreRect{};

static void Boot(const string& msg);

// 自定义消息：把引擎线程的回调搬到 UI 线程
#define WM_APP_LOG   (WM_APP + 1)
#define WM_APP_STATE (WM_APP + 2)

static string WToU8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
static std::wstring U8ToW(const string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static string DirOf(const string& path) {
    size_t p = path.find_last_of("\\/");
    if (p == string::npos) return ".";
    return path.substr(0, p);
}

static string ExePathU8() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return WToU8(std::wstring(buf, n));
}

// ---------------------------------------------------------------- 推消息给前端

static void PostToWeb(const string& jsMessage) {
    if (!g_webview) return;
    g_webview->PostWebMessageAsJson(U8ToW(jsMessage).c_str());
}

// 引擎线程调用（必须转投到 UI 线程）
static void __stdcall OnEngineLog(const char* level, const char* msg) {
    if (!g_hwnd) return;
    string* payload = new string();
    json j;
    j["type"] = "log";
    j["level"] = level ? level : "INFO";
    j["msg"] = msg ? msg : "";
    *payload = j.dump();
    PostMessageW(g_hwnd, WM_APP_LOG, 0, (LPARAM)payload);
}

static void __stdcall OnEngineState(const char* stateJson) {
    if (!g_hwnd) return;
    string* payload = new string();
    json j;
    j["type"] = "state";
    try { j["data"] = json::parse(stateJson ? stateJson : "{}"); }
    catch (...) { j["data"] = json::object(); }
    *payload = j.dump();
    PostMessageW(g_hwnd, WM_APP_STATE, 0, (LPARAM)payload);
}

// ---------------------------------------------------------------- 把 char* 包成 json

static json TakeJson(char* p, bool freeWithBili = false) {
    json j;
    if (!p) return json::object();
    try { j = json::parse(p); } catch (...) { j = json::object(); }
    if (freeWithBili) bf_bili_free(p);
    else bf_core_free(p);
    return j;
}

// ---------------------------------------------------------------- 方法分发

static string DataDirFile(const string& name) {
    return g_dataDir + "\\" + name;
}

static json HandleMethod(const string& method, const json& p) {
    json out;
    out["ok"] = true;

    if (method == "app.init") {
        out["config"] = TakeJson(bf_core_config_get());
        out["dataDir"] = g_dataDir;
        out["exeDir"] = g_exeDir;
        out["autostart"] = bf_core_autostart_query() != 0;
        out["status"] = TakeJson(bf_bili_status(), true);
        // 前端靠 status.signedIn 决定进主界面还是留登录页，这里记一笔，
        // 否则「为什么还在登录页」只能靠猜。
        {
            bool signedIn = out["status"].is_object() &&
                            out["status"].value("signedIn", false);
            string uname = out["status"].is_object()
                               ? out["status"].value("uname", string())
                               : string();
            string line = string("界面已加载，桥接正常 signedIn=") + (signedIn ? "1" : "0") +
                          (uname.empty() ? "" : " uname=" + uname);
            bf_core_log("INFO", line.c_str());
        }
        out["engine"] = TakeJson(bf_engine_status());
        out["stats"] = TakeJson(bf_core_stats());
        out["logs"] = TakeJson(bf_core_log_tail(200));
        out["report"] = TakeJson(bf_report_status());

        // 版本变了说明程序刚更新过——发一条维护公告（由用户在设置里决定是否自动）
        {
            json vj = TakeJson(bf_report_check_version(BF_APP_VERSION), true);
            out["version"] = BF_APP_VERSION;
            out["versionChanged"] = vj.value("changed", false);
            if (vj.value("changed", false)) {
                string vline = string("检测到版本变更：") +
                               vj.value("from", string("(空)")) + " → " + BF_APP_VERSION;
                bf_core_log("INFO", vline.c_str());
                bool autoAnnounce = out["config"].is_object() &&
                                    out["config"].value("autoMaintenanceAnnounce", true);
                if (autoAnnounce) {
                    json r = TakeJson(bf_report_publish_maintenance(), true);
                    out["maintenancePublished"] = r.value("ok", false);
                    if (r.value("ok", false)) {
                        bf_core_log("INFO", "维护公告已发布");
                    } else {
                        string eline = "维护公告发布失败：" + r.value("error", string("未知"));
                        bf_core_log("ERROR", eline.c_str());
                    }
                }
            }
        }

        // 日报定时器（每天 23:30，错过则启动补发）
        bf_report_start_scheduler();
        return out;
    }

    if (method == "cfg.get") {
        out["config"] = TakeJson(bf_core_config_get());
        out["sensitiveCount"] =
            out["config"].is_object() ? out["config"].value("sensitiveCount", 0) : 0;
        return out;
    }
    if (method == "cfg.set") {
        out["config"] = TakeJson(bf_core_config_set(p.dump().c_str()));
        return out;
    }
    if (method == "cfg.reset") {
        out["config"] = TakeJson(bf_core_config_reset());
        return out;
    }

    if (method == "bili.qr") {
        out = TakeJson(bf_bili_qr_generate(), true);
        return out;
    }
    if (method == "bili.poll") {
        out = TakeJson(bf_bili_qr_poll(p.value("key", "").c_str()), true);
        if (out.value("state", "") == "ok") {
            json patch;
            patch["signedIn"] = true;
            patch["selfMid"] = out.value("mid", 0LL);
            patch["selfName"] = out.value("uname", "");
            patch["selfFace"] = out.value("face", "");
            bf_core_config_set(patch.dump().c_str());
        }
        return out;
    }
    if (method == "bili.loginCookie") {
        out = TakeJson(bf_bili_login_cookie(p.value("cookie", "").c_str()), true);
        if (out.value("ok", false)) {
            json patch;
            patch["signedIn"] = true;
            patch["selfMid"] = out.value("mid", 0LL);
            patch["selfName"] = out.value("uname", "");
            patch["selfFace"] = out.value("face", "");
            bf_core_config_set(patch.dump().c_str());
        }
        return out;
    }
    if (method == "bili.status") {
        return TakeJson(bf_bili_status(), true);
    }
    if (method == "bili.logout") {
        out = TakeJson(bf_bili_logout(), true);
        json patch;
        patch["signedIn"] = false;
        patch["selfMid"] = 0;
        patch["selfName"] = "";
        patch["selfFace"] = "";
        bf_core_config_set(patch.dump().c_str());
        return out;
    }
    if (method == "bili.fetch") {
        return TakeJson(bf_bili_fetch(p.value("comment", 1), p.value("mention", 1),
                                      p.value("dm", 1), p.value("max", 10)), true);
    }

    if (method == "engine.start") {
        return TakeJson(bf_engine_start(OnEngineLog, OnEngineState));
    }
    if (method == "engine.stop") {
        return TakeJson(bf_engine_stop());
    }
    if (method == "engine.status") {
        return TakeJson(bf_engine_status());
    }
    if (method == "engine.tick") {
        return TakeJson(bf_engine_tick_once());
    }
    if (method == "engine.preview") {
        return TakeJson(bf_engine_preview());
    }

    if (method == "log.tail") {
        out["lines"] = TakeJson(bf_core_log_tail(p.value("n", 300)));
        return out;
    }
    if (method == "log.files") {
        out["files"] = TakeJson(bf_core_log_files());
        return out;
    }

    if (method == "mem.list") {
        out["items"] = TakeJson(bf_core_memory_list());
        return out;
    }
    if (method == "mem.get") {
        char* m = bf_core_memory_get(p.value("key", "").c_str(), p.value("turns", 200));
        out["text"] = m ? m : "";
        if (m) bf_core_free(m);
        return out;
    }

    if (method == "sens.list") {
        out["words"] = TakeJson(bf_core_sensitive_list());
        return out;
    }
    if (method == "sens.add") {
        out["words"] = TakeJson(bf_core_sensitive_add(p.value("word", "").c_str()));
        return out;
    }
    if (method == "sens.remove") {
        out["words"] = TakeJson(bf_core_sensitive_remove(p.value("word", "").c_str()));
        return out;
    }
    if (method == "sens.test") {
        out = TakeJson(bf_core_sanitize(p.value("text", "").c_str(), p.value("maxLen", 480)));
        return out;
    }

    if (method == "ai.ping") {
        json cfg = TakeJson(bf_core_config_get());
        json opts;
        opts["apiKey"] = cfg.value("aiApiKey", "");
        opts["baseUrl"] = cfg.value("aiBaseUrl", "");
        opts["model"] = cfg.value("aiModel", "glm-4-flash");
        opts["maxTokens"] = 32;
        return TakeJson(bf_ai_ping(opts.dump().c_str()), false);
    }

    // ---- 日报 / 更新日志 / 公告 ----
    if (method == "report.status") {
        return TakeJson(bf_report_status());
    }
    if (method == "report.buildDaily") {
        return TakeJson(bf_report_build_daily());
    }
    if (method == "report.publishDaily") {
        return TakeJson(bf_report_publish_daily(p.value("force", 0)));
    }
    if (method == "report.buildChangelog") {
        json changes = p.value("changes", json::array());
        return TakeJson(bf_report_build_changelog(changes.dump().c_str(),
                                                  p.value("tokenUsed", 0LL)));
    }
    if (method == "report.publishText") {
        return TakeJson(bf_report_publish_text(p.value("text", "").c_str()));
    }
    if (method == "report.publishMaintenance") {
        return TakeJson(bf_report_publish_maintenance());
    }

    if (method == "autostart.set") {
        out = TakeJson(bf_core_autostart(p.value("enable", 0)));
        return out;
    }
    if (method == "autostart.get") {
        out["enabled"] = bf_core_autostart_query() != 0;
        return out;
    }

    if (method == "shell.open") {
        string what = p.value("what", "");
        string path;
        if (what == "data") path = g_dataDir;
        else if (what == "log") path = g_dataDir + "\\logs";
        else if (what == "mem") path = g_dataDir + "\\memory";
        else if (what == "exe") path = g_exeDir;
        else path = g_dataDir;
        ShellExecuteW(nullptr, L"open", U8ToW(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        out["path"] = path;
        return out;
    }

    if (method == "win.min") {
        ShowWindow(g_hwnd, SW_MINIMIZE);
        return out;
    }
    if (method == "win.max") {
        if (IsZoomed(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
        else ShowWindow(g_hwnd, SW_MAXIMIZE);
        return out;
    }
    if (method == "win.close") {
        PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
        return out;
    }
    if (method == "win.drag") {
        ReleaseCapture();
        SendMessageW(g_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return out;
    }

    out["ok"] = false;
    out["error"] = "未知方法：" + method;
    return out;
}

// ---------------------------------------------------------------- WebView2 消息

static void OnWebMessage(const string& raw) {
    json req;
    try { req = json::parse(raw); } catch (...) { return; }
    // get_WebMessageAsJson 对字符串消息会再包一层引号（"{\"id\":...}"），
    // 这里必须剥掉，否则 req 是 string，下面的 .value() 会抛 type_error.306，
    // 而抛在 try 外面就被 COM 回调的 catch(...) 吞掉，前端只能干等 120 秒超时。
    if (req.is_string()) {
        try { req = json::parse(req.get<string>()); } catch (...) { return; }
    }
    if (!req.is_object()) return;

    string id = req.value("id", "");
    string method = req.value("method", "");
    json params = req.value("params", json::object());
    if (method.empty()) return;

    json resp;
    resp["id"] = id;
    resp["type"] = "resp";
    try {
        json r = HandleMethod(method, params);
        // r 不一定是对象（app.init 之类返回字符串），直接 .value() 会抛 type_error.306，
        // 而异常穿过 COM 回调会变成 0xc0000409 fastfail。
        resp["ok"] = r.is_object() ? r.value("ok", true) : true;
        // 必须把 error 一起带出去。以前只传 ok 不传 error，
        // 前端拿到 ok:false 却读不到原因，只能显示「未知错误」——
        // 真实原因（比如「Cookie 无效或已过期」）就这样被吞掉了。
        if (r.is_object()) {
            if (r.contains("error")) resp["error"] = r["error"];
            else if (!resp["ok"].get<bool>()) {
                // 业务层只给了 ok:false 没给原因，兜一个能看懂的
                resp["error"] = r.value("message", string("操作失败（未提供原因）"));
            }
        }
        resp["data"] = r;
    } catch (const std::exception& e) {
        resp["ok"] = false;
        resp["error"] = e.what();
    } catch (...) {
        resp["ok"] = false;
        resp["error"] = "内部错误";
    }
    PostToWeb(resp.dump());
}

// ---------------------------------------------------------------- 窗口

static void ApplyDarkTitleBar(HWND hwnd) {
    BOOL dark = TRUE;
    // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE (Win10 2004+)
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));
    // 圆角（Win11；Win10 会静默失败，不影响）
    int corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
}

static LRESULT HitTest(HWND hwnd, int x, int y) {
    RECT rc;
    GetWindowRect(hwnd, &rc);
    const int border = 6;
    bool left = x < rc.left + border;
    bool right = x >= rc.right - border;
    bool top = y < rc.top + border;
    bool bottom = y >= rc.bottom - border;
    if (top && left) return HTTOPLEFT;
    if (top && right) return HTTOPRIGHT;
    if (bottom && left) return HTBOTTOMLEFT;
    if (bottom && right) return HTBOTTOMRIGHT;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
    if (top) return HTTOP;
    if (bottom) return HTBOTTOM;
    return HTCLIENT;
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCCALCSIZE:
        if (wp == TRUE) {
            // 去掉系统标题栏，保留 WS_THICKFRAME 的缩放能力
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        LRESULT hit = DefWindowProcW(hwnd, msg, wp, lp);
        if (hit != HTCLIENT) return hit;
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        return HitTest(hwnd, pt.x, pt.y);
    }
    case WM_GETMINMAXINFO: {
        auto* mmi = (MINMAXINFO*)lp;
        mmi->ptMinTrackSize.x = 980;
        mmi->ptMinTrackSize.y = 640;
        return 0;
    }
    case WM_APP_LOG:
    case WM_APP_STATE: {
        string* payload = (string*)lp;
        if (payload) {
            PostToWeb(*payload);
            delete payload;
        }
        return 0;
    }
    case WM_SIZE: {
        if (g_controller) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            g_controller->put_Bounds(rc);
        }
        return 0;
    }
    case WM_ERASEBKGND: {
        // 自绘底色，避免白闪
        HDC dc = (HDC)wp;
        RECT rc;
        GetClientRect(hwnd, &rc);
        HBRUSH b = CreateSolidBrush(RGB(11, 15, 25));
        FillRect(dc, &rc, b);
        DeleteObject(b);
        return 1;
    }
    case WM_DESTROY: {
        bf_engine_stop();
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------- WebView2 初始化

static void InitWebView(HWND hwnd) {
    // WebView2 的用户数据目录必须放在 %LOCALAPPDATA%，不能放在 exe 旁边。
    // 放在 Documents 下时 renderer 进程的沙箱写不进去，会被直接回收，
    // 表现就是环境创建成功、导航却永远不完成（白屏）。
    // WebView2 的用户数据目录放在 data 目录下。
    // 注意：不能放到 %LOCALAPPDATA% —— 本机沙箱会拒绝在那里建目录（err=5），
    // 浏览器进程随之无法创建 profile 锁文件，直接中止，表现就是白屏。
    string udf = g_dataDir + "\\webview";
    {
        std::wstring wparent = U8ToW(g_dataDir);
        CreateDirectoryW(wparent.c_str(), nullptr);
        if (!CreateDirectoryW(U8ToW(udf).c_str(), nullptr) &&
            GetLastError() != ERROR_ALREADY_EXISTS) {
            Boot("udf mkdir failed err=" + std::to_string((long)GetLastError()));
        }
    }
    std::wstring wudf = U8ToW(udf);
    Boot("udf=" + udf);

    // 不传任何自定义浏览器参数：默认参数在这台机器上是唯一验证可用的组合。
    auto handler = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [hwnd, wudf](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (FAILED(hr) || !env) {
                Boot("CreateEnv FAILED hr=" + std::to_string((long)hr));
                MessageBoxW(hwnd, L"WebView2 运行时初始化失败。\n请确认已安装 Microsoft Edge WebView2 Runtime。",
                            L"启动失败", MB_ICONERROR);
                return hr;
            }
            Boot("env ready");
            env->CreateCoreWebView2Controller(hwnd,
                Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                    [hwnd](HRESULT hr2, ICoreWebView2Controller* ctrl) -> HRESULT {
                        if (FAILED(hr2) || !ctrl) {
                            Boot("CreateController FAILED hr=" + std::to_string((long)hr2));
                            return hr2;
                        }
                        Boot("controller ready");
                        g_controller = ctrl;
                        g_controller->get_CoreWebView2(&g_webview);
                        if (!g_webview) return E_FAIL;

                        RECT rc;
                        GetClientRect(hwnd, &rc);
                        g_controller->put_Bounds(rc);

                        // 深色背景 + 关掉默认右键菜单里的多余项
                        ComPtr<ICoreWebView2Settings> settings;
                        if (SUCCEEDED(g_webview->get_Settings(&settings)) && settings) {
                            settings->put_AreDefaultContextMenusEnabled(FALSE);
                            settings->put_IsStatusBarEnabled(FALSE);
                            settings->put_AreDevToolsEnabled(TRUE);
                            settings->put_IsZoomControlEnabled(FALSE);
                        }
                        // 背景色（避免加载时白闪）
                        ComPtr<ICoreWebView2Controller2> c2;
                        if (SUCCEEDED(g_controller.As(&c2)) && c2) {
                            COREWEBVIEW2_COLOR bg{255, 11, 15, 25};
                            c2->put_DefaultBackgroundColor(bg);
                        }

                        // 把 ui 目录映射成虚拟域名，绕开 file:// 的限制
                        bool mapped = false;
                        ComPtr<ICoreWebView2_3> wv3;
                        if (SUCCEEDED(g_webview.As(&wv3)) && wv3) {
                            HRESULT mhr = wv3->SetVirtualHostNameToFolderMapping(
                                L"app.whale.local", U8ToW(g_uiDir).c_str(),
                                COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
                            mapped = SUCCEEDED(mhr);
                            Boot(string("vhost map hr=") + std::to_string((long)mhr) +
                                 " mapped=" + (mapped ? "1" : "0"));
                        } else {
                            Boot("ICoreWebView2_3 unavailable, fallback to file://");
                        }

                        EventRegistrationToken tok;
                        g_webview->add_WebMessageReceived(
                            Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                    LPWSTR raw = nullptr;
                                    if (SUCCEEDED(args->get_WebMessageAsJson(&raw)) && raw) {
                                        // 异常绝不能穿过 COM 边界，否则就是 0xc0000409
                                        try { OnWebMessage(WToU8(raw)); } catch (...) {}
                                        CoTaskMemFree(raw);
                                    }
                                    return S_OK;
                                }).Get(), &tok);

                        // 导航完成 / 失败都要记一笔，否则页面空白时无从查起
                        EventRegistrationToken tokNav;
                        g_webview->add_NavigationCompleted(
                            Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                [](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                                    BOOL ok = FALSE;
                                    args->get_IsSuccess(&ok);
                                    COREWEBVIEW2_WEB_ERROR_STATUS st = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                                    args->get_WebErrorStatus(&st);
                                    Boot(string("nav completed ok=") + (ok ? "1" : "0") +
                                         " status=" + std::to_string((int)st));
                                    return S_OK;
                                }).Get(), &tokNav);

                        g_webview->AddScriptToExecuteOnDocumentCreated(
                            L"try{window.chrome.webview.postMessage({id:'boot',method:'app.init',params:{}});}catch(e){}",
                            nullptr);

                        // 走 vhost 映射：有正常同源来源，fetch/模块都能用
                        g_webview->Navigate(L"https://app.whale.local/index.html");
                        Boot("navigate requested (vhost)");
                        return S_OK;
                    }).Get());
            return S_OK;
        });

    CreateCoreWebView2EnvironmentWithOptions(nullptr, wudf.c_str(), nullptr, handler.Get());
}

// ---------------------------------------------------------------- 入口

// 启动期诊断日志：闪退时能看出卡在哪一步
static void Boot(const string& msg) {
    // 崩溃可能发生在 g_dataDir 赋值前，这里自己兜底找路径
    string base = g_dataDir;
    if (base.empty()) {
        base = DirOf(ExePathU8()) + "\\data";
        CreateDirectoryW(U8ToW(base).c_str(), nullptr);
    }
    string p = base + "\\boot.log";
    FILE* f = nullptr;
    fopen_s(&f, p.c_str(), "a");
    if (!f) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f, "[%02d:%02d:%02d] %s\n", st.wHour, st.wMinute, st.wSecond, msg.c_str());
    fclose(f);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    // 0xc0000409 是 fastfail，会绕过 SetUnhandledExceptionFilter。
    // 先把 terminate 抓住，把 C++ 异常的 what() 落盘。
    std::set_terminate([] {
        Boot("TERMINATE: std::terminate called");
        try {
            auto ep = std::current_exception();
            if (ep) std::rethrow_exception(ep);
        } catch (const std::exception& e) {
            Boot(string("TERMINATE what: ") + e.what());
        } catch (...) {
            Boot("TERMINATE unknown exception type");
        }
        Boot("TERMINATE: flushing and aborting");
        _Exit(3);
    });
    _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*,
                                      unsigned int, uintptr_t) {
        Boot("INVALID PARAMETER HANDLER");
    });

    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* ep) -> LONG {
        char buf[512];
        sprintf_s(buf, "CRASH code=0x%08X addr=%p",
                  ep->ExceptionRecord->ExceptionCode,
                  ep->ExceptionRecord->ExceptionAddress);
        Boot(buf);
        if (ep->ExceptionRecord->ExceptionCode == 0xC0000409) {
            sprintf_s(buf, "  fastfail subcode=%llu",
                      (unsigned long long)ep->ExceptionRecord->ExceptionInformation[0]);
            Boot(buf);
        }
        return EXCEPTION_EXECUTE_HANDLER;
    });

    string exe = ExePathU8();
    g_exeDir = DirOf(exe);
    g_uiDir = g_exeDir + "\\ui";
    g_dataDir = g_exeDir + "\\data";
    Boot("=== start, exe=" + exe);
    Boot("uiDir=" + g_uiDir);

    // 数据目录写不了（比如放在 Program Files）就退到 %LOCALAPPDATA%
    {
        std::wstring probe = U8ToW(g_dataDir);
        CreateDirectoryW(probe.c_str(), nullptr);
        std::wstring testFile = probe + L"\\_w.tmp";
        HANDLE h = CreateFileW(testFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            wchar_t* appdata = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &appdata))) {
                g_dataDir = WToU8(appdata) + "\\WhaleReply";
                CoTaskMemFree(appdata);
                CreateDirectoryW(U8ToW(g_dataDir).c_str(), nullptr);
            }
        } else {
            CloseHandle(h);
            DeleteFileW(testFile.c_str());
        }
    }

    // 初始化各模块
    Boot("core.init");
    bf_core_free(bf_core_init(g_dataDir.c_str()));
    Boot("bili.init");
    bf_bili_free(bf_bili_init(g_dataDir.c_str()));
    Boot("report.init");
    bf_report_free(bf_report_init(g_dataDir.c_str()));
    Boot("config.set dataDir");
    // 把数据目录写进配置，方便日志里看到
    {
        json patch;
        patch["dataDir"] = g_dataDir;
        bf_core_free(bf_core_config_set(patch.dump().c_str()));
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(11, 15, 25));
    wc.lpszClassName = kClassName;
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    if (!RegisterClassExW(&wc)) {
        Boot("RegisterClassExW FAILED err=" + std::to_string(GetLastError()));
        return 1;
    }
    Boot("class registered");

    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int w = sw * 78 / 100, h = sh * 80 / 100;
    if (w < 1100) w = 1100;
    if (h < 720) h = 720;
    int x = (sw - w) / 2, y = (sh - h) / 2;

    // 注意：必须是 WS_OVERLAPPEDWINDOW。WS_POPUP 窗口调
    // CreateCoreWebView2Controller 会返回 ERROR_BUSY(0x800700AA)。
    g_hwnd = CreateWindowExW(
        0, kClassName, kTitle,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        x, y, w, h, nullptr, nullptr, hInst, nullptr);

    if (!g_hwnd) {
        Boot("CreateWindowExW FAILED err=" + std::to_string(GetLastError()));
        return 1;
    }
    Boot("window created");

    ApplyDarkTitleBar(g_hwnd);
    ShowWindow(g_hwnd, SW_SHOW);
    UpdateWindow(g_hwnd);
    Boot("window shown");

    InitWebView(g_hwnd);
    Boot("webview init requested");

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    bf_engine_stop();
    bf_report_stop_scheduler();
    if (g_controller) g_controller->Close();
    g_webview.Reset();
    g_controller.Reset();
    CoUninitialize();
    return 0;
}
