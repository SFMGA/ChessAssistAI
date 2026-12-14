// Tests for Polyglot books, ECO, UCI parsing, JSON, review, session policy and the C API.
// Usage: analysis_tests <eco.tsv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "chess_ai.h"
#include "game.h"
#include "json.h"
#include "live.h"
#include "openings.h"
#include "review.h"
#include "test_util.h"
#include "uci.h"

using namespace chessassist;

static Game play(std::initializer_list<const char*> moves, const char* fen = nullptr) {
    Game g;
    std::string e;
    if (fen) g.setup(fen, e);
    for (const char* m : moves) g.playUci(m, e);
    return g;
}

static void testPolyglotKeys() {
    // Published Polyglot test vectors.
    struct V { std::initializer_list<const char*> moves; uint64_t key; };
    const V vectors[] = {
        {{}, 0x463b96181691fc9cULL},
        {{"e2e4"}, 0x823c9b50fd114196ULL},
        {{"e2e4", "d7d5"}, 0x0756b94461c50fb0ULL},
        {{"e2e4", "d7d5", "e4e5"}, 0x662fafb965db29d4ULL},
        {{"e2e4", "d7d5", "e4e5", "f7f5"}, 0x22a48b5a8e47ff78ULL},
        {{"e2e4", "d7d5", "e4e5", "f7f5", "e1e2"}, 0x652a607ca3f242c1ULL},
        {{"e2e4", "d7d5", "e4e5", "f7f5", "e1e2", "e8f7"}, 0x00fdd303c946bdd9ULL},
        {{"a2a4", "b7b5", "h2h4", "b5b4", "c2c4"}, 0x3c8123ea7b067637ULL},
        {{"a2a4", "b7b5", "h2h4", "b5b4", "c2c4", "b4c3", "a1a3"}, 0x5c3f9b829b279560ULL},
    };
    for (const V& v : vectors) {
        Game g = play(v.moves);
        bool ok = polyglotKey(g.position()) == v.key;
        CHECK(ok);
        if (!ok) std::printf("   key %016llx expected %016llx\n", (unsigned long long)polyglotKey(g.position()), (unsigned long long)v.key);
    }
}

static void testBookRoundTrip() {
    std::vector<Game> games;
    std::string e;
    const char* lines[][6] = {{"e2e4", "e7e5", "g1f3", nullptr}, {"e2e4", "c7c5", nullptr}, {"d2d4", "d7d5", nullptr},
                              {"e2e4", "e7e5", "f1c4", nullptr}};
    const char* results[] = {"1-0", "0-1", "1/2-1/2", "1-0"};
    for (int i = 0; i < 4; ++i) {
        Game g;
        for (int k = 0; lines[i][k]; ++k) g.playUci(lines[i][k], e);
        std::string pgn = g.pgn();
        size_t star = pgn.rfind('*');
        pgn.replace(star, 1, results[i]);
        Game r;
        CHECK(r.loadPgn(pgn, e));
        games.push_back(r);
    }
    PolyglotBook book = PolyglotBook::build(games, 10, 1);
    CHECK(book.entryCount() > 0);
    std::vector<uint8_t> bytes = book.serialize();
    PolyglotBook loaded;
    CHECK(loaded.loadBytes(bytes, e));
    CHECK(loaded.entryCount() == book.entryCount());
    std::vector<BookMove> start = loaded.movesFor(startPosition());
    // e4: win (2) + loss (0) + win (2) = 4 ; d4: draw = 1.
    CHECK(start.size() == 2);
    CHECK_EQ_STR(start[0].uci, "e2e4");
    CHECK(start[0].weight == 4 && start[1].weight == 1);

    // Castling is stored king-takes-rook and comes back as normal UCI.
    Game c = play({}, "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    Move oo;
    findLegalMoveByUci(c.position(), "e1g1", oo);
    CHECK(encodePolyglotMove(c.position(), oo) == ((7) | (0 << 3) | (4 << 6) | (0 << 9)));

    // Corrupt files are rejected.
    std::vector<uint8_t> bad(bytes.begin(), bytes.end() - 3);
    CHECK(!loaded.loadBytes(bad, e));
    if (bytes.size() >= 32) {
        std::vector<uint8_t> unsorted = bytes;
        std::swap_ranges(unsorted.begin(), unsorted.begin() + 16, unsorted.end() - 16);
        PolyglotBook u;
        bool sorted = book.entries().front().key == book.entries().back().key;
        if (!sorted) CHECK(!u.loadBytes(unsorted, e));
    }

    // Selection: deterministic per seed, honours exclusions, depth and repertoire.
    BookSelectionOptions opt;
    BookChoice a = chooseBookMove(start, 0, opt, 7), b = chooseBookMove(start, 0, opt, 7);
    CHECK(a.found && a.move.uci == b.move.uci);
    CHECK_NEAR(a.distribution[0].second, 0.8, 1e-9);
    opt.excludedMoves.insert("e2e4");
    CHECK_EQ_STR(chooseBookMove(start, 0, opt, 1).move.uci, "d2d4");
    opt.excludedMoves.clear();
    CHECK(!chooseBookMove(start, 30, opt, 1).found);
    opt.weightExponent = 0.0;
    CHECK_NEAR(chooseBookMove(start, 0, opt, 1).distribution[0].second, 0.5, 1e-9);
    opt.weightExponent = 1.0;
    opt.humanProbability = {{"e2e4", 0.1}, {"d2d4", 0.9}};
    opt.humanBlend = 1.0;
    CHECK_NEAR(chooseBookMove(start, 0, opt, 1).distribution[0].second, 0.9, 1e-9);
    opt.humanBlend = 0.0;
    opt.recentUse = {{"e2e4", 3}};
    opt.recentPenalty = 1.0;  // 4 / 8 = 0.5 vs 1
    BookChoice r = chooseBookMove(start, 0, opt, 1);
    CHECK_EQ_STR(r.distribution[0].first.uci, "d2d4");
    int e4 = 0;
    BookSelectionOptions plain;
    for (uint64_t seed = 1; seed <= 1000; ++seed) e4 += chooseBookMove(start, 0, plain, seed).move.uci == "e2e4";
    CHECK(e4 > 740 && e4 < 860);  // expected 800
}

static void testEco(const std::string& tsvPath) {
    std::ifstream f(tsvPath);
    std::stringstream ss;
    ss << f.rdbuf();
    OpeningClassifier eco;
    std::string e;
    CHECK(eco.loadTsv(ss.str(), e));
    if (!e.empty()) std::printf("   %s\n", e.c_str());
    CHECK(eco.size() > 3000);
    OpeningInfo info;
    Game sicilian = play({"e2e4", "c7c5", "g1f3", "d7d6", "d2d4", "c5d4", "f3d4", "g8f6", "b1c3", "a7a6"});
    CHECK(eco.classify(sicilian.positions(), info));
    CHECK_EQ_STR(info.eco, "B90");
    CHECK(info.name.find("Najdorf") != std::string::npos);
    // Transposition: 1.d4 Nf6 2.c4 e6 3.Nc3 Bb4 (Nimzo-Indian) reached via 1.c4 e6 2.Nc3 Nf6 3.d4 Bb4.
    Game t = play({"c2c4", "e7e6", "b1c3", "g8f6", "d2d4", "f8b4"});
    CHECK(eco.classify(t.positions(), info));
    CHECK(info.name.find("Nimzo-Indian") != std::string::npos);
    // Every position along a named line is theory, named or not; a random one is not.
    // (Index 0 is the start position, before any move, and is not part of any line.)
    for (size_t i = 1; i < sicilian.positions().size(); ++i) CHECK(eco.isTheoryPosition(sicilian.positions()[i]));
    CHECK(eco.isTheoryPosition(t.position()));
    Game odd = play({"a2a3", "h7h6", "h2h3", "a7a6", "a3a4"});
    CHECK(!eco.isTheoryPosition(odd.position()));
    CHECK(!eco.search("najdorf", 5).empty());
    CHECK(!eco.loadTsv("A00\tBroken\te2e5\n", e));
}

static void testUci() {
    UciInfo info;
    CHECK(parseUciInfo("info depth 14 seldepth 29 multipv 2 score cp -37 lowerbound wdl 100 800 100 nodes 788483 nps 1507615 hashfull 133 tbhits 0 time 523 pv g1f3 b8c6 f1b5", info));
    CHECK(info.depth == 14 && info.selDepth == 29 && info.multiPv == 2);
    CHECK(info.score.valid && !info.score.isMate && info.score.value == -37 && info.score.lowerBound);
    CHECK(info.hasWdl && info.wdl[1] == 800);
    CHECK(info.nodes == 788483 && info.nps == 1507615 && info.timeMs == 523 && info.hashFull == 133);
    CHECK(info.pv.size() == 3 && info.pv[2] == "f1b5");
    CHECK(parseUciInfo("info depth 6 score mate -3 pv h5f7", info) && info.score.isMate && info.score.value == -3);
    CHECK(parseUciInfo("info string NNUE evaluation using nn-1a298aa575a0.nnue", info));
    CHECK_EQ_STR(info.string, "NNUE evaluation using nn-1a298aa575a0.nnue");
    CHECK(!parseUciInfo("bestmove e2e4", info));
    std::string best, ponder;
    CHECK(parseUciBestMove("bestmove g1f3 ponder b8c6", best, ponder) && best == "g1f3" && ponder == "b8c6");
    CHECK(parseUciBestMove("bestmove e7e8q", best, ponder) && best == "e7e8q" && ponder.empty());
    UciOption o;
    CHECK(parseUciOption("option name Hash type spin default 16 min 1 max 33554432", o));
    CHECK(o.name == "Hash" && o.type == "spin" && o.defaultValue == "16" && o.hasMax && o.max == 33554432);
    CHECK(parseUciOption("option name Personality type combo default --- var Tal var Petrosian var Mikhail Tal", o));
    CHECK(o.vars.size() == 3 && o.vars[2] == "Mikhail Tal");
    CHECK(parseUciOption("option name Clear Hash type button", o) && o.name == "Clear Hash");
    CHECK(parseUciOption("option name EvalFile type string default <empty>", o) && o.defaultValue.empty());
    UciScore s{true, false, 50, false, false};
    CHECK(scoreForWhite(s, false).value == -50);
}

static void testJson() {
    Json j;
    std::string e;
    CHECK(Json::parse(R"({"a":[1,2.5,"x\né"],"b":{"c":true,"d":null}})", j, e));
    CHECK(j.get("a").size() == 3 && j.get("a").at(1).number() == 2.5);
    CHECK_EQ_STR(j.get("a").at(2).string(), "x\n\xc3\xa9");
    CHECK(j.get("b").get("c").boolean());
    Json back;
    CHECK(Json::parse(j.dump(), back, e));
    CHECK_EQ_STR(back.dump(), j.dump());
    CHECK(!Json::parse("{\"a\":}", j, e));
    CHECK(!Json::parse("[1,2", j, e));
    CHECK(!Json::parse("1 2", j, e));
    std::string deep(100, '[');
    CHECK(!Json::parse(deep, j, e));
}

static PlyAnalysis an(int cp, const char* best, std::initializer_list<const char*> pv, bool mate = false) {
    PlyAnalysis a;
    a.valid = true;
    a.score.valid = true;
    a.score.isMate = mate;
    a.score.value = cp;
    a.bestMove = best;
    for (const char* m : pv) a.pv.push_back(m);
    a.depth = 20;
    return a;
}

static void testReview() {
    CHECK_NEAR(winPercentFromScore(UciScore{true, false, 0, false, false}), 50.0, 1e-9);
    CHECK(winPercentFromScore(UciScore{true, true, 3, false, false}) == 100.0);
    CHECK(winPercentFromScore(UciScore{true, true, -2, false, false}) == 0.0);
    CHECK_NEAR(moveAccuracy(0), 100.0, 1e-3);
    CHECK(moveAccuracy(30) < moveAccuracy(10));

    // 1.e4 e5 2.Qh5 Nc6 3.Bc4 Nf6?? 4.Qxf7#  (analysis numbers are synthetic but self-consistent)
    Game g = play({"e2e4", "e7e5", "d1h5", "b8c6", "f1c4", "g8f6", "h5f7"});
    ReviewInput in;
    in.positions = g.positions();
    for (int i = 0; i < g.plyCount(); ++i) in.moves.push_back(g.moveAt(i));
    in.analysis = {an(30, "e2e4", {"e2e4"}),   an(-30, "e7e5", {"e7e5"}),     an(30, "g1f3", {"g1f3"}),
                   an(-20, "b8c6", {"b8c6"}),  an(10, "f1c4", {"f1c4", "g7g6"}), an(0, "g7g6", {"g7g6", "h5f3"}),
                   an(1, "h5f7", {"h5f7"}, true), PlyAnalysis()};
    in.bookMoves = {true, true, false, false, false, false, false};
    ReviewResult r;
    std::string e;
    CHECK(reviewGame(in, r, e));
    CHECK(r.moves.size() == 7);
    CHECK(r.moves[0].moveClass == MoveClass::Book);
    CHECK(r.moves[2].moveClass == MoveClass::Excellent);  // Qh5: 30 -> 20, small loss
    CHECK(r.moves[5].moveClass == MoveClass::Blunder);    // Nf6 allows mate
    CHECK_EQ_STR(r.moves[5].bestSan, "g6");
    CHECK(r.moves[5].explanation.find("allows mate") != std::string::npos);
    CHECK(r.moves[5].explanation.find("Qxf7#") != std::string::npos);
    CHECK(r.moves[6].moveClass == MoveClass::Best);
    CHECK(r.evaluationGraph.back() == 100.0);  // White delivered mate
    CHECK(!r.criticalPlies.empty() && r.criticalPlies[0] == 5);
    CHECK(r.black.counts[MoveClass::Blunder] == 1);

    // Wrong sizes are rejected.
    ReviewInput badIn = in;
    badIn.analysis.pop_back();
    CHECK(!reviewGame(badIn, r, e));

    // Exercises and hints.
    CHECK(reviewGame(in, r, e));
    std::vector<Exercise> ex = exercisesFromReview(in, r, Color::Black);
    CHECK(ex.size() == 1);
    if (!ex.empty()) {
        CHECK_EQ_STR(ex[0].solutionUci, "g7g6");
        CHECK(exerciseAccepts(ex[0], "g7g6") && !exerciseAccepts(ex[0], "g8f6"));
        CHECK(exerciseHint(ex[0], 2).find("g7") != std::string::npos);
        CHECK(exerciseHint(ex[0], 3).find("g6") != std::string::npos);
    }

    // Missed opportunity: Black blunders with ...Bxd1, then White recaptures instead of
    // playing the winning Bxf7+ (analysis numbers chosen for the test).
    Game m = play({"e2e4", "e7e5", "g1f3", "d7d6", "f1c4", "c8g4", "b1c3", "h7h6", "f3e5", "g4d1", "e1d1"});
    CHECK(m.plyCount() == 11);
    ReviewInput mi;
    mi.positions = m.positions();
    for (int i = 0; i < m.plyCount(); ++i) mi.moves.push_back(m.moveAt(i));
    for (size_t i = 0; i < mi.positions.size(); ++i) mi.analysis.push_back(an(20, "a2a3", {}));
    mi.analysis[9] = an(100, "d6e5", {"d6e5"});    // Black to move, better after dxe5
    mi.analysis[10] = an(900, "c4f7", {"c4f7"});   // after ...Bxd1: White wins with Bxf7+
    mi.analysis[11] = an(-350, "h6h5", {});        // after Kxd1: White only +3.5
    ReviewResult mr;
    CHECK(reviewGame(mi, mr, e));
    CHECK(mr.moves[9].moveClass == MoveClass::Blunder);
    CHECK(mr.moves[10].moveClass == MoveClass::MissedOpportunity);
    CHECK(mr.moves[10].explanation.find("Bxf7+") != std::string::npos);
    // The engine's own move is never a missed opportunity, even when the next analysis
    // reports a lower score (depth noise).
    mi.analysis[10] = an(900, "e1d1", {"e1d1"});
    CHECK(reviewGame(mi, mr, e));
    CHECK(mr.moves[10].moveClass == MoveClass::Best);

    // Profile.
    PlayerProfile p;
    addGameToProfile(p, in, r, Color::Black, "King's Pawn Game", "1-0");
    CHECK(p.games == 1 && p.counts[MoveClass::Blunder] == 1 && p.missedTactics == 0);
    std::vector<std::string> insights = profileInsights(p);
    CHECK(!insights.empty());
}

static void testSessionPolicy() {
    SessionCapabilities c = capabilitiesFor(SessionType::ScreenCaptureRecording, InputSource::ScreenCapture, false);
    CHECK(c.sourceAllowed && !c.liveEngineAnalysis && !c.liveHumanProbabilities && !c.hints && !c.automatedMoves);
    CHECK(c.recording && !c.postGameAnalysis);
    c = capabilitiesFor(SessionType::ScreenCaptureRecording, InputSource::ScreenCapture, true);
    CHECK(!c.liveEngineAnalysis && c.postGameAnalysis);
    c = capabilitiesFor(SessionType::PhysicalBoardRecording, InputSource::Camera, false);
    CHECK(!c.liveEngineAnalysis && !c.hints);
    c = capabilitiesFor(SessionType::LocalHumanVsHuman, InputSource::AppBoard, false);
    CHECK(!c.liveEngineAnalysis && !c.automatedMoves);
    c = capabilitiesFor(SessionType::PhysicalBoardTraining, InputSource::Camera, false);
    CHECK(c.liveEngineAnalysis && c.assistanceLabel.find("ASSISTED") != std::string::npos && !c.automatedMoves);
    c = capabilitiesFor(SessionType::OfflineVsAI, InputSource::AppBoard, false);
    CHECK(c.liveEngineAnalysis && c.automatedMoves);
    // Screen capture can never be used to get live assistance, whatever the session type.
    for (int t = 0; t <= static_cast<int>(SessionType::ImportedMediaReview); ++t) {
        SessionCapabilities x = capabilitiesFor(static_cast<SessionType>(t), InputSource::ScreenCapture, false);
        CHECK(!x.liveEngineAnalysis && !x.hints && !x.automatedMoves);
        SessionCapabilities y = capabilitiesFor(static_cast<SessionType>(t), InputSource::Camera, false);
        CHECK(!y.automatedMoves);
    }
    c = capabilitiesFor(SessionType::OfflineVsAI, InputSource::Camera, false);
    CHECK(!c.sourceAllowed && !c.liveEngineAnalysis);
}

static void testCApi() {
    char err[256];
    ca_game* g = ca_game_create(nullptr, err, sizeof err);
    char* s = ca_uci_parse_info_json("info depth 3 score cp 12 pv e2e4");
    Json j;
    std::string e;
    CHECK(Json::parse(s, j, e) && j.get("depth").integer() == 3 && j.get("score").get("score").integer() == 12);
    ca_free_string(s);
    s = ca_session_capabilities_json(7, 2, 0);
    CHECK(Json::parse(s, j, e) && !j.get("liveEngineAnalysis").boolean());
    ca_free_string(s);
    s = ca_session_capabilities_json(99, 0, 0);
    CHECK(Json::parse(s, j, e) && j.has("error"));
    ca_free_string(s);
    s = ca_personalities_json();
    CHECK(Json::parse(s, j, e) && j.size() == 12);
    ca_free_string(s);
    CHECK(ca_polyglot_key(g) == 0x463b96181691fc9cULL);

    // Review through JSON with the mate example.
    const char* input = R"({"pgn":"1. e4 e5 2. Qh5 Nc6 3. Bc4 Nf6 4. Qxf7# 1-0",
      "analysis":[{"valid":true,"mate":false,"score":30,"best":"e2e4","pv":["e2e4"]},
                  {"valid":true,"mate":false,"score":-30,"best":"e7e5","pv":["e7e5"]},
                  {"valid":true,"mate":false,"score":30,"best":"g1f3","pv":["g1f3"]},
                  {"valid":true,"mate":false,"score":20,"best":"b8c6","pv":["b8c6"]},
                  {"valid":true,"mate":false,"score":10,"best":"f1c4","pv":["f1c4"]},
                  {"valid":true,"mate":false,"score":0,"best":"g7g6","pv":["g7g6","h5f3"]},
                  {"valid":true,"mate":true,"score":1,"best":"h5f7","pv":["h5f7"]},
                  {"valid":false}]})";
    s = ca_review_json(input);
    CHECK(Json::parse(s, j, e));
    CHECK(!j.has("error"));
    CHECK_EQ_STR(j.get("moves").at(5).get("class").string(), "Blunder");
    CHECK(j.get("exercisesBlack").size() == 1);
    char* hint = ca_exercise_hint(j.get("exercisesBlack").at(0).dump().c_str(), 1);
    CHECK(std::strlen(hint) > 0);
    ca_free_string(hint);
    ca_free_string(s);
    s = ca_profile_add_game_json("{}", input, 1, "Scholar's mate", "1-0");
    CHECK(Json::parse(s, j, e) && j.get("games").integer() == 1 && j.get("insights").size() >= 1);
    char* again = ca_profile_add_game_json(s, input, 1, "Scholar's mate", "1-0");
    CHECK(Json::parse(again, j, e) && j.get("games").integer() == 2);
    ca_free_string(again);
    ca_free_string(s);
    s = ca_review_json("{\"pgn\":\"1. e4\",\"analysis\":[]}");
    CHECK(Json::parse(s, j, e) && j.has("error"));
    ca_free_string(s);
    char* lookup = ca_eco_lookup_json(nullptr, g);
    CHECK(Json::parse(lookup, j, e) && j.size() == 0);
    ca_free_string(lookup);
    ca_game_destroy(g);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: analysis_tests <eco.tsv>\n");
        return 2;
    }
    testPolyglotKeys();
    testBookRoundTrip();
    testEco(argv[1]);
    testUci();
    testJson();
    testReview();
    testSessionPolicy();
    testCApi();
    return finishTests();
}
