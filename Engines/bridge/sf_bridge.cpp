// In-process Stockfish runner. Compiled once per version with
//   -DStockfish=StockfishNN -DSF_BRIDGE_PREFIX=sfNN_ -DSF_MAIN=stockfishNN_main
// and linked together with that version's patched sources.
#include <pthread.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>

#include "line_channel.h"
#include "sf_bridge_io.h"

#define SF_CONCAT_INNER(a, b) a##b
#define SF_CONCAT(a, b) SF_CONCAT_INNER(a, b)
#define SF_API(name) SF_CONCAT(SF_BRIDGE_PREFIX, name)

int SF_MAIN(int argc, char* argv[]);

namespace {

chessassist::LineQueue g_input;
chessassist::LineQueue g_output;
chessassist::InputBuffer g_inputBuffer(g_input);
chessassist::OutputBuffer g_outputBuffer(g_output, "");
chessassist::OutputBuffer g_errorBuffer(g_output, "info string stderr: ");
std::istream g_in(&g_inputBuffer);
std::ostream g_out(&g_outputBuffer);
std::ostream g_err(&g_errorBuffer);

std::mutex g_lifecycle;
pthread_t g_thread;
std::atomic<bool> g_running{false};
std::atomic<bool> g_joinable{false};
std::atomic<int> g_exitCode{0};
std::string g_argv0;

void* runEngine(void*) {
    int code = 0;
    std::string message;
    try {
        char* argv[] = {&g_argv0[0], nullptr};
        code = SF_MAIN(1, argv);
    } catch (const Stockfish::Bridge::FatalError& e) {
        code = e.code == 0 ? 1 : e.code;
        message = "fatal error";
    } catch (const std::exception& e) {
        code = 1;
        message = e.what();
    } catch (...) {
        code = 1;
        message = "unknown exception";
    }
    g_out.flush();
    g_exitCode = code;
    g_output.push("info string bridge: engine exited with code " + std::to_string(code) +
                  (message.empty() ? std::string() : " (" + message + ")"));
    g_running = false;
    g_output.close();
    return nullptr;
}

int copyLine(const std::string& line, char* buf, int size) {
    if (buf != nullptr && size > 0) {
        size_t n = line.size() < static_cast<size_t>(size - 1) ? line.size() : static_cast<size_t>(size - 1);
        std::memcpy(buf, line.data(), n);
        buf[n] = '\0';
    }
    return static_cast<int>(line.size());
}

void joinIfNeeded() {
    if (g_joinable.exchange(false)) pthread_join(g_thread, nullptr);
}

}  // namespace

namespace Stockfish {
namespace Bridge {

std::istream& in() { return g_in; }
std::ostream& out() { return g_out; }
std::ostream& err() { return g_err; }

void fatal(int code) { throw FatalError{code}; }

}  // namespace Bridge
}  // namespace Stockfish

extern "C" {

// argv0 decides Stockfish's "binary directory", where it looks for default net files.
int SF_API(start)(const char* argv0) {
    std::lock_guard<std::mutex> lock(g_lifecycle);
    if (g_running) return 0;
    joinIfNeeded();
    g_input.reset();
    g_output.reset();
    g_inputBuffer.reset();
    g_outputBuffer.reset();
    g_errorBuffer.reset();
    g_in.clear();
    g_out.clear();
    g_err.clear();
    g_argv0 = (argv0 != nullptr && argv0[0] != '\0') ? argv0 : "stockfish";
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

void SF_API(send)(const char* line) {
    if (line == nullptr) return;
    g_input.push(line);
}

// Returns the line length (>= 0), -1 on timeout, -2 when the engine has exited and
// all of its output has been read.
int SF_API(read_line)(char* buf, int size, int timeout_ms) {
    std::string line;
    int status = g_output.popWait(line, timeout_ms);
    if (status == 1) return copyLine(line, buf, size);
    return status == 0 ? -1 : -2;
}

int SF_API(is_running)(void) { return g_running ? 1 : 0; }

int SF_API(exit_code)(void) { return g_exitCode; }

// Asks the engine to quit and waits for its thread. Safe to call when not running.
void SF_API(stop)(void) {
    std::lock_guard<std::mutex> lock(g_lifecycle);
    if (g_running) {
        g_input.push("quit");
        g_input.close();
    }
    joinIfNeeded();
}

}  // extern "C"
