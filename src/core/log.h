#pragma once
#include <windows.h>
#include <shlobj.h>
#include <string>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include "app.h"

// 日志同时走两路：
//   1) OutputDebugStringA —— DebugView 里实时看；
//   2) %ProgramData%\uu-enhance\uu-enhance.log —— 事后翻，不用装工具。
// 文件用 Win32 句柄追加（不碰 CRT 文件锁），超过 4MB 在下次启动时清零。
namespace uulog {

inline const wchar_t* path() {
    static const std::wstring p = [] {
        wchar_t dir[MAX_PATH]{};
        if (FAILED(SHGetFolderPathW(nullptr, CSIDL_COMMON_APPDATA, nullptr, 0, dir))) return std::wstring();
        std::wstring d = std::wstring(dir) + L"\\uu-enhance";
        CreateDirectoryW(d.c_str(), nullptr);
        return d + L"\\uu-enhance.log";
    }();
    return p.empty() ? nullptr : p.c_str();
}

inline unsigned long long tick0() {
    static const unsigned long long t = GetTickCount64();
    return t;
}

inline void append_file(const char* line) {
    const wchar_t* p = path();
    if (!p) return;
    static bool trimmed = false;
    if (!trimmed) {
        trimmed = true;
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExW(p, GetFileExInfoStandard, &fad)
            && fad.nFileSizeHigh == 0 && fad.nFileSizeLow > 4u * 1024u * 1024u) {
            HANDLE t = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (t != INVALID_HANDLE_VALUE) CloseHandle(t);
        }
    }
    HANDLE h = CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, line, (DWORD)std::strlen(line), &written, nullptr);
    WriteFile(h, "\r\n", 2, &written, nullptr);
    CloseHandle(h);
}

}  // namespace uulog

inline void uu_log(const char* fmt, ...) {
    char buf[1200];
    int n = std::snprintf(buf, sizeof(buf), "[+%llums][" UURE_NAME "] ",
                          (unsigned long long)(GetTickCount64() - uulog::tick0()));
    if (n < 0 || n >= (int)sizeof(buf) - 2) n = 0;
    va_list ap; va_start(ap, fmt);
    std::vsnprintf(buf + n, sizeof(buf) - n - 2, fmt, ap);
    va_end(ap);
    std::strcat(buf, "\n");
    OutputDebugStringA(buf);  // DebugView 里看
    uulog::append_file(buf);  // 同时落盘
}
