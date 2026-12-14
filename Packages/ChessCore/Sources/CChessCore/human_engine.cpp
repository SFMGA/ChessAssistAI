#include "human_engine.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <random>
#include <unordered_map>

namespace chessassist {

namespace {

int pieceValue(char p) {
    switch (std::tolower(static_cast<unsigned char>(p))) {
        case 'p': return 1;
        case 'n': return 3;
        case 'b': return 3;
        case 'r': return 5;
        case 'q': return 9;
        case 'k': return 100;
        default: return 0;
    }
}

bool isWhite(char p) { return p >= 'A' && p <= 'Z'; }

int findKing(const Position& pos, Color c) {
    char k = c == Color::White ? 'K' : 'k';
    for (int sq = 0; sq < 64; ++sq)
        if (pos.board[sq] == k) return sq;
    return -1;
}

int chebyshev(int a, int b) { return std::max(std::abs(a % 8 - b % 8), std::abs(a / 8 - b / 8)); }

double centreDistance(int sq) {
    double f = sq % 8 - 3.5, r = sq / 8 - 3.5;
    return std::max(std::fabs(f), std::fabs(r));
}

// Value of the cheapest piece of `by` that can legally capture on `square`, 0 if none.
// A dummy enemy pawn is placed on the square so that captures onto it are generated.
// Heuristic: if `by` would be in check in the probe, only check evasions are seen.
int cheapestAttacker(const Position& pos, int square, Color by) {
    Position probe = pos;
    probe.sideToMove = by;
    probe.epSquare = -1;
    char target = probe.board[square];
    if (target == '.' || isWhite(target) == (by == Color::White)) probe.board[square] = by == Color::White ? 'p' : 'P';
    int best = 0;
    for (const Move& m : legalMoves(probe)) {
        if (m.to != square) continue;
        int v = pieceValue(probe.board[m.from]);
        if (best == 0 || v < best) best = v;
    }
    return best;
}

int pawnsOnFile(const Position& pos, int file, char pawn) {
    int n = 0;
    for (int r = 0; r < 8; ++r) n += pos.board[r * 8 + file] == pawn;
    return n;
}

bool queensOnBoard(const Position& pos) {
    for (int sq = 0; sq < 64; ++sq)
        if (pos.board[sq] == 'Q' || pos.board[sq] == 'q') return true;
    return false;
}

}  // namespace

bool isEndgame(const Position& pos) {
    int material[2] = {0, 0};
    bool queens = false;
    for (int sq = 0; sq < 64; ++sq) {
        char p = pos.board[sq];
        if (p == '.' || p == 'P' || p == 'p' || p == 'K' || p == 'k') continue;
        material[isWhite(p) ? 0 : 1] += pieceValue(p);
        queens = queens || p == 'Q' || p == 'q';
    }
    // No queens and at most rook + minor each, or very little material overall.
    return (!queens && material[0] <= 8 && material[1] <= 8) || (material[0] + material[1] <= 13);
}

MoveFeatures computeMoveFeatures(const Position& pos, const Move& move) {
    MoveFeatures f;
    const Color us = pos.sideToMove;
    const Color them = opposite(us);
    const char piece = pos.board[move.from];
    const char kind = static_cast<char>(std::tolower(static_cast<unsigned char>(piece)));
    Position after = applyMove(pos, move);

    char captured = move.isEnPassant ? (us == Color::White ? 'p' : 'P') : pos.board[move.to];
    f.capture = captured != '.';
    f.castle = move.isCastle;
    f.promotion = move.promotion != 0;
    f.check = isInCheck(after, them);
    if (f.capture) f.exchange = pieceValue(captured) == pieceValue(piece) && kind != 'p';

    const int movedValue = move.promotion ? pieceValue(move.promotion) : pieceValue(piece);
    if (kind != 'k') {
        int attacker = cheapestAttacker(after, move.to, them);
        if (attacker > 0) {
            int defender = cheapestAttacker(after, move.to, us);
            int gain = f.capture ? pieceValue(captured) : 0;
            if ((attacker < movedValue && movedValue - gain > 0) || (defender == 0 && movedValue > gain)) f.enPrise = true;
        }
    }

    int enemyKing = findKing(pos, them);
    if (enemyKing >= 0 && kind != 'k') {
        f.kingApproach = (chebyshev(move.from, enemyKing) - chebyshev(move.to, enemyKing)) / 7.0;
    }
    f.centralization = (centreDistance(move.from) - centreDistance(move.to)) / 3.0;

    if (kind == 'k' && !move.isCastle && queensOnBoard(pos)) f.kingWalk = true;
    int ownKing = findKing(pos, us);
    if (kind == 'p' && ownKing >= 0) {
        int homeRank = us == Color::White ? 0 : 7;
        int fromRank = move.from / 8;
        bool kingHome = ownKing / 8 == homeRank;
        bool shieldRank = us == Color::White ? (fromRank == 1 || fromRank == 2) : (fromRank == 6 || fromRank == 5);
        if (kingHome && shieldRank && std::abs(move.from % 8 - ownKing % 8) <= 1 && (ownKing % 8 <= 2 || ownKing % 8 >= 5))
            f.weakensKingShield = true;
    }
    if ((kind == 'n' || kind == 'b') && pos.fullmoveNumber <= 15) {
        int backRank = us == Color::White ? 0 : 7;
        f.development = move.from / 8 == backRank && move.to / 8 != backRank;
    }

    if (kind == 'p' && f.capture) {
        char pawn = us == Color::White ? 'P' : 'p';
        int toFile = move.to % 8;
        f.createsDoubledPawn = pawnsOnFile(after, toFile, pawn) >= 2 && pawnsOnFile(pos, toFile, pawn) >= 1;
    }
    if (kind == 'p') {
        char pawn = us == Color::White ? 'P' : 'p';
        int fromFile = move.from % 8;
        // Moving off a file can leave a neighbour without support.
        for (int df = -1; df <= 1; df += 2) {
            int file = fromFile + df;
            if (file < 0 || file > 7 || pawnsOnFile(after, file, pawn) == 0) continue;
            bool supportLeft = file > 0 && pawnsOnFile(after, file - 1, pawn) > 0;
            bool supportRight = file < 7 && pawnsOnFile(after, file + 1, pawn) > 0;
            bool hadLeft = file > 0 && pawnsOnFile(pos, file - 1, pawn) > 0;
            bool hadRight = file < 7 && pawnsOnFile(pos, file + 1, pawn) > 0;
            if (!supportLeft && !supportRight && (hadLeft || hadRight)) f.createsIsolatedPawn = true;
        }
    }
    return f;
}

HumanStyle styleForPersonality(Personality p) {
    HumanStyle s;
    switch (p) {
        case Personality::Balanced:
        case Personality::Custom:
            break;
        case Personality::AggressiveAttacker:
            s.aggressiveness = 0.85; s.riskTolerance = 0.7; s.kingSafety = 0.4;
            break;
        case Personality::PositionalStrategist:
            s.positionalPreference = 0.85; s.aggressiveness = 0.35; s.pawnStructure = 0.8; s.riskTolerance = 0.35;
            break;
        case Personality::DefensiveSpecialist:
            s.kingSafety = 0.9; s.riskTolerance = 0.2; s.aggressiveness = 0.3;
            break;
        case Personality::TacticalPlayer:
            s.tacticalAwareness = 0.8; s.aggressiveness = 0.65;
            break;
        case Personality::GambitSpecialist:
            s.riskTolerance = 0.9; s.aggressiveness = 0.75; s.positionalPreference = 0.6;
            break;
        case Personality::EndgameSpecialist:
            s.exchangePreference = 0.8; s.endgameProficiency = 0.9;
            break;
        case Personality::CreativePlayer:
            s.moveDiversity = 0.8; s.riskTolerance = 0.6;
            break;
        case Personality::ClassicalPlayer:
            s.positionalPreference = 0.7; s.kingSafety = 0.65; s.pawnStructure = 0.65; s.openingFamiliarity = 0.75;
            break;
        case Personality::RiskAverse:
            s.riskTolerance = 0.1; s.kingSafety = 0.75; s.moveDiversity = 0.35;
            break;
        case Personality::Counterattacking:
            s.kingSafety = 0.65; s.aggressiveness = 0.6; s.riskTolerance = 0.45;
            break;
    }
    return s;
}

const char* personalityName(Personality p) {
    static const char* names[] = {"Balanced", "Aggressive attacker", "Positional strategist", "Defensive specialist",
                                  "Tactical player", "Gambit specialist", "Endgame specialist", "Creative player",
                                  "Classical player", "Risk-averse player", "Counterattacking player", "Custom"};
    int i = static_cast<int>(p);
    return (i >= 0 && i <= 11) ? names[i] : "Unknown";
}

bool chooseHumanMove(const HumanSelectorInput& input, const std::vector<Position>& history, HumanDecision& out,
                     std::string& error) {
    out = HumanDecision();
    if (input.target == nullptr) {
        error = "no target network";
        return false;
    }
    PolicyResult target;
    if (!evaluatePolicy(*input.target, history, target, error)) return false;
    const Position& pos = history.back();
    const HumanStyle& s = input.style;
    out.endgamePhase = isEndgame(pos);
    for (int i = 0; i < 3; ++i) out.wdl[i] = target.wdl[i];

    // Blend weight toward a stronger or weaker model (geometric mixture in log space).
    double tactical = (s.tacticalAwareness - 0.5) * 2.0;
    double endgame = out.endgamePhase ? (s.endgameProficiency - 0.5) * 2.0 : 0.0;
    double blend = std::fabs(endgame) > std::fabs(tactical) ? endgame : tactical;
    const MaiaNetwork* reference = blend > 0 ? input.stronger : (blend < 0 ? input.weaker : nullptr);
    PolicyResult ref;
    std::unordered_map<std::string, double> refProb;
    if (reference != nullptr && std::fabs(blend) > 1e-9) {
        if (!evaluatePolicy(*reference, history, ref, error)) return false;
        for (const PolicyMove& m : ref.moves) refProb[m.uci] = m.probability;
        out.referenceWeight = 0.7 * std::fabs(blend);
    }

    double temperature = 0.25 + 1.5 * s.moveDiversity;
    if (pos.fullmoveNumber <= 10) temperature *= (1.3 - 0.6 * s.openingFamiliarity);
    out.temperature = temperature;
    out.seed = input.seed;

    auto tilt = [](double setting) { return (setting - 0.5) * 2.0; };
    const double aggression = tilt(s.aggressiveness), positional = tilt(s.positionalPreference),
                 exchanges = tilt(s.exchangePreference), safety = tilt(s.kingSafety),
                 structure = tilt(s.pawnStructure), risk = tilt(s.riskTolerance);

    std::vector<double> scores;
    for (const PolicyMove& pm : target.moves) {
        HumanCandidate c;
        c.uci = pm.uci;
        c.san = moveToSan(pos, pm.move);
        c.modelProbability = pm.probability;
        c.features = computeMoveFeatures(pos, pm.move);
        double logp = std::log(std::max(static_cast<double>(pm.probability), 1e-12));
        if (out.referenceWeight > 0) {
            auto it = refProb.find(pm.uci);
            c.referenceProbability = it != refProb.end() ? it->second : 0.0;
            logp = (1.0 - out.referenceWeight) * logp + out.referenceWeight * std::log(std::max(c.referenceProbability, 1e-12));
        }
        const MoveFeatures& f = c.features;
        double score = logp;
        score += aggression * (1.0 * f.check + 0.3 * f.capture + 0.6 * f.kingApproach);
        score += risk * 1.0 * f.enPrise;
        score += exchanges * 1.0 * f.exchange;
        score += safety * (0.8 * f.castle - 1.0 * f.kingWalk - 0.8 * f.weakensKingShield);
        score += positional * (0.6 * f.development + 0.4 * f.centralization);
        score -= structure * (0.7 * f.createsDoubledPawn + 0.5 * f.createsIsolatedPawn);
        scores.push_back(score / temperature);
        out.candidates.push_back(c);
    }
    double maxScore = *std::max_element(scores.begin(), scores.end());
    double sum = 0.0;
    for (double& v : scores) sum += (v = std::exp(v - maxScore));
    for (size_t i = 0; i < scores.size(); ++i) out.candidates[i].finalProbability = scores[i] / sum;

    std::vector<size_t> order(out.candidates.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return out.candidates[a].finalProbability > out.candidates[b].finalProbability;
    });
    std::vector<HumanCandidate> sorted;
    for (size_t i : order) sorted.push_back(out.candidates[i]);
    out.candidates = std::move(sorted);

    size_t pick = 0;
    if (!input.deterministic) {
        std::mt19937_64 rng(input.seed);
        double r = std::uniform_real_distribution<double>(0.0, 1.0)(rng);
        double acc = 0.0;
        pick = out.candidates.size() - 1;
        for (size_t i = 0; i < out.candidates.size(); ++i) {
            acc += out.candidates[i].finalProbability;
            if (r < acc) {
                pick = i;
                break;
            }
        }
    }
    out.chosenUci = out.candidates[pick].uci;
    out.chosenSan = out.candidates[pick].san;
    return true;
}

}  // namespace chessassist
