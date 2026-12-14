// Maia network and human engine tests. Usage: maia_tests <dir with maia-XXXX.pb.gz>
#include <chrono>
#include <cmath>
#include <map>
#include <string>

#include "game.h"
#include "human_engine.h"
#include "maia.h"
#include "test_util.h"

using namespace chessassist;

static std::vector<Position> historyOf(const char* fen, std::initializer_list<const char*> moves) {
    Game g;
    std::string error;
    if (fen != nullptr) g.setup(fen, error);
    for (const char* m : moves) g.playUci(m, error);
    return g.positions();
}

static void testLoadErrors() {
    MaiaNetwork net;
    std::string error;
    CHECK(!net.load({}, error));
    CHECK(!error.empty());
    std::vector<uint8_t> garbage = {0x1f, 0x8b, 1, 2, 3, 4};
    CHECK(!net.load(garbage, error));
    CHECK(!net.loadFile("/nonexistent.pb.gz", error));
    CHECK(!net.loaded());
}

static void testPolicyBasics(const MaiaNetwork& net) {
    PolicyResult r;
    std::string error;
    CHECK(evaluatePolicy(net, historyOf(nullptr, {}), r, error));
    CHECK(r.moves.size() == 20);
    double sum = 0;
    for (auto& m : r.moves) sum += m.probability;
    CHECK_NEAR(sum, 1.0, 1e-5);
    CHECK_EQ_STR(r.moves[0].uci, "e2e4");  // published Maia-1100 behaviour from the start position
    CHECK_NEAR(r.wdl[0] + r.wdl[1] + r.wdl[2], 1.0, 1e-5);

    // Illegal moves never appear: in check, only evasions.
    auto h = historyOf("4k3/8/8/8/8/8/3q4/4K3 w - - 0 1", {});
    CHECK(evaluatePolicy(net, h, r, error));
    CHECK(r.moves.size() == legalMoves(h.back()).size());
    for (auto& m : r.moves) CHECK(m.uci == "e1d2" || m.uci == "e1f1" || m.uci == "e1d1" || m.uci == "e1f2");

    // No legal moves -> error, not a fabricated move.
    auto mate = historyOf(nullptr, {"f2f3", "e7e5", "g2g4", "d8h4"});
    CHECK(!evaluatePolicy(net, mate, r, error));
    CHECK(!error.empty());

    // Black to move, castling and promotions get valid indices.
    auto castle = historyOf("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", {});
    for (const Move& m : legalMoves(castle.back())) CHECK(policyIndexForMove(castle.back(), m) >= 0);
    auto promo = historyOf("4k3/1P6/8/8/8/8/6p1/4K3 b - - 0 50", {});
    for (const Move& m : legalMoves(promo.back())) CHECK(policyIndexForMove(promo.back(), m) >= 0);
}

static void testEncoding() {
    std::vector<float> planes(112 * 64);
    // Start position: no history fill, White to move.
    encodeClassicalPlanes(historyOf(nullptr, {}), planes.data());
    auto at = [&](int plane, int sq) { return planes[plane * 64 + sq]; };
    CHECK(at(0, 8) == 1.0f);    // our pawn a2
    CHECK(at(5, 4) == 1.0f);    // our king e1
    CHECK(at(11, 60) == 1.0f);  // their king e8
    CHECK(at(13, 8) == 0.0f);   // history plane 1 empty (no fill for startpos)
    CHECK(at(104, 0) == 1.0f && at(107, 63) == 1.0f);
    CHECK(at(108, 0) == 0.0f);
    CHECK(at(111, 17) == 1.0f);

    // After 1.e4 Black to move: board mirrored, ours = black.
    encodeClassicalPlanes(historyOf(nullptr, {"e2e4"}), planes.data());
    CHECK(at(0, 8) == 1.0f);           // black pawn a7 seen from Black's side
    CHECK(at(6, 28 ^ 56) == 1.0f);     // white pawn e4 mirrored -> e5
    CHECK(at(13 + 6, 12 ^ 56) == 1.0f);// previous position: white pawn on e2
    CHECK(at(108, 5) == 1.0f);

    // FEN start: history is filled with copies; en passant pawn put back.
    encodeClassicalPlanes(historyOf("rnbqkbnr/ppp1pppp/8/8/3pP3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 3", {}), planes.data());
    int e4m = 28 ^ 56, e2m = 12 ^ 56;
    CHECK(at(6, e4m) == 1.0f);           // current: white pawn on e4
    CHECK(at(13 + 6, e2m) == 1.0f);      // filled copy: back on e2
    CHECK(at(13 + 6, e4m) == 0.0f);

    // Repetition plane after a knight shuffle.
    encodeClassicalPlanes(historyOf(nullptr, {"g1f3", "g8f6", "f3g1", "f6g8"}), planes.data());
    CHECK(at(12, 0) == 1.0f);
    CHECK(at(109, 0) == 4.0f);  // rule50 plane holds the raw half-move count
}

static void testHumanEngine(const MaiaNetwork& net1100, const MaiaNetwork& net1900) {
    std::string error;
    HumanSelectorInput in;
    in.target = &net1100;
    in.stronger = &net1900;
    in.weaker = nullptr;
    auto start = historyOf(nullptr, {});

    // Deterministic mode with neutral style returns Maia's top move.
    in.deterministic = true;
    HumanDecision d;
    CHECK(chooseHumanMove(in, start, d, error));
    CHECK_EQ_STR(d.chosenUci, "e2e4");
    double sum = 0;
    for (auto& c : d.candidates) sum += c.finalProbability;
    CHECK_NEAR(sum, 1.0, 1e-9);
    CHECK_NEAR(d.temperature, 1.0 * (1.3 - 0.6 * 0.5), 1e-12);

    // Neutral style outside the opening: final distribution equals the model's.
    auto mid = historyOf("r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", {});
    in.deterministic = false;
    CHECK(chooseHumanMove(in, mid, d, error));
    for (auto& c : d.candidates) CHECK_NEAR(c.finalProbability, c.modelProbability, 1e-6);
    CHECK(d.referenceWeight == 0.0);

    // Same seed -> same move; sampling follows the distribution.
    in.seed = 42;
    HumanDecision a, b;
    CHECK(chooseHumanMove(in, mid, a, error));
    CHECK(chooseHumanMove(in, mid, b, error));
    CHECK_EQ_STR(a.chosenUci, b.chosenUci);
    std::map<std::string, int> counts;
    const int trials = 400;
    for (int seed = 1; seed <= trials; ++seed) {
        in.seed = static_cast<uint64_t>(seed);
        CHECK(chooseHumanMove(in, mid, d, error));
        counts[d.chosenUci]++;
    }
    CHECK(counts.size() >= 3);  // not always the same move
    double topShare = static_cast<double>(counts[a.candidates[0].uci]) / trials;
    CHECK(std::fabs(topShare - a.candidates[0].finalProbability) < 0.08);

    // Aggressive attacker puts more probability on checks and captures than Balanced.
    auto sharp = historyOf("r1bqk2r/pppp1ppp/2n2n2/2b1p3/2B1P3/3P1N2/PPP2PPP/RNBQK2R w KQkq - 1 5", {});
    auto mass = [&](Personality p) {
        HumanSelectorInput x = in;
        x.style = styleForPersonality(p);
        x.deterministic = true;
        HumanDecision dd;
        chooseHumanMove(x, sharp, dd, error);
        double m = 0;
        for (auto& c : dd.candidates)
            if (c.features.check || c.features.capture || c.features.kingApproach > 0) m += c.finalProbability;
        return m;
    };
    double balanced = mass(Personality::Balanced), aggressive = mass(Personality::AggressiveAttacker);
    std::printf("   aggressive-move mass: balanced %.3f, aggressive %.3f\n", balanced, aggressive);
    CHECK(aggressive > balanced);

    // King safety: Defensive specialist favours castling more than Balanced.
    auto castleProb = [&](Personality p) {
        HumanSelectorInput x = in;
        x.style = styleForPersonality(p);
        HumanDecision dd;
        chooseHumanMove(x, sharp, dd, error);
        for (auto& c : dd.candidates)
            if (c.features.castle) return c.finalProbability;
        return 0.0;
    };
    CHECK(castleProb(Personality::DefensiveSpecialist) > castleProb(Personality::Balanced));

    // Low diversity concentrates probability on the top move.
    HumanSelectorInput sharpIn = in;
    sharpIn.style.moveDiversity = 0.0;
    HumanDecision low, high;
    CHECK(chooseHumanMove(sharpIn, mid, low, error));
    sharpIn.style.moveDiversity = 1.0;
    CHECK(chooseHumanMove(sharpIn, mid, high, error));
    CHECK(low.candidates[0].finalProbability > high.candidates[0].finalProbability);

    // Tactical awareness > 0.5 blends with the stronger model.
    HumanSelectorInput tact = in;
    tact.style.tacticalAwareness = 1.0;
    CHECK(chooseHumanMove(tact, mid, d, error));
    CHECK_NEAR(d.referenceWeight, 0.7, 1e-12);
    bool hasRef = true;
    for (auto& c : d.candidates) hasRef = hasRef && c.referenceProbability >= 0.0;
    CHECK(hasRef);
    // Asking for a weaker blend without a weaker model leaves the distribution alone.
    tact.style.tacticalAwareness = 0.0;
    CHECK(chooseHumanMove(tact, mid, d, error));
    CHECK(d.referenceWeight == 0.0);

    CHECK(isEndgame(historyOf("8/8/3k4/8/8/4K3/4P3/8 w - - 0 1", {}).back()));
    CHECK(!isEndgame(start.back()));
}

static void testFeatures() {
    auto f = [](const char* fen, const char* uci) {
        Position p;
        std::string e;
        parseFen(fen, p, e);
        Move m;
        findLegalMoveByUci(p, uci, m);
        return computeMoveFeatures(p, m);
    };
    CHECK(f("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", "h5f7").check);
    CHECK(f("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", "h5f7").capture);
    CHECK(f("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1g1").castle);
    CHECK(f("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "g1f3").development);
    // Queen to a square attacked by a pawn is en prise.
    CHECK(f("rnbqkbnr/pppp1ppp/8/4p3/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 2", "d1g4").enPrise == false);
    CHECK(f("rnbqkbnr/pppp1ppp/8/4p3/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 2", "g2g4").enPrise == false);
    CHECK(f("rnbqkbnr/ppp2ppp/8/3pp3/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 3", "d1h5").enPrise == false);
    CHECK(f("rnbqkbnr/ppp1pppp/8/3p4/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 2", "b1c3").enPrise == false);
    CHECK(f("rnbqkbnr/ppp1pppp/8/3p4/8/2N5/PPPPPPPP/R1BQKBNR w KQkq - 0 2", "c3b5").enPrise == false);
    CHECK(f("rnbqkbnr/pp2pppp/8/2pp4/8/2N5/PPPPPPPP/R1BQKBNR w KQkq - 0 3", "c3d5").enPrise);  // Qxd5 wins the knight
    CHECK(f("rnbqkbnr/pp2pppp/2p5/3p4/8/2N5/PPPPPPPP/R1BQKBNR w KQkq - 0 3", "c3b5").enPrise);  // pawn takes knight
    CHECK(f("6k1/5ppp/8/8/8/8/5PPP/6K1 w - - 0 1", "g2g4").weakensKingShield);
    CHECK(f("4k3/8/8/8/8/8/3QK3/8 w - - 0 1", "e2f3").kingWalk);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: maia_tests <maia weights dir>\n");
        return 2;
    }
    std::string dir = argv[1];
    testLoadErrors();
    testEncoding();
    testFeatures();
    MaiaNetwork n1100, n1900;
    std::string error;
    auto t0 = std::chrono::steady_clock::now();
    CHECK(n1100.loadFile(dir + "/maia-1100.pb.gz", error));
    double loadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK(n1900.loadFile(dir + "/maia-1900.pb.gz", error));
    CHECK(n1100.channels() == 64 && n1100.blocks() == 6);
    for (int r = 1100; r <= 1900; r += 100) {
        MaiaNetwork n;
        bool ok = n.loadFile(dir + "/maia-" + std::to_string(r) + ".pb.gz", error);
        CHECK(ok);
        if (!ok) std::printf("   maia-%d: %s\n", r, error.c_str());
    }
    std::vector<float> planes(112 * 64), logits(1858);
    float wdl[3];
    encodeClassicalPlanes(historyOf(nullptr, {}), planes.data());
    t0 = std::chrono::steady_clock::now();
    const int runs = 50;
    for (int i = 0; i < runs; ++i) n1100.forward(planes.data(), logits.data(), wdl);
    double inferMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / runs;
    std::printf("   load %.1f ms, inference %.2f ms per position (this machine)\n", loadMs, inferMs);
    testPolicyBasics(n1100);
    testHumanEngine(n1100, n1900);
    return finishTests();
}
