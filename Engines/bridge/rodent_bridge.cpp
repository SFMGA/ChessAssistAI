// In-process Rodent IV runner. Compiled WITHOUT the forced-include macros so that
// it can call the real stdio functions for files other than stdin/stdout.
#include <pthread.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include "line_channel.h"

struct RodentExit {
    int code;
};

int rodent_main();

namespace {

chessassist::LineQueue g_input;
chessassist::LineQueue g_output;
std::mutex g_outputMutex;
std::string g_pending;  // partial output line

std::mutex g_lifecycle;
pthread_t g_thread;
std::atomic<bool> g_running{false};
std::atomic<bool> g_joinable{false};
std::atomic<int> g_exitCode{0};
std::string g_home;

void appendOutput(const char* text, size_t n) {
    std::lock_guard<std::mutex> lock(g_outputMutex);
    for (size_t i = 0; i < n; ++i) {
        if (text[i] == '\n') {
            g_output.push(g_pending);
            g_pending.clear();
        } else if (text[i] != '\r') {
            g_pending += text[i];
        }
    }
}

int formatToOutput(const char* fmt, va_list ap) {
    va_list copy;
    va_copy(copy, ap);
    int needed = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    if (needed <= 0) return needed;
    std::string text(static_cast<size_t>(needed) + 1, '\0');
    std::vsnprintf(&text[0], text.size(), fmt, ap);
    appendOutput(text.data(), static_cast<size_t>(needed));
    return needed;
}

void* runEngine(void*) {
    int code = 0;
    std::string message;
    try {
        code = rodent_main();
    } catch (const RodentExit& e) {
        code = e.code;
    } catch (const std::exception& e) {
        code = 1;
        message = e.what();
    } catch (...) {
        code = 1;
        message = "unknown exception";
    }
    {
        std::lock_guard<std::mutex> lock(g_outputMutex);
        if (!g_pending.empty()) {
            g_output.push(g_pending);
            g_pending.clear();
        }
    }
    g_exitCode = code;
    g_output.push("info string bridge: engine exited with code " + std::to_string(code) +
                  (message.empty() ? std::string() : " (" + message + ")"));
    g_running = false;
    g_output.close();
    return nullptr;
}

void joinIfNeeded() {
    if (g_joinable.exchange(false)) pthread_join(g_thread, nullptr);
}

}  // namespace

// ---- Functions Rodent calls through the macros in rodent_bridge_io.h ----

char* rodent_bridge_fgets(char* s, int n, FILE* f) {
    if (f != stdin) return std::fgets(s, n, f);
    if (s == nullptr || n <= 0) return nullptr;
    std::string line;
    if (g_input.popWait(line, 1 << 30) != 1) return nullptr;
    line += '\n';
    size_t count = line.size() < static_cast<size_t>(n - 1) ? line.size() : static_cast<size_t>(n - 1);
    std::memcpy(s, line.data(), count);
    s[count] = '\0';
    return s;
}

int rodent_bridge_printf(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = formatToOutput(fmt, ap);
    va_end(ap);
    return n;
}

int rodent_bridge_vfprintf(FILE* f, const char* fmt, va_list ap) {
    if (f == stdout || f == stderr) return formatToOutput(fmt, ap);
    return std::vfprintf(f, fmt, ap);
}

int rodent_bridge_fprintf(FILE* f, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = rodent_bridge_vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}

int rodent_bridge_fflush(FILE* f) {
    if (f == stdout || f == stderr || f == nullptr) return 0;
    return std::fflush(f);
}

void rodent_bridge_setbuf(FILE* f, char* buf) {
    if (f == stdin || f == stdout || f == stderr) return;
    std::setbuf(f, buf);
}

void rodent_bridge_exit(int code) { throw RodentExit{code}; }

// Replaces the select()-based stdin poll (patched out by fetch_engines.py).
bool InputAvailable() { return g_input.hasLine(); }

// ---- C API ----

extern "C" {

// home: directory that contains personalities/ (and optionally books/).
int rodent_start(const char* home) {
    std::lock_guard<std::mutex> lock(g_lifecycle);
    if (g_running) return 0;
    joinIfNeeded();
    g_input.reset();
    g_output.reset();
    {
        std::lock_guard<std::mutex> outLock(g_outputMutex);
        g_pending.clear();
    }
    g_home = (home != nullptr) ? home : "";
    if (!g_home.empty() && g_home.back() != '/') g_home += '/';
    setenv("RODENT4HOME", g_home.c_str(), 1);
    g_exitCode = 0;
    g_running = true;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8 * 1024 * 1024);
    int rc = pthread_create(&g_thread, &attr, runEngine, nullptr);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        g_running = false;
        return 0;
    }
    g_joinable = true;
    return 1;
}

void rodent_send(const char* line) {
    if (line != nullptr) g_input.push(line);
}

int rodent_read_line(char* buf, int size, int timeout_ms) {
    std::string line;
    int status = g_output.popWait(line, timeout_ms);
    if (status == 1) {
        if (buf != nullptr && size > 0) {
            size_t n = line.size() < static_cast<size_t>(size - 1) ? line.size() : static_cast<size_t>(size - 1);
            std::memcpy(buf, line.data(), n);
            buf[n] = '\0';
        }
        return static_cast<int>(line.size());
    }
    return status == 0 ? -1 : -2;
}

int rodent_is_running(void) { return g_running ? 1 : 0; }
int rodent_exit_code(void) { return g_exitCode; }

void rodent_stop(void) {
    std::lock_guard<std::mutex> lock(g_lifecycle);
    if (g_running) {
        g_input.push("quit");
        g_input.close();
    }
    joinIfNeeded();
}

}  // extern "C"
