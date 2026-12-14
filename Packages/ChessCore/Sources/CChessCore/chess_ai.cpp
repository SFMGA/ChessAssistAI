#include "include/chess_ai.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "ca_internal.h"
#include "human_engine.h"
#include "json.h"
#include "live.h"
#include "maia.h"
#include "openings.h"
#include "review.h"
#include "uci.h"
#include "vision.h"

using namespace chessassist;

struct ca_maia {
    MaiaNetwork net;
};
struct ca_book {
    PolyglotBook book;
};
struct ca_eco {
    OpeningClassifier classifier;
};
struct ca_squares {
    std::array<vision::SquareDescriptor, 64> squares;
};
struct ca_classifier {
    vision::TemplateClassifier classifier;
};
struct ca_sync {
    LiveSynchronizer sync;
};

namespace {

char* toCString(const std::string& s) {
    char* out = static_cast<char*>(std::malloc(s.size() + 1));
    if (out == nullptr) return nullptr;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return out;
}

char* toCString(const Json& j) { return toCString(j.dump()); }

char* errorJson(const std::string& message) {
    Json j = Json::object();
    j["error"] = message;
    return toCString(j);
}

void writeError(const std::string& message, char* buf, int size) {
    if (buf == nullptr || size <= 0) return;
    size_t n = message.size() < static_cast<size_t>(size - 1) ? message.size() : static_cast<size_t>(size - 1);
    std::memcpy(buf, message.data(), n);
    buf[n] = '\0';
}

Json scoreJson(const UciScore& s) {
    Json j = Json::object();
    j["mate"] = s.isMate;
    j["score"] = s.value;
    return j;
}

UciScore scoreFrom(const Json& j) {
    UciScore s;
    s.valid = true;
    s.isMate = j.get("mate").boolean();
    s.value = j.get("score").integer();
    return s;
}

HumanStyle styleFrom(const Json& j) {
    HumanStyle s;
    const std::string& personality = j.get("personality").string();
    for (int i = 0; i <= static_cast<int>(Personality::Custom); ++i)
        if (personality == personalityName(static_cast<Personality>(i))) s = styleForPersonality(static_cast<Personality>(i));
    auto read = [&](const char* key, double& v) {
        if (j.get(key).type() == Json::Type::Number) v = std::max(0.0, std::min(1.0, j.get(key).number()));
    };
    read("aggressiveness", s.aggressiveness);
    read("tacticalAwareness", s.tacticalAwareness);
    read("positionalPreference", s.positionalPreference);
    read("exchangePreference", s.exchangePreference);
    read("kingSafety", s.kingSafety);
    read("pawnStructure", s.pawnStructure);
    read("openingFamiliarity", s.openingFamiliarity);
    read("endgameProficiency", s.endgameProficiency);
    read("riskTolerance", s.riskTolerance);
    read("moveDiversity", s.moveDiversity);
    return s;
}

Json styleJson(const HumanStyle& s) {
    Json j = Json::object();
    j["aggressiveness"] = s.aggressiveness;
    j["tacticalAwareness"] = s.tacticalAwareness;
    j["positionalPreference"] = s.positionalPreference;
    j["exchangePreference"] = s.exchangePreference;
    j["kingSafety"] = s.kingSafety;
    j["pawnStructure"] = s.pawnStructure;
    j["openingFamiliarity"] = s.openingFamiliarity;
    j["endgameProficiency"] = s.endgameProficiency;
    j["riskTolerance"] = s.riskTolerance;
    j["moveDiversity"] = s.moveDiversity;
    return j;
}

vision::Quad quadFrom(const double* c) {
    return vision::Quad{vision::Point{c[0], c[1]}, vision::Point{c[2], c[3]}, vision::Point{c[4], c[5]},
                        vision::Point{c[6], c[7]}};
}

vision::GrayImage imageFrom(const uint8_t* gray, int width, int height, int stride) {
    vision::GrayImage img(width, height);
    for (int y = 0; y < height; ++y) std::memcpy(&img.pixels[static_cast<size_t>(y) * width], gray + static_cast<size_t>(y) * stride, width);
    return img;
}

// Splits PGN text into single games at "[Event" tags (or treats it as one game).
std::vector<std::string> splitPgn(const std::string& text) {
    std::vector<std::string> games;
    std::istringstream in(text);
    std::string line, current;
    bool sawMoves = false;
    while (std::getline(in, line)) {
        bool tag = !line.empty() && line[0] == '[';
        if (tag && sawMoves && !current.empty()) {
            games.push_back(current);
            current.clear();
            sawMoves = false;
        }
        if (!tag && line.find_first_not_of(" \t\r") != std::string::npos) sawMoves = true;
        current += line + "\n";
    }
    if (!current.empty()) games.push_back(current);
    return games;
}

bool reviewInputFrom(const Json& j, ReviewInput& input, Game& game, std::string& error) {
    if (!game.loadPgn(j.get("pgn").string(), error)) return false;
    input.positions = game.positions();
    for (int i = 0; i < game.plyCount(); ++i) input.moves.push_back(game.moveAt(i));
    const Json& analysis = j.get("analysis");
    if (!analysis.isArray() || analysis.size() != input.positions.size()) {
        error = "analysis must have one entry per position (" + std::to_string(input.positions.size()) + ")";
        return false;
    }
    for (const Json& a : analysis.items()) {
        PlyAnalysis p;
        p.valid = a.get("valid").boolean();
        if (p.valid) {
            p.score = scoreFrom(a);
            p.bestMove = a.get("best").string();
            for (const Json& m : a.get("pv").items()) p.pv.push_back(m.string());
            p.depth = a.get("depth").integer();
            for (const Json& alt : a.get("alternatives").items())
                p.alternatives.emplace_back(alt.get("move").string(), scoreFrom(alt));
        }
        input.analysis.push_back(p);
    }
    for (const Json& b : j.get("book").items()) input.bookMoves.push_back(b.boolean());
    for (const Json& t : j.get("times").items()) input.moveTimeMs.push_back(t.integer(-1));
    if (!input.bookMoves.empty() && input.bookMoves.size() != input.moves.size()) {
        error = "book must have one entry per move";
        return false;
    }
    return true;
}

Json exerciseJson(const Exercise& e) {
    Json x = Json::object();
    x["fen"] = e.fen;
    x["solution"] = e.solutionUci;
    x["solutionSan"] = e.solutionSan;
    Json line = Json::array();
    for (auto& s : e.lineSan) line.push(s);
    x["line"] = line;
    Json acc = Json::array();
    for (auto& s : e.acceptableUci) acc.push(s);
    x["acceptable"] = acc;
    x["theme"] = e.theme;
    x["winLoss"] = e.winLossOfGameMove;
    x["played"] = e.playedSan;
    x["ply"] = e.ply;
    return x;
}

const char* syncEventName(SyncEventType t) {
    switch (t) {
        case SyncEventType::None: return "None";
        case SyncEventType::WaitingForStability: return "WaitingForStability";
        case SyncEventType::Obstructed: return "Obstructed";
        case SyncEventType::MisalignedBoard: return "MisalignedBoard";
        case SyncEventType::MoveApplied: return "MoveApplied";
        case SyncEventType::TakebackApplied: return "TakebackApplied";
        case SyncEventType::AmbiguousMove: return "AmbiguousMove";
        case SyncEventType::UnexplainedChange: return "UnexplainedChange";
        case SyncEventType::PromotionAssumed: return "PromotionAssumed";
    }
    return "None";
}

}  // namespace

extern "C" {

void ca_free_string(char* s) { std::free(s); }

// ---------------------------------------------------------------- Maia

ca_maia* ca_maia_load(const char* path, char* error_buf, int error_size) {
    if (path == nullptr) {
        writeError("no path", error_buf, error_size);
        return nullptr;
    }
    ca_maia* m = new ca_maia();
    std::string error;
    if (!m->net.loadFile(path, error)) {
        writeError(error, error_buf, error_size);
        delete m;
        return nullptr;
    }
    return m;
}

void ca_maia_free(ca_maia* net) { delete net; }

char* ca_maia_policy_json(const ca_maia* net, const ca_game* game) {
    if (net == nullptr || game == nullptr) return errorJson("missing network or game");
    PolicyResult r;
    std::string error;
    if (!evaluatePolicy(net->net, game->game.positions(), r, error)) return errorJson(error);
    Json j = Json::object();
    Json moves = Json::array();
    for (const PolicyMove& m : r.moves) {
        Json x = Json::object();
        x["uci"] = m.uci;
        x["san"] = moveToSan(game->game.position(), m.move);
        x["probability"] = static_cast<double>(m.probability);
        moves.push(x);
    }
    j["moves"] = moves;
    Json wdl = Json::array();
    for (float v : r.wdl) wdl.push(static_cast<double>(v));
    j["wdl"] = wdl;
    return toCString(j);
}

char* ca_human_choose_json(const ca_maia* target, const ca_maia* stronger, const ca_maia* weaker, const ca_game* game,
                           const char* style_json, uint64_t seed, int deterministic) {
    if (target == nullptr || game == nullptr) return errorJson("missing network or game");
    Json style = Json::object();
    std::string error;
    if (style_json != nullptr && style_json[0] != '\0' && !Json::parse(style_json, style, error))
        return errorJson("style: " + error);
    HumanSelectorInput in;
    in.target = &target->net;
    in.stronger = stronger ? &stronger->net : nullptr;
    in.weaker = weaker ? &weaker->net : nullptr;
    in.style = styleFrom(style);
    in.seed = seed;
    in.deterministic = deterministic != 0;
    HumanDecision d;
    if (!chooseHumanMove(in, game->game.positions(), d, error)) return errorJson(error);
    Json j = Json::object();
    j["move"] = d.chosenUci;
    j["san"] = d.chosenSan;
    j["temperature"] = d.temperature;
    j["referenceWeight"] = d.referenceWeight;
    j["endgame"] = d.endgamePhase;
    j["seed"] = static_cast<double>(d.seed);
    Json wdl = Json::array();
    for (float v : d.wdl) wdl.push(static_cast<double>(v));
    j["wdl"] = wdl;
    Json cands = Json::array();
    for (const HumanCandidate& c : d.candidates) {
        Json x = Json::object();
        x["uci"] = c.uci;
        x["san"] = c.san;
        x["model"] = c.modelProbability;
        if (c.referenceProbability >= 0) x["reference"] = c.referenceProbability;
        x["final"] = c.finalProbability;
        Json f = Json::array();
        if (c.features.check) f.push("check");
        if (c.features.capture) f.push("capture");
        if (c.features.castle) f.push("castle");
        if (c.features.promotion) f.push("promotion");
        if (c.features.exchange) f.push("exchange");
        if (c.features.enPrise) f.push("en prise");
        if (c.features.kingWalk) f.push("king walk");
        if (c.features.weakensKingShield) f.push("weakens king shelter");
        if (c.features.development) f.push("development");
        x["features"] = f;
        cands.push(x);
    }
    j["candidates"] = cands;
    j["style"] = styleJson(in.style);
    return toCString(j);
}

char* ca_personalities_json(void) {
    Json list = Json::array();
    for (int i = 0; i <= static_cast<int>(Personality::Custom); ++i) {
        Json p = Json::object();
        p["id"] = i;
        p["name"] = personalityName(static_cast<Personality>(i));
        p["style"] = styleJson(styleForPersonality(static_cast<Personality>(i)));
        list.push(p);
    }
    return toCString(list);
}

// ---------------------------------------------------------------- books and ECO

ca_book* ca_book_load(const char* path, char* error_buf, int error_size) {
    ca_book* b = new ca_book();
    std::string error;
    if (path == nullptr || !b->book.loadFile(path, error)) {
        writeError(path == nullptr ? "no path" : error, error_buf, error_size);
        delete b;
        return nullptr;
    }
    return b;
}

ca_book* ca_book_build_from_pgn(const char* pgn_text, int max_ply, int min_score, char* error_buf, int error_size) {
    if (pgn_text == nullptr) {
        writeError("no PGN", error_buf, error_size);
        return nullptr;
    }
    std::vector<Game> games;
    int index = 0;
    for (const std::string& text : splitPgn(pgn_text)) {
        ++index;
        Game g;
        std::string error;
        if (!g.loadPgn(text, error)) {
            writeError("game " + std::to_string(index) + ": " + error, error_buf, error_size);
            return nullptr;
        }
        games.push_back(g);
    }
    ca_book* b = new ca_book();
    b->book = PolyglotBook::build(games, max_ply, min_score);
    return b;
}

int ca_book_save(const ca_book* book, const char* path) {
    if (book == nullptr || path == nullptr) return 0;
    std::vector<uint8_t> bytes = book->book.serialize();
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return f.good() ? 1 : 0;
}

int ca_book_entry_count(const ca_book* book) { return book ? static_cast<int>(book->book.entryCount()) : 0; }
void ca_book_free(ca_book* book) { delete book; }

char* ca_book_moves_json(const ca_book* book, const ca_game* game) {
    if (book == nullptr || game == nullptr) return errorJson("missing book or game");
    Json list = Json::array();
    for (const BookMove& m : book->book.movesFor(game->game.position())) {
        Json x = Json::object();
        x["uci"] = m.uci;
        x["san"] = moveToSan(game->game.position(), m.move);
        x["weight"] = static_cast<int>(m.weight);
        list.push(x);
    }
    return toCString(list);
}

char* ca_book_choose_json(const ca_book* book, const ca_game* game, const char* options_json, uint64_t seed) {
    if (book == nullptr || game == nullptr) return errorJson("missing book or game");
    Json o = Json::object();
    std::string error;
    if (options_json != nullptr && options_json[0] != '\0' && !Json::parse(options_json, o, error))
        return errorJson("options: " + error);
    BookSelectionOptions opt;
    if (o.has("maxBookPly")) opt.maxBookPly = o.get("maxBookPly").integer();
    if (o.has("minWeight")) opt.minWeight = static_cast<uint16_t>(std::max(0, o.get("minWeight").integer()));
    for (const Json& e : o.get("excluded").items()) opt.excludedMoves.insert(e.string());
    if (o.has("weightExponent")) opt.weightExponent = o.get("weightExponent").number();
    for (const auto& m : o.get("human").members()) opt.humanProbability[m.first] = m.second.number();
    if (o.has("humanBlend")) opt.humanBlend = std::max(0.0, std::min(1.0, o.get("humanBlend").number()));
    for (const Json& e : o.get("repertoire").items()) opt.repertoire.insert(e.string());
    if (o.has("repertoireBonus")) opt.repertoireBonus = o.get("repertoireBonus").number();
    for (const auto& m : o.get("recent").members()) opt.recentUse[m.first] = m.second.integer();
    if (o.has("recentPenalty")) opt.recentPenalty = o.get("recentPenalty").number();
    BookChoice c = chooseBookMove(book->book.movesFor(game->game.position()), game->game.plyCount(), opt, seed);
    Json j = Json::object();
    j["found"] = c.found;
    if (c.found) {
        j["move"] = c.move.uci;
        j["san"] = moveToSan(game->game.position(), c.move.move);
        Json dist = Json::array();
        for (auto& d : c.distribution) {
            Json x = Json::object();
            x["uci"] = d.first.uci;
            x["probability"] = d.second;
            x["weight"] = static_cast<int>(d.first.weight);
            dist.push(x);
        }
        j["distribution"] = dist;
    }
    return toCString(j);
}

uint64_t ca_polyglot_key(const ca_game* game) { return game ? polyglotKey(game->game.position()) : 0; }

ca_eco* ca_eco_load(const char* tsv_text, char* error_buf, int error_size) {
    ca_eco* e = new ca_eco();
    std::string error;
    if (tsv_text == nullptr || !e->classifier.loadTsv(tsv_text, error)) {
        writeError(tsv_text == nullptr ? "no data" : error, error_buf, error_size);
        delete e;
        return nullptr;
    }
    return e;
}

void ca_eco_free(ca_eco* eco) { delete eco; }

char* ca_eco_classify_json(const ca_eco* eco, const ca_game* game) {
    Json j = Json::object();
    OpeningInfo info;
    if (eco != nullptr && game != nullptr && eco->classifier.classify(game->game.positions(), info)) {
        j["eco"] = info.eco;
        j["name"] = info.name;
        j["ply"] = info.ply;
    }
    return toCString(j);
}

char* ca_eco_lookup_json(const ca_eco* eco, const ca_game* game) {
    Json j = Json::object();
    OpeningInfo info;
    if (eco != nullptr && game != nullptr && eco->classifier.lookup(game->game.position(), info)) {
        j["eco"] = info.eco;
        j["name"] = info.name;
        j["ply"] = info.ply;
    }
    return toCString(j);
}

int ca_eco_is_theory(const ca_eco* eco, const ca_game* game) {
    return (eco != nullptr && game != nullptr && eco->classifier.isTheoryPosition(game->game.position())) ? 1 : 0;
}

char* ca_eco_search_json(const ca_eco* eco, const char* text, int limit) {
    Json list = Json::array();
    if (eco != nullptr && text != nullptr) {
        for (const OpeningInfo& o : eco->classifier.search(text, static_cast<size_t>(std::max(0, limit)))) {
            Json x = Json::object();
            x["eco"] = o.eco;
            x["name"] = o.name;
            Json moves = Json::array();
            for (auto& m : eco->classifier.movesFor(o.eco, o.name)) moves.push(m);
            x["moves"] = moves;
            list.push(x);
        }
    }
    return toCString(list);
}

// ---------------------------------------------------------------- UCI

char* ca_uci_parse_info_json(const char* line) {
    Json j = Json::object();
    UciInfo info;
    if (line != nullptr && parseUciInfo(line, info)) {
        j["depth"] = info.depth;
        j["seldepth"] = info.selDepth;
        j["multipv"] = info.multiPv;
        if (info.score.valid) {
            j["score"] = scoreJson(info.score);
            j["lowerbound"] = info.score.lowerBound;
            j["upperbound"] = info.score.upperBound;
        }
        if (info.hasWdl) {
            Json w = Json::array();
            for (int v : info.wdl) w.push(v);
            j["wdl"] = w;
        }
        j["nodes"] = static_cast<double>(info.nodes);
        j["nps"] = static_cast<double>(info.nps);
        j["time"] = static_cast<double>(info.timeMs);
        j["hashfull"] = info.hashFull;
        Json pv = Json::array();
        for (auto& m : info.pv) pv.push(m);
        j["pv"] = pv;
        if (!info.string.empty()) j["string"] = info.string;
    }
    return toCString(j);
}

char* ca_uci_parse_option_json(const char* line) {
    Json j = Json::object();
    UciOption o;
    if (line != nullptr && parseUciOption(line, o)) {
        j["name"] = o.name;
        j["type"] = o.type;
        j["default"] = o.defaultValue;
        if (o.hasMin) j["min"] = static_cast<double>(o.min);
        if (o.hasMax) j["max"] = static_cast<double>(o.max);
        Json vars = Json::array();
        for (auto& v : o.vars) vars.push(v);
        j["vars"] = vars;
    }
    return toCString(j);
}

// ---------------------------------------------------------------- review

char* ca_review_json(const char* input_json) {
    if (input_json == nullptr) return errorJson("no input");
    Json in;
    std::string error;
    if (!Json::parse(input_json, in, error)) return errorJson(error);
    ReviewInput input;
    Game game;
    if (!reviewInputFrom(in, input, game, error)) return errorJson(error);
    ReviewResult r;
    if (!reviewGame(input, r, error)) return errorJson(error);
    Json j = Json::object();
    Json moves = Json::array();
    for (const ReviewedMove& m : r.moves) {
        Json x = Json::object();
        x["ply"] = m.ply;
        x["san"] = m.san;
        x["uci"] = m.uci;
        x["white"] = m.mover == Color::White;
        x["class"] = moveClassName(m.moveClass);
        x["analysed"] = m.analysed;
        x["winBefore"] = m.winBefore;
        x["winAfter"] = m.winAfter;
        x["winLoss"] = m.winLoss;
        x["accuracy"] = m.accuracy;
        x["cpLoss"] = m.cpLoss;
        x["best"] = m.bestSan;
        x["explanation"] = m.explanation;
        moves.push(x);
    }
    j["moves"] = moves;
    for (int side = 0; side < 2; ++side) {
        const SideSummary& s = side == 0 ? r.white : r.black;
        Json x = Json::object();
        x["moves"] = s.moves;
        x["accuracy"] = s.accuracy;
        x["harmonicAccuracy"] = s.harmonicAccuracy;
        x["averageCpLoss"] = s.averageCpLoss;
        Json counts = Json::object();
        for (auto& c : s.counts) counts[moveClassName(c.first)] = c.second;
        x["counts"] = counts;
        Json phases = Json::array();
        for (int p = 0; p < 3; ++p) {
            Json ph = Json::object();
            ph["accuracy"] = s.phaseAccuracy[p];
            ph["moves"] = s.phaseMoves[p];
            phases.push(ph);
        }
        x["phases"] = phases;
        j[side == 0 ? "white" : "black"] = x;
    }
    Json critical = Json::array();
    for (int p : r.criticalPlies) critical.push(p);
    j["critical"] = critical;
    Json graph = Json::array();
    for (double v : r.evaluationGraph) graph.push(v);  // NaN becomes null
    j["graph"] = graph;
    for (int side = 0; side < 2; ++side) {
        Json ex = Json::array();
        for (const Exercise& e : exercisesFromReview(input, r, side == 0 ? Color::White : Color::Black)) ex.push(exerciseJson(e));
        j[side == 0 ? "exercisesWhite" : "exercisesBlack"] = ex;
    }
    return toCString(j);
}

char* ca_profile_add_game_json(const char* profile_json, const char* review_input_json, int player,
                               const char* opening_name, const char* result) {
    Json p, in;
    std::string error;
    if (!Json::parse(profile_json && profile_json[0] ? profile_json : "{}", p, error)) return errorJson(error);
    if (!Json::parse(review_input_json ? review_input_json : "", in, error)) return errorJson(error);
    PlayerProfile profile;
    profile.games = p.get("games").integer();
    profile.moves = p.get("moves").integer();
    profile.accuracySum = p.get("accuracySum").number();
    profile.cpLossSum = p.get("cpLossSum").number();
    for (int i = 0; i < 3; ++i) {
        profile.phaseAccuracySum[i] = p.get("phaseAccuracySum").at(i).number();
        profile.phaseMoves[i] = p.get("phaseMoves").at(i).integer();
    }
    for (int c = 0; c <= static_cast<int>(MoveClass::MissedOpportunity); ++c) {
        int v = p.get("counts").get(moveClassName(static_cast<MoveClass>(c))).integer();
        if (v) profile.counts[static_cast<MoveClass>(c)] = v;
    }
    profile.missedTactics = p.get("missedTactics").integer();
    for (const auto& o : p.get("openings").members())
        profile.openings[o.first] = {o.second.get("games").integer(), o.second.get("points").number()};
    profile.totalTimeMs = static_cast<long>(p.get("totalTimeMs").number());
    profile.timedMoves = p.get("timedMoves").integer();
    profile.longThinks = p.get("longThinks").integer();

    ReviewInput input;
    Game game;
    if (!reviewInputFrom(in, input, game, error)) return errorJson(error);
    ReviewResult r;
    if (!reviewGame(input, r, error)) return errorJson(error);
    addGameToProfile(profile, input, r, player == 1 ? Color::Black : Color::White, opening_name ? opening_name : "",
                     result ? result : "*");

    Json out = Json::object();
    out["games"] = profile.games;
    out["moves"] = profile.moves;
    out["accuracySum"] = profile.accuracySum;
    out["cpLossSum"] = profile.cpLossSum;
    Json pas = Json::array(), pm = Json::array();
    for (int i = 0; i < 3; ++i) {
        pas.push(profile.phaseAccuracySum[i]);
        pm.push(profile.phaseMoves[i]);
    }
    out["phaseAccuracySum"] = pas;
    out["phaseMoves"] = pm;
    Json counts = Json::object();
    for (auto& c : profile.counts) counts[moveClassName(c.first)] = c.second;
    out["counts"] = counts;
    out["missedTactics"] = profile.missedTactics;
    Json openings = Json::object();
    for (auto& o : profile.openings) {
        Json x = Json::object();
        x["games"] = o.second.first;
        x["points"] = o.second.second;
        openings[o.first] = x;
    }
    out["openings"] = openings;
    out["totalTimeMs"] = static_cast<double>(profile.totalTimeMs);
    out["timedMoves"] = profile.timedMoves;
    out["longThinks"] = profile.longThinks;
    Json insights = Json::array();
    for (auto& s : profileInsights(profile)) insights.push(s);
    out["insights"] = insights;
    return toCString(out);
}

char* ca_exercise_hint(const char* exercise_json, int level) {
    Json e;
    std::string error;
    if (exercise_json == nullptr || !Json::parse(exercise_json, e, error)) return toCString(std::string());
    Exercise ex;
    ex.solutionUci = e.get("solution").string();
    ex.solutionSan = e.get("solutionSan").string();
    ex.theme = e.get("theme").string();
    for (const Json& s : e.get("line").items()) ex.lineSan.push_back(s.string());
    if (ex.solutionUci.size() < 4) return toCString(std::string());
    return toCString(exerciseHint(ex, level));
}

// ---------------------------------------------------------------- vision

int ca_vision_warp(const uint8_t* gray, int width, int height, int stride, const double* corners, int size, uint8_t* out) {
    if (gray == nullptr || corners == nullptr || out == nullptr || width <= 0 || height <= 0 || stride < width) return 0;
    vision::GrayImage warped;
    if (!vision::warpBoard(imageFrom(gray, width, height, stride), quadFrom(corners), size, warped)) return 0;
    std::memcpy(out, warped.pixels.data(), warped.pixels.size());
    return 1;
}

int ca_vision_quad_plausible(const double* corners, int width, int height) {
    return corners != nullptr && vision::isPlausibleBoardQuad(quadFrom(corners), width, height) ? 1 : 0;
}

ca_squares* ca_vision_describe(const uint8_t* rectified, int size) {
    if (rectified == nullptr || size < 16) return nullptr;
    vision::GrayImage img(size, size);
    std::memcpy(img.pixels.data(), rectified, img.pixels.size());
    ca_squares* s = new ca_squares();
    s->squares = vision::describeSquares(img);
    return s;
}

void ca_vision_squares_free(ca_squares* s) { delete s; }

void ca_vision_change_scores(const ca_squares* reference, const ca_squares* current, float* out64) {
    if (reference == nullptr || current == nullptr || out64 == nullptr) return;
    std::array<float, 64> scores = vision::changeScores(reference->squares, current->squares);
    std::memcpy(out64, scores.data(), sizeof(float) * 64);
}

double ca_vision_mean_abs_diff(const uint8_t* a, const uint8_t* b, int count) {
    if (a == nullptr || b == nullptr || count <= 0) return 255.0;
    double sum = 0;
    for (int i = 0; i < count; ++i) sum += std::abs(static_cast<int>(a[i]) - b[i]);
    return sum / count;
}

double ca_vision_grid_alignment(const uint8_t* rectified, int size) {
    if (rectified == nullptr || size < 32) return 0;
    vision::GrayImage img(size, size);
    std::memcpy(img.pixels.data(), rectified, img.pixels.size());
    return vision::gridAlignment(img);
}

int ca_vision_locate_digital(const uint8_t* gray, int width, int height, int stride, int min_size, int* x, int* y,
                             int* size) {
    if (gray == nullptr || width <= 0 || height <= 0 || stride < width) return 0;
    vision::BoardLocation loc = vision::locateDigitalBoard(imageFrom(gray, width, height, stride), min_size);
    if (!loc.found) return 0;
    if (x) *x = loc.x;
    if (y) *y = loc.y;
    if (size) *size = loc.size;
    return 1;
}

ca_classifier* ca_classifier_calibrate(const uint8_t* rectified, int size, const char* placement, char* error_buf,
                                       int error_size) {
    if (rectified == nullptr || size < 64) {
        writeError("invalid image", error_buf, error_size);
        return nullptr;
    }
    vision::GrayImage img(size, size);
    std::memcpy(img.pixels.data(), rectified, img.pixels.size());
    std::string p = placement ? std::string(placement) : vision::placementFromFen(kStartFen);
    ca_classifier* c = new ca_classifier();
    std::string error;
    if (!c->classifier.calibrate(img, p, error)) {
        writeError(error, error_buf, error_size);
        delete c;
        return nullptr;
    }
    return c;
}

void ca_classifier_free(ca_classifier* c) { delete c; }

void ca_classifier_classify(const ca_classifier* c, const uint8_t* rectified, int size, char* labels64,
                            float* confidence64) {
    if (c == nullptr || rectified == nullptr || size < 64) return;
    vision::GrayImage img(size, size);
    std::memcpy(img.pixels.data(), rectified, img.pixels.size());
    vision::TemplateClassifier::Result r = c->classifier.classify(img);
    if (labels64) std::memcpy(labels64, r.labels.data(), 64);
    if (confidence64) std::memcpy(confidence64, r.confidence.data(), sizeof(float) * 64);
}

void ca_classifier_learn(ca_classifier* c, const uint8_t* rectified, int size, const char* placement) {
    if (c == nullptr || rectified == nullptr || placement == nullptr || size < 64) return;
    vision::GrayImage img(size, size);
    std::memcpy(img.pixels.data(), rectified, img.pixels.size());
    c->classifier.learn(img, std::string(placement, 64));
}

int ca_vision_white_at_bottom(const uint8_t* rectified, int size) {
    if (rectified == nullptr || size < 64) return 1;
    vision::GrayImage img(size, size);
    std::memcpy(img.pixels.data(), rectified, img.pixels.size());
    return vision::TemplateClassifier::whiteAtBottom(img) ? 1 : 0;
}

// ---------------------------------------------------------------- live

ca_sync* ca_sync_create(const ca_game* start, float change_threshold, int stable_frames) {
    if (start == nullptr) return nullptr;
    SyncConfig config;
    if (change_threshold > 0) config.changeThreshold = change_threshold;
    if (stable_frames > 0) config.stableFramesRequired = stable_frames;
    ca_sync* s = new ca_sync();
    s->sync = LiveSynchronizer(start->game, config);
    return s;
}

void ca_sync_free(ca_sync* s) { delete s; }

char* ca_sync_process(ca_sync* s, int stable, int obstructed, int aligned, const float* change, const float* change_prev,
                      const char* labels, const float* confidence) {
    if (s == nullptr) return errorJson("no synchroniser");
    FrameObservation f;
    f.stable = stable != 0;
    f.obstructed = obstructed != 0;
    f.aligned = aligned != 0;
    if (change) {
        f.hasChangeScores = true;
        std::memcpy(f.change.data(), change, sizeof(float) * 64);
    }
    if (change_prev) {
        f.hasPreviousChange = true;
        std::memcpy(f.changeVsPrevious.data(), change_prev, sizeof(float) * 64);
    }
    if (labels && confidence) {
        f.hasLabels = true;
        std::memcpy(f.labels.data(), labels, 64);
        std::memcpy(f.confidence.data(), confidence, sizeof(float) * 64);
    }
    SyncEvent ev = s->sync.process(f);
    Json j = Json::object();
    j["type"] = syncEventName(ev.type);
    if (!ev.uci.empty()) j["uci"] = ev.uci;
    if (!ev.san.empty()) j["san"] = ev.san;
    Json cands = Json::array();
    for (auto& c : ev.candidates) cands.push(c);
    j["candidates"] = cands;
    Json squares = Json::array();
    for (int sq : ev.squares) squares.push(sq);
    j["squares"] = squares;
    j["generation"] = static_cast<double>(s->sync.generation());
    return toCString(j);
}

int ca_sync_apply_user_move(ca_sync* s, const char* uci, char* error_buf, int error_size) {
    if (s == nullptr || uci == nullptr) return 0;
    std::string error;
    if (s->sync.applyUserMove(uci, error)) return 1;
    writeError(error, error_buf, error_size);
    return 0;
}

int ca_sync_undo(ca_sync* s) { return s && s->sync.undoLastMove() ? 1 : 0; }
uint64_t ca_sync_generation(const ca_sync* s) { return s ? s->sync.generation() : 0; }
int ca_sync_needs_reference(const ca_sync* s) { return s && s->sync.needsNewReference() ? 1 : 0; }
void ca_sync_reference_taken(ca_sync* s) {
    if (s) s->sync.referenceTaken();
}

ca_game* ca_sync_copy_game(const ca_sync* s) {
    if (s == nullptr) return nullptr;
    ca_game* g = new ca_game();
    g->game = s->sync.game();
    return g;
}

char* ca_session_capabilities_json(int type, int source, int game_finished) {
    if (type < 0 || type > static_cast<int>(SessionType::ImportedMediaReview) || source < 0 ||
        source > static_cast<int>(InputSource::Manual))
        return errorJson("unknown session type or source");
    SessionCapabilities c = capabilitiesFor(static_cast<SessionType>(type), static_cast<InputSource>(source), game_finished != 0);
    Json j = Json::object();
    j["sourceAllowed"] = c.sourceAllowed;
    j["liveEngineAnalysis"] = c.liveEngineAnalysis;
    j["liveHumanProbabilities"] = c.liveHumanProbabilities;
    j["hints"] = c.hints;
    j["automatedMoves"] = c.automatedMoves;
    j["recording"] = c.recording;
    j["postGameAnalysis"] = c.postGameAnalysis;
    j["assistanceLabel"] = c.assistanceLabel;
    j["reason"] = c.reason;
    return toCString(j);
}

}  // extern "C"
