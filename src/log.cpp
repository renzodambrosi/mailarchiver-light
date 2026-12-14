#include "platform.h"
#include "log.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdio>
#include <ctime>
#include <mutex>

#include "util.h"

namespace logx {
static std::mutex g_mu;
static FILE* g_file = nullptr;

void init(const std::string& file_u8) {
    std::lock_guard<std::mutex> g(g_mu);
    g_file = open_path(util::u8path(file_u8), "ab");
}

void write(const std::string& line) {
    time_t t = time(nullptr);
    struct tm lt;
    localtime_s(&lt, &t);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S ", &lt);
    std::string s = b + line + "\n";
    std::lock_guard<std::mutex> g(g_mu);
    // console in UTF-8
#ifdef _WIN32
    std::wstring w = util::widen(s);
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD n;
    if (h && h != INVALID_HANDLE_VALUE && !WriteConsoleW(h, w.c_str(), (DWORD)w.size(), &n, nullptr))
        WriteFile(h, s.data(), (DWORD)s.size(), &n, nullptr);
#else
    fputs(s.c_str(),stdout); fflush(stdout);
#endif
    if (g_file) {
        fwrite(s.data(), 1, s.size(), g_file);
        fflush(g_file);
    }
}
}  // namespace logx
