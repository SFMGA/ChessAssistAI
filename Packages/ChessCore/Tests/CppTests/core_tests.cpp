// Tests for the chess rules core. Run: chesscore_tests [--quick]
// --quick limits perft to the shallower depths.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "chess_core.h"
#include "game.h"
#include "position.h"

using namespace chessassist;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            ++g_failures;                                                    \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                                    \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                           \
    do {                                                                             \
        ++g_checks;                                                                  \
        std::string va = (a), vb = (b);                                              \
        if (va != vb) {                                                              \
            ++g_failures;                                                            \
            std::printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__,        \
                        va.c_str(), vb.c_str());                                     \
        }                                                                            \
    } while (0)

struct PerftCase {
    const char* name;
    const char* fen;
    int depth;
    uint64_t expected;
    bool quick;
};

// Reference counts from the Chess Programming Wiki "Perft Results" page.
static const PerftCase kPerftCases[] = {
    {"start", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 1, 20, true},
    {"start", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 2, 400, true},
    {"start", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 3, 8902, true},
    {"start", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 4, 197281, true},
    {"start", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 5, 4865609, false},
    {"kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 1, 48, true},
    {"kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 2, 2039, true},
    {"kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3, 97862, true},
    {"kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 4, 4085603, false},
    {"position3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 1, 14, true},
    {"position3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 2, 191, true},
    {"position3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 3, 2812, true},
    {"position3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 4, 43238, true},
    {"position3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624, false},
    {"position4", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 1, 6, true},
    {"position4", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 2, 264, true},
    {"position4", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 3, 9467, true},
    {"position4", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 4, 422333, false},
    {"position5", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 1, 44, true},
    {"position5", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 2, 1486, true},
    {"position5", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 3, 62379, true},
    {"position5", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 4, 2103487, false},
    {"position6", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 1, 46, true},
    {"position6", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 2, 2079, true},
    {"position6", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 3, 89890, true},
    {"position6", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 4, 3894594, false},
};

static void testPerft(bool quick) {
    for (const PerftCase& c : kPerftCases) {
        if (quick && !c.quick) continue;
        Position pos;
        std::string error;
        bool parsed = parseFen(c.fen, pos, error);
        CHECK(parsed);
        if (!parsed) continue;
        auto t0 = std::chrono::steady_clock::now();
        uint64_t nodes = perft(pos, c.depth);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        bool ok = nodes == c.expected;
        ++g_checks;
        if (!ok) ++g_failures;
        std::printf("%s perft %-10s depth %d: %llu (expected %llu) %.0f ms\n", ok ? "ok  " : "FAIL", c.name,
                    c.depth, static_cast<unsigned long long>(nodes), static_cast<unsigned long long>(c.expected), ms);
    }
}

static void testFen() {
    const char* roundTrip[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "rnbqkbnr/pp1ppppp/8/2pP4/8/8/PPP1PPPP/RNBQKBNR w KQkq c6 0 3",
        "8/8/8/8/8/8/8/K6k b - - 42 99",
    };
    for (const char* fen : roundTrip) {
        Position pos;
        std::string error;
        CHECK(parseFen(fen, pos, error));
        CHECK_EQ_STR(toFen(pos), fen);
    }

    // Missing counters default to 0 1.
    Position pos;
    std::string error;
    CHECK(parseFen("8/8/8/8/8/8/8/K6k w - -", pos, error));
    CHECK_EQ_STR(toFen(pos), "8/8/8/8/8/8/8/K6k w - - 0 1");

    const char* invalid[] = {
        "",
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP w KQkq - 0 1",          // 7 ranks
        "rnbqkbnr/pppppppp/9/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",  // 9 squares
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR x KQkq - 0 1",  // bad side
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkqK - 0 1", // duplicate right
        "8/8/8/8/8/8/8/K7 w - - 0 1",                                // missing black king
        "P7/8/8/8/8/8/8/K6k w - - 0 1",                              // pawn on 8th rank
        "4k3/8/8/8/8/8/8/4K2R w Q - 0 1",                            // Q right without a1 rook
        "4k3/8/8/8/8/8/8/4K3 w - e3 0 1",                            // ep square without pawn
        "4k3/4Q3/8/8/8/8/8/4K3 w - - 0 1",                           // side not to move in check
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - x 1",  // bad clock
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 0",  // fullmove 0
    };
    for (const char* fen : invalid) {
        Position bad;
        std::string err;
        bool parsed = parseFen(fen, bad, err);
        CHECK(!parsed);
        if (parsed) std::printf("  accepted invalid FEN: %s\n", fen);
        CHECK(!err.empty() || !parsed);
    }
}

static std::string sanOf(const char* fen, const char* uci) {
    Position pos;
    std::string error;
    if (!parseFen(fen, pos, error)) return "bad fen: " + error;
    Move m;
    if (!findLegalMoveByUci(pos, uci, m)) return std::string("illegal: ") + uci;
    return moveToSan(pos, m);
}

static void testSan() {
    const char* start = kStartFen;
    CHECK_EQ_STR(sanOf(start, "e2e4"), "e4");
    CHECK_EQ_STR(sanOf(start, "g1f3"), "Nf3");
    // Castling both sides.
    CHECK_EQ_STR(sanOf("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1g1"), "O-O");
    CHECK_EQ_STR(sanOf("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1c1"), "O-O-O");
    // File disambiguation: rooks on a1 and h1 both reach d1.
    CHECK_EQ_STR(sanOf("4k3/8/8/8/8/8/4K3/R6R w - - 0 1", "a1d1"), "Rad1");
    // The king blocks the h1 rook, so no disambiguation.
    CHECK_EQ_STR(sanOf("4k3/8/8/8/8/8/8/R3K2R w - - 0 1", "a1d1"), "Rd1");
    // Rank disambiguation: rooks on a1 and a5, both reach a3.
    CHECK_EQ_STR(sanOf("4k3/8/8/R7/8/8/8/R3K3 w - - 0 1", "a1a3"), "R1a3");
    // Full-square disambiguation: queens on a1, a3, c1 all reach b2.
    CHECK_EQ_STR(sanOf("4k3/8/8/8/8/Q7/8/Q1Q1K3 w - - 0 1", "a1b2"), "Qa1b2");
    // Pawn capture, en passant, promotion with check.
    CHECK_EQ_STR(sanOf("rnbqkbnr/pp1ppppp/8/2pP4/8/8/PPP1PPPP/RNBQKBNR w KQkq c6 0 3", "d5c6"), "dxc6");
    CHECK_EQ_STR(sanOf("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1", "b7b8q"), "b8=Q+");
    CHECK_EQ_STR(sanOf("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1", "b7b8n"), "b8=N");
    // Mate: back-rank.
    CHECK_EQ_STR(sanOf("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", "a1a8"), "Ra8#");
    // A pinned knight does not cause disambiguation.
    CHECK_EQ_STR(sanOf("4k3/8/8/8/1b6/2N5/8/4K1N1 w - - 0 1", "g1e2"), "Ne2");

    Position pos = startPosition();
    Move m;
    CHECK(findLegalMoveBySan(pos, "Nf3", m));
    CHECK(findLegalMoveBySan(pos, "e4!?", m));
    CHECK(!findLegalMoveBySan(pos, "e5", m));
    CHECK(!findLegalMoveBySan(pos, "Ke2", m));
}

static void testGameRules() {
    std::string error;

    // Fool's mate.
    Game g;
    const char* moves[] = {"f3", "e5", "g4", "Qh4#"};
    for (const char* san : moves) CHECK(g.playSan(san, error));
    CHECK(g.status() == GameStatus::Checkmate);
    CHECK_EQ_STR(g.result(), "0-1");
    CHECK(!g.playSan("e4", error));
    CHECK(g.legalMoves().empty());

    // Stalemate.
    Game s;
    CHECK(s.setup("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1", error));
    CHECK(s.status() == GameStatus::Stalemate);
    CHECK_EQ_STR(s.result(), "1/2-1/2");

    // Insufficient material.
    const char* dead[] = {"8/8/8/4k3/8/8/8/4K3 w - - 0 1", "8/8/8/4k3/8/8/8/3NK3 w - - 0 1",
                          "8/8/8/4k3/8/8/8/3BK3 w - - 0 1", "8/3b4/8/4k3/8/8/8/3BK3 w - - 0 1"};  // d7 and d1 are both light
    for (const char* fen : dead) {
        Game d;
        CHECK(d.setup(fen, error));
        CHECK(d.status() == GameStatus::InsufficientMaterial);
    }
    const char* alive[] = {"8/8/8/4k3/8/8/8/2NNK3 w - - 0 1", "8/2b5/8/4k3/8/8/8/3BK3 w - - 0 1",  // c7 dark, d1 light
                           "8/8/8/4k3/8/8/4P3/4K3 w - - 0 1"};
    for (const char* fen : alive) {
        Game a;
        CHECK(a.setup(fen, error));
        CHECK(a.status() == GameStatus::Ongoing);
    }

    // Threefold claim and automatic fivefold via knight shuffles.
    Game r;
    const char* shuffle[] = {"Nf3", "Nf6", "Ng1", "Ng8"};
    for (int i = 0; i < 2; ++i)
        for (const char* san : shuffle) CHECK(r.playSan(san, error));
    CHECK(r.repetitionCount() == 3);
    CHECK(r.canClaimThreefold());
    CHECK(r.status() == GameStatus::Ongoing);
    for (int i = 0; i < 2; ++i)
        for (const char* san : shuffle) CHECK(r.playSan(san, error));
    CHECK(r.repetitionCount() == 5);
    CHECK(r.status() == GameStatus::FivefoldRepetition);

    Game claim;
    for (int i = 0; i < 2; ++i)
        for (const char* san : shuffle) CHECK(claim.playSan(san, error));
    CHECK(claim.claimDraw());
    CHECK(claim.status() == GameStatus::DrawClaimed);
    CHECK(claim.undo());  // first undo removes the claim
    CHECK(claim.status() == GameStatus::Ongoing);

    // En passant right only counts for repetition when the capture is legal.
    Position withEp, withoutEp;
    CHECK(parseFen("4k3/8/8/8/4P3/8/8/4K3 b - e3 0 1", withEp, error));
    CHECK(parseFen("4k3/8/8/8/4P3/8/8/4K3 b - - 0 1", withoutEp, error));
    CHECK_EQ_STR(repetitionKey(withEp), repetitionKey(withoutEp));
    CHECK(parseFen("4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 1", withEp, error));
    CHECK(parseFen("4k3/8/8/8/3pP3/8/8/4K3 b - - 0 1", withoutEp, error));
    CHECK(repetitionKey(withEp) != repetitionKey(withoutEp));

    // Fifty-move claim and seventy-five-move automatic draw.
    Game f;
    CHECK(f.setup("4k3/8/8/8/8/8/8/R3K3 w - - 99 80", error));
    CHECK(!f.canClaimFiftyMove());
    CHECK(f.playUci("a1a2", error));
    CHECK(f.canClaimFiftyMove());
    Game f75;
    CHECK(f75.setup("4k3/8/8/8/8/8/8/R3K3 w - - 149 80", error));
    CHECK(f75.playUci("a1a2", error));
    CHECK(f75.status() == GameStatus::SeventyFiveMoveRule);
    // Checkmate on the 150th half-move still counts as mate.
    Game mate75;
    CHECK(mate75.setup("6k1/5ppp/8/8/8/8/8/R5K1 w - - 149 80", error));
    CHECK(mate75.playUci("a1a8", error));
    CHECK(mate75.status() == GameStatus::Checkmate);

    // Resignation and timeout.
    Game res;
    CHECK(res.resign(Color::White));
    CHECK_EQ_STR(res.result(), "0-1");
    Game to;
    CHECK(to.setup("4k3/8/8/8/8/8/8/R3K3 b - - 0 1", error));
    CHECK(to.timeout(Color::Black));
    CHECK_EQ_STR(to.result(), "1-0");
    Game toDraw;
    CHECK(toDraw.setup("4k3/8/8/8/8/8/8/R3K3 w - - 0 1", error));
    CHECK(toDraw.timeout(Color::White));
    CHECK_EQ_STR(toDraw.result(), "1/2-1/2");

    // Undo and redo.
    Game u;
    CHECK(u.playSan("e4", error));
    CHECK(u.playSan("e5", error));
    CHECK(u.undo());
    CHECK(u.canRedo());
    CHECK(u.redo());
    CHECK_EQ_STR(u.sanAt(1), "e5");
    CHECK(u.undo());
    CHECK(u.playSan("c5", error));
    CHECK(!u.canRedo());
    CHECK(u.undo() && u.undo());
    CHECK(!u.undo());
    CHECK_EQ_STR(toFen(u.position()), kStartFen);

    // Castling rights are lost when a rook is captured on its corner.
    Game cr;
    CHECK(cr.setup("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", error));
    CHECK(cr.playUci("a1a8", error));
    CHECK_EQ_STR(toFen(cr.position()), "R3k2r/8/8/8/8/8/8/4K2R b Kk - 0 1");
}

static void testPgn() {
    std::string error;
    Game g;
    g.setTag("White", "Alice");
    g.setTag("Black", "Bob");
    const char* moves[] = {"e4", "e5", "Nf3", "Nc6", "Bb5", "a6", "Ba4", "Nf6", "O-O"};
    for (const char* san : moves) CHECK(g.playSan(san, error));
    std::string pgn = g.pgn();
    CHECK(pgn.find("[White \"Alice\"]") != std::string::npos);
    CHECK(pgn.find("1. e4 e5 2. Nf3 Nc6 3. Bb5 a6 4. Ba4 Nf6 5. O-O *") != std::string::npos);

    Game back;
    CHECK(back.loadPgn(pgn, error));
    CHECK_EQ_STR(toFen(back.position()), toFen(g.position()));
    CHECK_EQ_STR(back.tag("White"), "Alice");

    // Comments, variations, NAGs, glued move numbers and a recorded result.
    const char* messy =
        "[Event \"Test\"]\n[Result \"1-0\"]\n\n"
        "1.e4 {best by test} e5 (1...c5 2.Nf3 (2.c3) d6) 2.Nf3 $1 Nc6 ; line comment\n"
        "3.Bb5 a6?! 1-0\n";
    Game m;
    CHECK(m.loadPgn(messy, error));
    if (!error.empty()) std::printf("  pgn error: %s\n", error.c_str());
    CHECK(m.plyCount() == 6);
    CHECK(m.status() == GameStatus::ResultFromRecord);
    CHECK_EQ_STR(m.result(), "1-0");

    // Black to move from a set-up position.
    Game b;
    CHECK(b.setup("4k3/8/8/8/8/8/4p3/4K3 b - - 0 40", error));
    CHECK(b.playSan("Kd7", error));
    std::string bp = b.pgn();
    CHECK(bp.find("[SetUp \"1\"]") != std::string::npos);
    CHECK(bp.find("40... Kd7") != std::string::npos);
    Game bb;
    CHECK(bb.loadPgn(bp, error));
    CHECK_EQ_STR(toFen(bb.position()), toFen(b.position()));

    Game bad;
    CHECK(!bad.loadPgn("1. e4 e4", error));
    CHECK(!error.empty());
}

static void testCApi() {
    char err[256] = {0};
    ca_game* g = ca_game_create(nullptr, err, sizeof err);
    CHECK(g != nullptr);
    if (g == nullptr) return;
    CHECK(ca_game_legal_move_count(g) == 20);
    CHECK(ca_game_play_uci(g, "e2e4", err, sizeof err) == 1);
    CHECK(ca_game_play_uci(g, "e2e4", err, sizeof err) == 0);
    CHECK(std::strlen(err) > 0);
    CHECK(ca_game_side_to_move(g) == CA_BLACK);
    CHECK(ca_game_piece_at(g, 28) == 'P');  // e4
    CHECK(ca_game_piece_at(g, 99) == '?');

    int needed = ca_game_fen(g, nullptr, 0);
    CHECK(needed > 0);
    char small[8];
    int len = ca_game_fen(g, small, sizeof small);
    CHECK(len == needed);
    CHECK(std::strlen(small) == 7);

    char san[16];
    ca_game_san_at(g, 0, san, sizeof san);
    CHECK_EQ_STR(san, "e4");
    CHECK(ca_game_status(g) == CA_STATUS_ONGOING);
    ca_game_destroy(g);

    CHECK(ca_game_create("garbage", err, sizeof err) == nullptr);
    CHECK(std::strlen(err) > 0);

    uint64_t nodes = 0;
    CHECK(ca_perft(nullptr, 3, &nodes, err, sizeof err) == 1);
    CHECK(nodes == 8902);
    CHECK(ca_perft(nullptr, 99, &nodes, err, sizeof err) == 0);
}

int main(int argc, char** argv) {
    bool quick = argc > 1 && std::strcmp(argv[1], "--quick") == 0;
    testFen();
    testSan();
    testGameRules();
    testPgn();
    testCApi();
    testPerft(quick);
    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
