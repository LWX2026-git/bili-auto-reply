#pragma once
// ============================================================================
// bf_win32_posix.h —— 让业务层在 Linux / macOS 上编译的 Win32 兼容层
//
// 设计原则：
//   1. Windows 上这个头文件等于 <windows.h>，不改变任何现有行为。
//   2. POSIX 上补齐 bf_*.cpp 实际用到的那些 API 和类型，让源码一行不用改。
//   3. 只实现真正被调用的部分，不做完整 Win32 模拟。
//
// 用法：在每个用到 Win32 的 .cpp 顶部
//   #include "bf_win32_posix.h"
// 而不是直接 #include <windows.h>。
//
// 覆盖的 API（按实际调用点统计）：
//   CreateFileW / ReadFile / WriteFile / CloseHandle / GetFileSizeEx
//   FindFirstFileW / FindNextFileW / FindClose
//   GetFileAttributesW / CreateDirectoryW / DeleteFileW / RemoveDirectoryW
//   GetLocalTime / GetSystemTime / GetSystemTimeAsFileTime / FileTimeToSystemTime
//   WideCharToMultiByte / MultiByteToWideChar
//   GetModuleFileNameW / GetLastError / SetLastError
//   RegOpenKeyExW / RegQueryValueExW / RegSetValueExW / RegDeleteValueW / RegCloseKey
//   ShellExecuteW / CoInitializeEx
// ============================================================================

#ifdef _WIN32

// ---------------- Windows：直接用真的 ----------------
#include <windows.h>
#include <string>

namespace bfposix {
// Windows 上这些辅助函数用系统实现
inline std::wstring Utf8ToWide(const std::string& s);
inline std::string WideToUtf8(const std::wstring& w);
}  // namespace bfposix

#else  // ====================================================================
// ---------------- POSIX：自己实现 ----------------
// ====================================================================

#include <dirent.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

// ---------------------------------------------------------------- 基础类型
typedef int BOOL;
typedef unsigned long DWORD;
typedef long LONG;
typedef unsigned char BYTE;
typedef void* HANDLE;
typedef void* HKEY;
typedef void* HWND;
typedef void* HINSTANCE;
typedef const wchar_t* LPCWSTR;
typedef wchar_t* LPWSTR;
typedef unsigned long long ULONGLONG;
typedef long long LONGLONG;

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

#define MAX_PATH 260
#define CP_UTF8 65001

// ---------------------------------------------------------------- 常量
#define GENERIC_READ    0x80000000u
#define GENERIC_WRITE   0x40000000u
#define FILE_APPEND_DATA 0x0004u
#define FILE_SHARE_READ  0x00000001u
#define FILE_SHARE_WRITE 0x00000002u

#define CREATE_ALWAYS    2
#define CREATE_NEW       1
#define OPEN_EXISTING    3
#define OPEN_ALWAYS      4
#define TRUNCATE_EXISTING 5

#define FILE_ATTRIBUTE_NORMAL     0x00000080u
#define FILE_ATTRIBUTE_DIRECTORY  0x00000010u
#define FILE_ATTRIBUTE_TEMPORARY  0x00000100u
#define INVALID_FILE_ATTRIBUTES   0xFFFFFFFFu

#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)

#define ERROR_SUCCESS 0L
#define ERROR_FILE_NOT_FOUND 2L
#define ERROR_ACCESS_DENIED  5L

#define HKEY_CURRENT_USER ((HKEY)(intptr_t)1)
#define HKEY_LOCAL_MACHINE ((HKEY)(intptr_t)2)
#define KEY_QUERY_VALUE 0x0001
#define KEY_SET_VALUE   0x0002
#define KEY_READ        0x0001
#define KEY_WRITE       0x0002
#define REG_SZ 1

#define MOVEFILE_REPLACE_EXISTING 0x1
#define SW_SHOWNORMAL 1
#define SW_HIDE 0
#define COINIT_APARTMENTTHREADED 0x2
#define COINIT_DISABLE_OLE1DDE   0x4

// ---------------------------------------------------------------- 结构体

struct SYSTEMTIME {
    unsigned short wYear;
    unsigned short wMonth;
    unsigned short wDayOfWeek;
    unsigned short wDay;
    unsigned short wHour;
    unsigned short wMinute;
    unsigned short wSecond;
    unsigned short wMilliseconds;
};

struct FILETIME {
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
};

union LARGE_INTEGER {
    struct {
        DWORD LowPart;
        LONG HighPart;
    };
    long long QuadPart;
};

union ULARGE_INTEGER {
    struct {
        DWORD LowPart;
        DWORD HighPart;
    };              // 匿名结构，让 now.LowPart 直接可用（Win32 就是这么定义的）
    unsigned long long QuadPart;
};

struct GUID {
    unsigned long  Data1;
    unsigned short Data2;
    unsigned short Data3;
    unsigned char  Data4[8];
};

struct WIN32_FIND_DATAW {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    wchar_t cFileName[MAX_PATH];
    wchar_t cAlternateFileName[16];
};

// ---------------------------------------------------------------- 宽窄转换
//
// Linux 上 wchar_t 是 4 字节（UTF-32），Windows 上是 2 字节（UTF-16）。
// 业务层全程用 std::wstring 传路径，所以这里在 Linux 侧按 UTF-32 处理。

namespace bfposix {

// UTF-32 码点 → UTF-8
inline std::string WideToUtf8(const std::wstring& w) {
    std::string out;
    out.reserve(w.size() * 3);
    for (size_t i = 0; i < w.size(); ++i) {
        unsigned int cp = (unsigned int)(wchar_t)w[i];

        // 如果传进来的是 UTF-16 代理对（有些调用方可能这么干），合并成码点
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < w.size()) {
            unsigned int lo = (unsigned int)(wchar_t)w[i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                ++i;
            }
        }

        if (cp < 0x80) {
            out += (char)cp;
        } else if (cp < 0x800) {
            out += (char)(0xC0 | (cp >> 6));
            out += (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += (char)(0xE0 | (cp >> 12));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        } else {
            out += (char)(0xF0 | (cp >> 18));
            out += (char)(0x80 | ((cp >> 12) & 0x3F));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        }
    }
    return out;
}

// UTF-8 → UTF-32（wchar_t）
inline std::wstring Utf8ToWide(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        unsigned int cp = 0;
        int extra = 0;

        if (c < 0x80) {
            cp = c;
        } else if ((c & 0xE0) == 0xC0) {
            cp = c & 0x1F;
            extra = 1;
        } else if ((c & 0xF0) == 0xE0) {
            cp = c & 0x0F;
            extra = 2;
        } else if ((c & 0xF8) == 0xF0) {
            cp = c & 0x07;
            extra = 3;
        } else {
            // 非法字节，跳过
            ++i;
            continue;
        }

        if (i + extra >= n) break;   // 截断，丢弃
        for (int k = 1; k <= extra; ++k) {
            unsigned char cc = (unsigned char)s[i + k];
            if ((cc & 0xC0) != 0x80) { cp = 0xFFFD; break; }
            cp = (cp << 6) | (cc & 0x3F);
        }
        i += extra + 1;
        out += (wchar_t)cp;
    }
    return out;
}

// ---------------------------------------------------------------- 错误码
inline DWORD& LastErrorRef() {
    static thread_local DWORD err = 0;
    return err;
}

// ---------------------------------------------------------------- 路径工具

// 把 Windows 风格的反斜杠统一成正斜杠。
// 上层代码（bf_core/bf_bili/bf_report）在 Windows 上习惯用 '\\' 拼路径，
// 到了 Linux 必须归一，否则会创建出名字里带反斜杠的文件（data\logs）。
//
// 注意：本函数只在非 Windows 分支编译（见文件顶部 #ifdef _WIN32），
// Windows 上路径本来就是反斜杠，不需要归一。
inline std::string ToPosix(const std::string& p) {
    std::string s = p;
    for (auto& c : s) if (c == '\\') c = '/';
    return s;
}

inline std::string PathDir(const std::string& p) {
    size_t k = p.find_last_of('/');
    if (k == std::string::npos) return ".";
    if (k == 0) return "/";
    return p.substr(0, k);
}

inline std::string PathBase(const std::string& p) {
    size_t k = p.find_last_of('/');
    return (k == std::string::npos) ? p : p.substr(k + 1);
}

// 通配符匹配：支持 * 和 ?
inline bool WildcardMatch(const std::string& pattern, const std::string& name) {
    return fnmatch(pattern.c_str(), name.c_str(), 0) == 0;
}

// ---------------------------------------------------------------- 目录枚举句柄
//
// FindFirstFileW 返回的 HANDLE 指向这个结构。
struct FindState {
    DIR* dir = nullptr;
    std::string pattern;   // 只要文件名部分
    std::string dirPath;
    bool first = true;
};

// 递归建目录（CreateDirectoryW 只建一级，但调用方经常需要多级）
inline bool MakeDirs(const std::string& path) {
    if (path.empty()) return false;
    std::string cur;
    size_t i = 0;
    if (path[0] == '/') { cur = "/"; i = 1; }
    while (i <= path.size()) {
        size_t k = path.find('/', i);
        if (k == std::string::npos) k = path.size();
        if (k > i) {
            if (cur.size() > 1 || (cur.size() == 1 && cur[0] != '/')) cur += "/";
            cur += path.substr(i, k - i);
            ::mkdir(cur.c_str(), 0755);
        }
        i = k + 1;
    }
    struct stat st;
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// ---------------------------------------------------------------- 注册表模拟
//
// 存成一个简单的 key=value 文件，位置 $HOME/.config/bigfish/registry.conf
// 只支持 bf_core 用到的「一个字符串值」读写。

inline std::string RegistryPath() {
    const char* home = getenv("HOME");
    if (!home || !*home) home = "/tmp";
    return std::string(home) + "/.config/bigfish/registry.conf";
}

inline std::vector<std::pair<std::string, std::string>> RegistryLoad() {
    std::vector<std::pair<std::string, std::string>> out;
    FILE* f = fopen(RegistryPath().c_str(), "r");
    if (!f) return out;
    char line[4096];
    while (fgets(line, sizeof(line), f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        out.emplace_back(s.substr(0, eq), s.substr(eq + 1));
    }
    fclose(f);
    return out;
}

inline void RegistrySave(const std::vector<std::pair<std::string, std::string>>& kv) {
    std::string p = RegistryPath();
    MakeDirs(PathDir(p));
    FILE* f = fopen(p.c_str(), "w");
    if (!f) return;
    for (auto& it : kv) fprintf(f, "%s=%s\n", it.first.c_str(), it.second.c_str());
    fclose(f);
}

}  // namespace bfposix

// ---------------------------------------------------------------- API 实现

inline DWORD GetLastError() { return bfposix::LastErrorRef(); }
inline void SetLastError(DWORD e) { bfposix::LastErrorRef() = e; }

// --- 文件 ---

inline HANDLE CreateFileW(const wchar_t* path, DWORD access, DWORD share,
                          void* sa, DWORD disposition, DWORD flags, HANDLE tmpl) {
    (void)share; (void)sa; (void)flags; (void)tmpl;
    std::string p = bfposix::ToPosix(bfposix::WideToUtf8(path ? path : L""));
    if (p.empty()) { SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE; }

    int flagsOpen = 0;
    switch (disposition) {
        case CREATE_ALWAYS:      flagsOpen = O_CREAT | O_WRONLY | O_TRUNC; break;
        case CREATE_NEW:         flagsOpen = O_CREAT | O_WRONLY | O_EXCL;  break;
        case OPEN_EXISTING:      flagsOpen = O_RDONLY; break;
        case OPEN_ALWAYS:        flagsOpen = O_CREAT | O_WRONLY | O_APPEND; break;
        case TRUNCATE_EXISTING:  flagsOpen = O_WRONLY | O_TRUNC; break;
        default:                 flagsOpen = O_RDONLY; break;
    }
    // 追加写
    if (disposition == OPEN_ALWAYS && (access & FILE_APPEND_DATA)) {
        flagsOpen = O_CREAT | O_WRONLY | O_APPEND;
    }
    // 只读打开但要求写权限的情况
    if (disposition == OPEN_EXISTING && (access & GENERIC_WRITE)) {
        flagsOpen = O_WRONLY;
    }

    int fd = ::open(p.c_str(), flagsOpen, 0644);
    if (fd < 0) {
        SetLastError(errno == EACCES ? ERROR_ACCESS_DENIED : ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    // fd 0 会和 stdin 冲突，挪一个
    if (fd == 0) {
        int nfd = ::dup(fd);
        ::close(fd);
        fd = nfd;
    }
    return (HANDLE)(intptr_t)(fd + 1);   // +1 让句柄永不为 0
}

inline BOOL ReadFile(HANDLE h, void* buf, DWORD toRead, DWORD* read, void* ov) {
    (void)ov;
    if (h == INVALID_HANDLE_VALUE || !h) { SetLastError(ERROR_FILE_NOT_FOUND); return FALSE; }
    int fd = (int)(intptr_t)h - 1;
    ssize_t r = ::read(fd, buf, toRead);
    if (r < 0) { SetLastError(ERROR_FILE_NOT_FOUND); return FALSE; }
    if (read) *read = (DWORD)r;
    return TRUE;
}

inline BOOL WriteFile(HANDLE h, const void* buf, DWORD toWrite, DWORD* written, void* ov) {
    (void)ov;
    if (h == INVALID_HANDLE_VALUE || !h) { SetLastError(ERROR_FILE_NOT_FOUND); return FALSE; }
    int fd = (int)(intptr_t)h - 1;
    ssize_t w = ::write(fd, buf, toWrite);
    if (w < 0) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (written) *written = (DWORD)w;
    return TRUE;
}

inline BOOL CloseHandle(HANDLE h) {
    if (h == INVALID_HANDLE_VALUE || !h) return FALSE;
    int fd = (int)(intptr_t)h - 1;
    ::close(fd);
    return TRUE;
}

inline BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER* sz) {
    if (h == INVALID_HANDLE_VALUE || !h || !sz) return FALSE;
    int fd = (int)(intptr_t)h - 1;
    struct stat st;
    if (::fstat(fd, &st) != 0) return FALSE;
    sz->QuadPart = (long long)st.st_size;
    return TRUE;
}

inline DWORD GetFileAttributesW(const wchar_t* path) {
    std::string p = bfposix::ToPosix(bfposix::WideToUtf8(path ? path : L""));
    struct stat st;
    if (::stat(p.c_str(), &st) != 0) return INVALID_FILE_ATTRIBUTES;
    DWORD a = FILE_ATTRIBUTE_NORMAL;
    if (S_ISDIR(st.st_mode)) a |= FILE_ATTRIBUTE_DIRECTORY;
    return a;
}

inline BOOL CreateDirectoryW(const wchar_t* path, void* sa) {
    (void)sa;
    std::string p = bfposix::ToPosix(bfposix::WideToUtf8(path ? path : L""));
    if (p.empty()) return FALSE;
    // 调用方经常传多级路径，这里直接递归建
    return bfposix::MakeDirs(p) ? TRUE : FALSE;
}

inline BOOL DeleteFileW(const wchar_t* path) {
    std::string p = bfposix::ToPosix(bfposix::WideToUtf8(path ? path : L""));
    return ::unlink(p.c_str()) == 0 ? TRUE : FALSE;
}

inline BOOL RemoveDirectoryW(const wchar_t* path) {
    std::string p = bfposix::ToPosix(bfposix::WideToUtf8(path ? path : L""));
    return ::rmdir(p.c_str()) == 0 ? TRUE : FALSE;
}

inline BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags) {
    (void)flags;
    std::string a = bfposix::ToPosix(bfposix::WideToUtf8(from ? from : L""));
    std::string b = bfposix::ToPosix(bfposix::WideToUtf8(to ? to : L""));
    return ::rename(a.c_str(), b.c_str()) == 0 ? TRUE : FALSE;
}

// --- 目录枚举 ---

// 前置声明：FindFirstFileW 内部要用到 FindNextFileW
inline BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW* fd);

inline HANDLE FindFirstFileW(const wchar_t* pattern, WIN32_FIND_DATAW* fd) {
    if (!pattern || !fd) { SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE; }

    std::string pat = bfposix::ToPosix(bfposix::WideToUtf8(pattern));
    // 拆出目录和文件名通配符
    std::string dirPath = bfposix::PathDir(pat);
    std::string namePat = bfposix::PathBase(pat);
    if (namePat.empty()) namePat = "*";
    // Windows 习惯用反斜杠，统一成 /
    for (auto& c : dirPath) if (c == '\\') c = '/';

    DIR* d = ::opendir(dirPath.c_str());
    if (!d) { SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE; }

    auto* st = new bfposix::FindState();
    st->dir = d;
    st->pattern = namePat;
    st->dirPath = dirPath;
    st->first = true;

    HANDLE h = (HANDLE)st;
    // 立刻取第一个匹配项
    if (!FindNextFileW(h, fd)) {
        ::closedir(d);
        delete st;
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    return h;
}

inline BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW* fd) {
    if (!h || h == INVALID_HANDLE_VALUE || !fd) return FALSE;
    auto* st = static_cast<bfposix::FindState*>(h);

    while (true) {
        struct dirent* e = ::readdir(st->dir);
        if (!e) return FALSE;

        std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        if (!bfposix::WildcardMatch(st->pattern, name)) continue;

        std::string full = st->dirPath + "/" + name;
        struct stat sb;
        if (::stat(full.c_str(), &sb) != 0) continue;

        memset(fd, 0, sizeof(*fd));
        fd->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        if (S_ISDIR(sb.st_mode)) fd->dwFileAttributes |= FILE_ATTRIBUTE_DIRECTORY;
        fd->nFileSizeLow = (DWORD)(sb.st_size & 0xFFFFFFFF);
        fd->nFileSizeHigh = (DWORD)((unsigned long long)sb.st_size >> 32);

        // ftLastWriteTime 用 100ns 为单位（从 1601 起），这里近似转换
        unsigned long long secs = (unsigned long long)sb.st_mtime;
        unsigned long long ft = (secs + 11644473600ULL) * 10000000ULL;
        fd->ftLastWriteTime.dwLowDateTime = (DWORD)(ft & 0xFFFFFFFF);
        fd->ftLastWriteTime.dwHighDateTime = (DWORD)(ft >> 32);

        // 文件名（UTF-32）
        std::wstring wname = bfposix::Utf8ToWide(name);
        size_t cp = wname.size() < (MAX_PATH - 1) ? wname.size() : (MAX_PATH - 1);
        memcpy(fd->cFileName, wname.data(), cp * sizeof(wchar_t));
        fd->cFileName[cp] = 0;

        return TRUE;
    }
}

inline BOOL FindClose(HANDLE h) {
    if (!h || h == INVALID_HANDLE_VALUE) return FALSE;
    auto* st = static_cast<bfposix::FindState*>(h);
    if (st->dir) ::closedir(st->dir);
    delete st;
    return TRUE;
}

// --- 时间 ---

inline void GetLocalTime(SYSTEMTIME* st) {
    if (!st) return;
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    st->wYear = (unsigned short)(tmv.tm_year + 1900);
    st->wMonth = (unsigned short)(tmv.tm_mon + 1);
    st->wDayOfWeek = (unsigned short)tmv.tm_wday;
    st->wDay = (unsigned short)tmv.tm_mday;
    st->wHour = (unsigned short)tmv.tm_hour;
    st->wMinute = (unsigned short)tmv.tm_min;
    st->wSecond = (unsigned short)tmv.tm_sec;
    st->wMilliseconds = 0;
}

inline void GetSystemTime(SYSTEMTIME* st) {
    if (!st) return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tmv;
    gmtime_r(&ts.tv_sec, &tmv);
    st->wYear = (unsigned short)(tmv.tm_year + 1900);
    st->wMonth = (unsigned short)(tmv.tm_mon + 1);
    st->wDayOfWeek = (unsigned short)tmv.tm_wday;
    st->wDay = (unsigned short)tmv.tm_mday;
    st->wHour = (unsigned short)tmv.tm_hour;
    st->wMinute = (unsigned short)tmv.tm_min;
    st->wSecond = (unsigned short)tmv.tm_sec;
    st->wMilliseconds = (unsigned short)(ts.tv_nsec / 1000000);
}

inline void GetSystemTimeAsFileTime(FILETIME* ft) {
    if (!ft) return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    unsigned long long t = ((unsigned long long)ts.tv_sec + 11644473600ULL) * 10000000ULL
                           + (unsigned long long)(ts.tv_nsec / 100);
    ft->dwLowDateTime = (DWORD)(t & 0xFFFFFFFF);
    ft->dwHighDateTime = (DWORD)(t >> 32);
}

inline BOOL FileTimeToSystemTime(const FILETIME* ft, SYSTEMTIME* st) {
    if (!ft || !st) return FALSE;
    unsigned long long t = ((unsigned long long)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
    time_t secs = (time_t)(t / 10000000ULL) - 11644473600LL;
    struct tm tmv;
    gmtime_r(&secs, &tmv);
    st->wYear = (unsigned short)(tmv.tm_year + 1900);
    st->wMonth = (unsigned short)(tmv.tm_mon + 1);
    st->wDayOfWeek = (unsigned short)tmv.tm_wday;
    st->wDay = (unsigned short)tmv.tm_mday;
    st->wHour = (unsigned short)tmv.tm_hour;
    st->wMinute = (unsigned short)tmv.tm_min;
    st->wSecond = (unsigned short)tmv.tm_sec;
    st->wMilliseconds = (unsigned short)((t / 10000ULL) % 1000);
    return TRUE;
}

inline void Sleep(DWORD ms) { usleep(ms * 1000); }
inline DWORD GetTickCount() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (DWORD)(ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL);
}

// --- 编码转换 ---

inline int WideCharToMultiByte(unsigned int cp, DWORD flags, const wchar_t* src, int srcLen,
                               char* dst, int dstLen, const char* defChar, BOOL* used) {
    (void)cp; (void)flags; (void)defChar; (void)used;
    if (!src) return 0;
    std::wstring w = srcLen < 0 ? std::wstring(src) : std::wstring(src, (size_t)srcLen);
    std::string u = bfposix::WideToUtf8(w);
    if (dst && dstLen > 0) {
        int n = (int)u.size() < dstLen ? (int)u.size() : dstLen;
        memcpy(dst, u.data(), (size_t)n);
        return n;
    }
    return (int)u.size();
}

inline int MultiByteToWideChar(unsigned int cp, DWORD flags, const char* src, int srcLen,
                               wchar_t* dst, int dstLen) {
    (void)cp; (void)flags;
    if (!src) return 0;
    std::string s = srcLen < 0 ? std::string(src) : std::string(src, (size_t)srcLen);
    std::wstring w = bfposix::Utf8ToWide(s);
    if (dst && dstLen > 0) {
        int n = (int)w.size() < dstLen ? (int)w.size() : dstLen;
        memcpy(dst, w.data(), (size_t)n * sizeof(wchar_t));
        return n;
    }
    return (int)w.size();
}

// --- 模块路径 ---

inline DWORD GetModuleFileNameW(HANDLE mod, wchar_t* buf, DWORD size) {
    (void)mod;
    if (!buf || size == 0) return 0;
    char tmp[4096];
    ssize_t n = ::readlink("/proc/self/exe", tmp, sizeof(tmp) - 1);
    if (n <= 0) {
        // macOS 用 _NSGetExecutablePath，这里退化到 argv[0] 不可靠，就返回空
        buf[0] = 0;
        return 0;
    }
    tmp[n] = 0;
    std::wstring w = bfposix::Utf8ToWide(std::string(tmp));
    DWORD cp = (DWORD)(w.size() < size - 1 ? w.size() : size - 1);
    memcpy(buf, w.data(), cp * sizeof(wchar_t));
    buf[cp] = 0;
    return cp;
}

// --- 注册表（模拟）---

inline LONG RegOpenKeyExW(HKEY root, const wchar_t* sub, DWORD opt, DWORD access, HKEY* out) {
    (void)root; (void)sub; (void)opt; (void)access;
    // 只有一个假键，直接给个非空句柄
    if (out) *out = (HKEY)(intptr_t)1;
    return ERROR_SUCCESS;
}

inline LONG RegCloseKey(HKEY k) { (void)k; return ERROR_SUCCESS; }

inline LONG RegQueryValueExW(HKEY k, const wchar_t* name, DWORD* reserved, DWORD* type,
                             BYTE* data, DWORD* cbData) {
    (void)k; (void)reserved;
    std::string key = bfposix::WideToUtf8(name ? name : L"");
    for (auto& it : bfposix::RegistryLoad()) {
        if (it.first != key) continue;
        std::wstring w = bfposix::Utf8ToWide(it.second);
        DWORD need = (DWORD)((w.size() + 1) * sizeof(wchar_t));
        if (type) *type = REG_SZ;
        if (data && cbData && *cbData >= need) {
            memcpy(data, w.c_str(), need);
            *cbData = need;
            return ERROR_SUCCESS;
        }
        if (cbData) *cbData = need;
        return ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

inline LONG RegSetValueExW(HKEY k, const wchar_t* name, DWORD reserved, DWORD type,
                           const BYTE* data, DWORD cbData) {
    (void)k; (void)reserved; (void)type;
    std::string key = bfposix::WideToUtf8(name ? name : L"");
    std::wstring w((const wchar_t*)data, cbData / sizeof(wchar_t));
    while (!w.empty() && w.back() == 0) w.pop_back();
    std::string val = bfposix::WideToUtf8(w);

    auto kv = bfposix::RegistryLoad();
    bool found = false;
    for (auto& it : kv) {
        if (it.first == key) { it.second = val; found = true; break; }
    }
    if (!found) kv.emplace_back(key, val);
    bfposix::RegistrySave(kv);
    return ERROR_SUCCESS;
}

inline LONG RegDeleteValueW(HKEY k, const wchar_t* name) {
    (void)k;
    std::string key = bfposix::WideToUtf8(name ? name : L"");
    auto kv = bfposix::RegistryLoad();
    std::vector<std::pair<std::string, std::string>> keep;
    for (auto& it : kv) if (it.first != key) keep.push_back(it);
    bfposix::RegistrySave(keep);
    return ERROR_SUCCESS;
}

// --- 其他 no-op ---

inline HINSTANCE ShellExecuteW(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, int) {
    return (HINSTANCE)(intptr_t)1;
}
inline LONG CoInitializeEx(void* p, DWORD f) { (void)p; (void)f; return 0; }

inline void CoCreateGuid(GUID* g) {
    if (!g) return;
    // 用 /dev/urandom 生成，够了
    bool got = false;
    FILE* f = fopen("/dev/urandom", "rb");
    if (f) {
        got = fread(g, 1, sizeof(*g), f) == sizeof(*g);
        fclose(f);
    }
    if (!got) {
        // 退化方案：时间 + 地址凑一个
        memset(g, 0, sizeof(*g));
        unsigned long long seed = (unsigned long long)time(nullptr) ^
                                  (unsigned long long)(uintptr_t)g;
        memcpy(g, &seed, sizeof(seed) < sizeof(*g) ? sizeof(seed) : sizeof(*g));
    }
    // 按 RFC 4122 设置版本位
    g->Data3 = (unsigned short)((g->Data3 & 0x0FFF) | 0x4000);
    g->Data4[0] = (unsigned char)((g->Data4[0] & 0x3F) | 0x80);
}

// --- MSVC 安全函数在 POSIX 上的等价物 ---
//
// 注意参数顺序和 MSVC 版一致：localtime_s(&tm, &t)
inline int localtime_s(struct tm* out, const time_t* t) {
    if (!out || !t) return 22;
    return localtime_r(t, out) ? 0 : 22;
}
inline int gmtime_s(struct tm* out, const time_t* t) {
    if (!out || !t) return 22;
    return gmtime_r(t, out) ? 0 : 22;
}
inline int fopen_s(FILE** f, const char* path, const char* mode) {
    if (!f || !path || !mode) return 22;
    *f = fopen(path, mode);
    return *f ? 0 : 2;
}
inline int strcpy_s(char* dst, size_t sz, const char* src) {
    if (!dst || !src) return 22;
    size_t n = strlen(src);
    if (n + 1 > sz) return 34;
    memcpy(dst, src, n + 1);
    return 0;
}
inline int sprintf_s(char* dst, size_t sz, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(dst, sz, fmt, ap);
    va_end(ap);
    return n;
}

#endif  // _WIN32
