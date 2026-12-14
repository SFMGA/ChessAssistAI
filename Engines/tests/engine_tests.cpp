// Runs the real engines in-process. Usage:
//   engine_tests <stockfish_nets_dir> <rodent_home_dir>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "chess_engines.h"

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                      \
    do {                                                                 \
        ++g_checks;                                                      \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
        }                                                                \
    } while (0)

static const char* kNames[] = {"Stockfish 18", "Stockfish 19", "Rodent IV"};

// Reads lines until one starts with `prefix`. Collects all lines read.
static bool waitFor(int engine, const std::string& prefix, int timeoutMs, std::vector<std::string>* lines = nullptr,
                    std::string* match = nullptr) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    char buf[8192];
    while (std::chrono::steady_clock::now() < deadline) {
        int n = ca_engine_read_line(engine, buf, sizeof buf, 100);
        if (n == -1) continue;
        if (n < 0) return false;  // engine exited
        std::string line(buf);
        if (lines) lines->push_back(line);
        if (line.compare(0, prefix.size(), prefix) == 0) {
            if (match) *match = line;
            return true;
        }
    }
    return false;
}

static void handshake(int engine) {
    ca_engine_send(engine, "uci");
    std::vector<std::string> lines;
    CHECK(waitFor(engine, "uciok", 10000, &lines));
    bool hasName = false;
    for (auto& l : lines) hasName = hasName || l.rfind("id name", 0) == 0;
    CHECK(hasName);
    ca_engine_send(engine, "isready");
    CHECK(waitFor(engine, "readyok", 30000));
}

static std::string search(int engine, const std::string& position, const std::string& go, int timeoutMs,
                          std::vector<std::string>* lines) {
    ca_engine_send(engine, position.c_str());
    ca_engine_send(engine, go.c_str());
    std::string best;
    if (!waitFor(engine, "bestmove", timeoutMs, lines, &best)) return "";
    return best;
}

static void testStockfish(int engine, const char* netsDir) {
    std::printf("== %s\n", kNames[engine]);
    CHECK(ca_engine_compiled(engine) == 1);
    CHECK(ca_engine_start(engine, (std::string(netsDir) + "/stockfish").c_str()) == 1);
    CHECK(ca_engine_start(engine, netsDir) == 0);  // already running
    handshake(engine);
    ca_engine_send(engine, "setoption name Threads value 2");
    ca_engine_send(engine, "setoption name Hash value 32");
    ca_engine_send(engine, "setoption name MultiPV value 3");
    ca_engine_send(engine, "ucinewgame");
    ca_engine_send(engine, "isready");
    CHECK(waitFor(engine, "readyok", 30000));

    std::vector<std::string> lines;
    auto t0 = std::chrono::steady_clock::now();
    std::string best = search(engine, "position startpos moves e2e4 e7e5", "go depth 14", 120000, &lines);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("   %s after %.0f ms\n", best.c_str(), ms);
    CHECK(!best.empty());
    int multipv3 = 0, scores = 0;
    std::string lastInfo;
    for (auto& l : lines) {
        if (l.find(" multipv 3 ") != std::string::npos) ++multipv3;
        if (l.find(" score cp ") != std::string::npos || l.find(" score mate ") != std::string::npos) ++scores;
        if (l.rfind("info depth 14 ", 0) == 0 && l.find(" multipv 1 ") != std::string::npos) lastInfo = l;
    }
    CHECK(multipv3 > 0);
    CHECK(scores > 0);
    if (!lastInfo.empty()) std::printf("   %s\n", lastInfo.substr(0, 140).c_str());
    for (auto& l : lines) {
        if (l.find("info string") == 0) std::printf("   %s\n", l.substr(0, 140).c_str());
    }

    // Mate in 1: the engine must find Qxf7#.
    lines.clear();
    best = search(engine, "position fen r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4",
                  "go depth 6", 60000, &lines);
    CHECK(best.rfind("bestmove h5f7", 0) == 0);
    bool mateScore = false;
    for (auto& l : lines) mateScore = mateScore || l.find("score mate 1") != std::string::npos;
    CHECK(mateScore);

    // Stop during an infinite search.
    ca_engine_send(engine, "position startpos");
    ca_engine_send(engine, "go infinite");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    ca_engine_send(engine, "stop");
    CHECK(waitFor(engine, "bestmove", 10000));

    ca_engine_stop(engine);
    CHECK(ca_engine_is_running(engine) == 0);
    CHECK(ca_engine_exit_code(engine) == 0);
}

static void testMissingNets(int engine) {
    std::printf("== %s without nets\n", kNames[engine]);
    CHECK(ca_engine_start(engine, "/nonexistent/stockfish") == 1);
    handshake(engine);
    ca_engine_send(engine, "position startpos");
    ca_engine_send(engine, "go depth 5");
    std::vector<std::string> lines;
    // The engine must report the problem and exit its loop without killing the process.
    bool exited = !waitFor(engine, "bestmove", 20000, &lines);
    CHECK(exited);
    bool reported = false;
    for (auto& l : lines) reported = reported || l.find("network") != std::string::npos || l.find("NNUE") != std::string::npos;
    CHECK(reported);
    ca_engine_stop(engine);
    CHECK(ca_engine_is_running(engine) == 0);
    CHECK(ca_engine_exit_code(engine) != 0);
    std::printf("   exit code %d (process still alive)\n", ca_engine_exit_code(engine));
}

static void testConcurrent(const char* netsDir) {
    std::printf("== Stockfish 18 and 19 at the same time\n");
    std::string argv0 = std::string(netsDir) + "/stockfish";
    CHECK(ca_engine_start(CA_ENGINE_STOCKFISH_18, argv0.c_str()) == 1);
    CHECK(ca_engine_start(CA_ENGINE_STOCKFISH_19, argv0.c_str()) == 1);
    handshake(CA_ENGINE_STOCKFISH_18);
    handshake(CA_ENGINE_STOCKFISH_19);
    for (int e : {CA_ENGINE_STOCKFISH_18, CA_ENGINE_STOCKFISH_19}) {
        ca_engine_send(e, "position startpos moves d2d4");
        ca_engine_send(e, "go depth 12");
    }
    std::string b18, b19;
    CHECK(waitFor(CA_ENGINE_STOCKFISH_18, "bestmove", 120000, nullptr, &b18));
    CHECK(waitFor(CA_ENGINE_STOCKFISH_19, "bestmove", 120000, nullptr, &b19));
    std::printf("   sf18 %s | sf19 %s\n", b18.c_str(), b19.c_str());
    ca_engine_stop(CA_ENGINE_STOCKFISH_18);
    ca_engine_stop(CA_ENGINE_STOCKFISH_19);
}

static void testRodent(const char* home) {
    std::printf("== Rodent IV\n");
    CHECK(ca_engine_compiled(CA_ENGINE_RODENT_IV) == 1);
    CHECK(ca_engine_start(CA_ENGINE_RODENT_IV, home) == 1);
    handshake(CA_ENGINE_RODENT_IV);
    ca_engine_send(CA_ENGINE_RODENT_IV, "setoption name UseBook value false");
    ca_engine_send(CA_ENGINE_RODENT_IV, "setoption name PersonalityFile value tal.txt");
    ca_engine_send(CA_ENGINE_RODENT_IV, "isready");
    CHECK(waitFor(CA_ENGINE_RODENT_IV, "readyok", 10000));
    std::vector<std::string> lines;
    std::string best = search(CA_ENGINE_RODENT_IV, "position startpos moves e2e4 c7c5", "go depth 8", 60000, &lines);
    std::printf("   %s\n", best.c_str());
    CHECK(best.rfind("bestmove ", 0) == 0 && best.size() >= 13);
    for (auto& l : lines) {
        if (l.find("info string") == 0) std::printf("   %s\n", l.substr(0, 140).c_str());
    }
    best = search(CA_ENGINE_RODENT_IV,
                  "position fen r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", "go depth 4",
                  30000, nullptr);
    CHECK(best.rfind("bestmove h5f7", 0) == 0);
    ca_engine_stop(CA_ENGINE_RODENT_IV);
    CHECK(ca_engine_is_running(CA_ENGINE_RODENT_IV) == 0);

    // Restart in the same process.
    CHECK(ca_engine_start(CA_ENGINE_RODENT_IV, home) == 1);
    handshake(CA_ENGINE_RODENT_IV);
    best = search(CA_ENGINE_RODENT_IV, "position startpos", "go depth 5", 30000, nullptr);
    CHECK(!best.empty());
    ca_engine_stop(CA_ENGINE_RODENT_IV);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: engine_tests <stockfish_nets_dir> <rodent_home_dir>\n");
        return 2;
    }
    CHECK(ca_engine_compiled(99) == 0);
    CHECK(ca_engine_read_line(99, nullptr, 0, 0) == -3);
    testStockfish(CA_ENGINE_STOCKFISH_18, argv[1]);
    testStockfish(CA_ENGINE_STOCKFISH_19, argv[1]);
    testMissingNets(CA_ENGINE_STOCKFISH_19);
    testStockfish(CA_ENGINE_STOCKFISH_19, argv[1]);  // restart after a fatal error
    testConcurrent(argv[1]);
    testRodent(argv[2]);
    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
