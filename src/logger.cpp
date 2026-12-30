#include "logger.h"

#include <Windows.h>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>

namespace DQB2Log {

namespace {
std::mutex g_mutex;
std::ofstream g_file;
std::deque<std::string> g_recent;
constexpr size_t kMaxRecent = 150;
} // namespace

void Init(const std::wstring& logFilePath) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) g_file.close();
    g_file.open(logFilePath, std::ios::out | std::ios::trunc);
}

void Shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) {
        g_file.flush();
        g_file.close();
    }
}

void Write(const char* fmt, ...) {
    char msg[2048];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char line[2200];
    snprintf(line, sizeof(line), "[%02u:%02u:%02u.%03u] %s",
             st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);

    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) {
        g_file << line << "\n";
        g_file.flush();
    }
    g_recent.emplace_back(line);
    if (g_recent.size() > kMaxRecent) {
        g_recent.pop_front();
    }
}

std::vector<std::string> GetRecentLines() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return std::vector<std::string>(g_recent.begin(), g_recent.end());
}

} // namespace DQB2Log

[[noreturn]] void DQB2ImGuiAssertion(const char* expression,const char* file,int line) {
    const char* base=file;
    for(const char* c=file;*c;++c) if(*c=='/'||*c=='\\') base=c+1;
    DQB2Log::Write("ImGui assertion: %s (%s:%d)",expression,base,line);
    std::abort();
}
