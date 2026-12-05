// gv-token-dump —— 本地读取 GameViewer 的登录态并尝试解密
//
// 只做三件事：找 user_info.ini → 读里面的 token/userId/deviceId → 用当前用户的 DPAPI 上下文解密打印。
// 不联网、不写文件、不修改任何东西。
//
// 编译（VS2022 开发者命令行）：
//   cl /nologo /EHsc /std:c++17 /O2 gv-token-dump.cpp /link crypt32.lib advapi32.lib
// 交叉编译（Linux）：
//   x86_64-w64-mingw32-g++ -std=c++17 -O2 gv-token-dump.cpp -o gv-token-dump.exe -lcrypt32 -ladvapi32
//
// 用法：
//   gv-token-dump.exe                 # 自动搜索 user_info.ini
//   gv-token-dump.exe --ini <path>    # 指定文件
//   gv-token-dump.exe --all           # 连"看起来不像密钥"的键也打印

#include <windows.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cctype>

#ifdef _MSC_VER
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "advapi32.lib")
#endif

// ---------- 输出 ----------
static void out(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stdout, fmt, ap);
    va_end(ap);
    std::fflush(stdout);
}

// ---------- 编码转换 ----------
static bool b64_decode(const std::string& in, std::vector<unsigned char>& out) {
    static const signed char T[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1 };
    out.clear();
    int val = 0, bits = -8;
    for (unsigned char c : in) {
        if (c == '=' ) break;
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        signed char d = T[c];
        if (d < 0) return false;
        val = (val << 6) + d;
        bits += 6;
        if (bits >= 0) { out.push_back((unsigned char)((val >> bits) & 0xFF)); bits -= 8; }
    }
    return !out.empty();
}

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool hex_decode(const std::string& in, std::vector<unsigned char>& out) {
    out.clear();
    std::string s;
    for (char c : in) if (!std::strchr(" \r\n\t", c)) s.push_back(c);
    if (s.size() < 2 || (s.size() & 1)) return false;
    for (size_t i = 0; i < s.size(); i += 2) {
        int a = hexval(s[i]), b = hexval(s[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back((unsigned char)(a * 16 + b));
    }
    return !out.empty();
}

static bool printable(const std::vector<unsigned char>& b) {
    if (b.empty()) return false;
    size_t ok = 0;
    for (unsigned char c : b) if ((c >= 0x20 && c < 0x7F) || c == '\r' || c == '\n' || c == '\t') ++ok;
    return ok * 10 >= b.size() * 8;   // 八成以上可打印
}

static std::string to_text(const std::vector<unsigned char>& b) {
    std::string s(b.begin(), b.end());
    std::string r;
    r.reserve(s.size());
    for (char c : s) r.push_back((c == '\r' || c == '\n' || c == '\t') ? c : ((c >= 0x20 && c < 0x7F) ? c : '.'));
    return r;
}

// 形如 xxx.yyy.zzz 的 JWT：把 payload 段也解出来（claims 里通常有 uid/exp）
static void maybe_jwt(const std::string& s) {
    size_t p1 = s.find('.');
    if (p1 == std::string::npos) return;
    size_t p2 = s.find('.', p1 + 1);
    if (p2 == std::string::npos) return;
    std::string body = s.substr(p1 + 1, p2 - p1 - 1);
    for (char& c : body) { if (c == '-') c = '+'; else if (c == '_') c = '/'; }
    std::vector<unsigned char> bin;
    if (!b64_decode(body, bin) || !printable(bin)) return;
    out("         JWT payload: %s\n", to_text(bin).c_str());
}

// ---------- DPAPI ----------
static bool dpapi(const std::vector<unsigned char>& in, std::vector<unsigned char>& out, DWORD* err) {
    DATA_BLOB di{ (DWORD)in.size(), (BYTE*)in.data() }, dob{};
    if (!CryptUnprotectData(&di, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &dob)) {
        if (err) *err = GetLastError();
        return false;
    }
    out.assign(dob.pbData, dob.pbData + dob.cbData);
    LocalFree(dob.pbData);
    return true;
}

// 依次尝试：raw→DPAPI / base64→DPAPI / hex→DPAPI / base64→文本 / hex→文本 / raw→文本
static void dump_value(const char* key, const std::string& raw) {
    out("  %-14s len=%-4zu raw=", key, raw.size());
    size_t show = raw.size() > 48 ? 48 : raw.size();
    for (size_t i = 0; i < show; ++i) out("%02X", (unsigned char)raw[i]);
    if (raw.size() > show) out("…");
    out("\n");

    std::vector<unsigned char> bin, dec;
    DWORD err = 0;

    auto attempt = [&](const char* how, const std::vector<unsigned char>& src) -> bool {
        if (src.empty()) return false;
        if (dpapi(src, dec, &err)) {
            if (printable(dec)) {
                std::string t = to_text(dec);
                out("      -> %s + DPAPI [%zu 字节] %s\n", how, dec.size(), t.c_str());
                maybe_jwt(t);
            } else {
                out("      -> %s + DPAPI [%zu 字节，二进制] ", how, dec.size());
                for (size_t i = 0; i < dec.size() && i < 32; ++i) out("%02X", dec[i]);
                out("\n");
            }
            return true;
        }
        return false;
    };

    bool ok = attempt("raw", std::vector<unsigned char>(raw.begin(), raw.end()));
    if (!ok && b64_decode(raw, bin)) ok = attempt("base64", bin);
    if (!ok && hex_decode(raw, bin))  ok = attempt("hex", bin);

    if (!ok) {
        out("      -> DPAPI 解不开（GetLastError=%lu）\n", err);
        if (b64_decode(raw, bin) && printable(bin)) {
            std::string t = to_text(bin);
            out("      -> base64 解得明文：%s\n", t.c_str());
            maybe_jwt(t);
        } else if (hex_decode(raw, bin) && printable(bin)) {
            std::string t = to_text(bin);
            out("      -> hex 解得明文：%s\n", t.c_str());
            maybe_jwt(t);
        } else if (printable(std::vector<unsigned char>(raw.begin(), raw.end()))) {
            out("      -> 本身就是明文：%s\n", raw.c_str());
            maybe_jwt(raw);
        }
        else
            out("      -> 没认出编码（可能由别的密钥加密，或需要管理员/当前用户上下文）\n");
    }
}

// ---------- 找文件 ----------
static bool exists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static void search_dir(const std::wstring& dir, std::vector<std::wstring>& found, int depth) {
    if (depth > 4) return;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        std::wstring p = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) search_dir(p, found, depth + 1);
        else if (!_wcsicmp(fd.cFileName, L"user_info.ini")) found.push_back(p);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static std::vector<std::wstring> locate() {
    std::vector<std::wstring> roots, found;
    wchar_t buf[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"ProgramData", buf, MAX_PATH))  roots.push_back(buf);
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH)) roots.push_back(buf);
    if (GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH))      roots.push_back(buf);
    if (GetEnvironmentVariableW(L"ProgramFiles", buf, MAX_PATH)) roots.push_back(buf);

    for (const auto& r : roots) {
        // 先试固定子目录，再兜底递归
        const wchar_t* subs[] = { L"\\Netease", L"\\Netease\\GameViewer", L"\\Netease\\GameViewerServer" };
        for (const wchar_t* s : subs) {
            std::wstring p = r + s + L"\\user_info.ini";
            if (exists(p)) found.push_back(p);
        }
        if (found.empty()) search_dir(r, found, 0);
    }
    return found;
}

// ---------- 读 ini ----------
static std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

int main(int argc, char** argv) {
    std::wstring ini;
    bool all = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--all")) all = true;
        else if (!std::strcmp(argv[i], "--ini") && i + 1 < argc) {
            int n = MultiByteToWideChar(CP_UTF8, 0, argv[++i], -1, nullptr, 0);
            std::vector<wchar_t> b(n);
            MultiByteToWideChar(CP_UTF8, 0, argv[i], -1, b.data(), n);
            ini = b.data();
        }
    }

    out("gv-token-dump  (当前用户 DPAPI 上下文)\n");

    if (ini.empty()) {
        auto found = locate();
        if (found.empty()) {
            out("没找到 user_info.ini。手动指一下：\n  gv-token-dump.exe --ini \"D:\\path\\user_info.ini\"\n"
                "（可以在 Everything 里搜 user_info.ini，或 where /r C:\\ user_info.ini）\n");
            return 1;
        }
        ini = found.front();
        out("找到 %zu 个，使用第一个：\n", found.size());
        for (const auto& f : found) out("  %ls\n", f.c_str());
    }

    if (!exists(ini)) { out("文件不存在："); out("%ls\n", ini.c_str()); return 1; }
    out("\nini: %ls\n\n", ini.c_str());

    // 枚举所有节
    wchar_t secs[8192]{};
    GetPrivateProfileSectionNamesW(secs, 8192, ini.c_str());
    int total = 0;
    for (const wchar_t* s = secs; *s; s += wcslen(s) + 1) {
        std::wstring sec = s;
        std::vector<wchar_t> kv(65536);
        DWORD n = GetPrivateProfileSectionW(sec.c_str(), kv.data(), (DWORD)kv.size(), ini.c_str());
        if (!n) continue;
        out("[%ls]\n", sec.c_str());
        for (const wchar_t* p = kv.data(); *p; p += wcslen(p) + 1) {
            std::wstring line = p;
            size_t eq = line.find(L'=');
            if (eq == std::wstring::npos) continue;
            std::wstring key = line.substr(0, eq), val = line.substr(eq + 1);
            std::string k = narrow(key), v = narrow(val);
            bool interesting = all;
            for (const char* hint : { "token", "userid", "deviceid", "uuid", "account", "ticket" }) {
                std::string lk = k;
                for (char& c : lk) c = (char)tolower((unsigned char)c);
                if (lk.find(hint) != std::string::npos) { interesting = true; break; }
            }
            if (!interesting) continue;
            if (v.empty()) { out("  %-14s (空)\n", k.c_str()); continue; }
            dump_value(k.c_str(), v);
            ++total;
        }
        out("\n");
    }

    if (!total) out("没读到 token/userId/deviceId 一类字段——可能服务端还没登录过，或字段被清空了。\n");
    out("完成。把输出贴回来即可；token 明文等于账号凭证，公开处贴之前想清楚。\n");
    return 0;
}
