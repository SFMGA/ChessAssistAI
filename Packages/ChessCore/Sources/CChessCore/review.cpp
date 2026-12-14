#include "review.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "human_engine.h"

namespace chessassist {

namespace {

const double kNan = std::nan("");

int material(const Position& p, Color c) {
    int total = 0;
    for (int sq = 0; sq < 64; ++sq) {
        char x = p.board[sq];
        if (x == '.') continue;
        bool white = x >= 'A' && x <= 'Z';
        if (white != (c == Color::White)) continue;
        switch (std::tolower(static_cast<unsigned char>(x))) {
            case 'p': total += 1; break;
            case 'n': case 'b': total += 3; break;
            case 'r': total += 5; break;
            case 'q': total += 9; break;
            default: break;
        }
    }
    return total;
}

int clampedCp(const UciScore& s) {
    if (s.isMate) return s.value > 0 ? 1000 : -1000;
    return std::max(-1000, std::min(1000, s.value));
}

std::string describeScore(const UciScore& s) {
    char buf[64];
    if (s.isMate) {
        if (s.value > 0) std::snprintf(buf, sizeof buf, "mate in %d", s.value);
        else std::snprintf(buf, sizeof buf, "getting mated in %d", -s.value);
    } else {
        std::snprintf(buf, sizeof buf, "%+.2f", s.value / 100.0);
    }
    return buf;
}

// Replays UCI moves from pos; stops at the first illegal move.
std::vector<std::string> sanLine(Position pos, const std::vector<std::string>& uci, size_t maxPlies,
                                 Position* end = nullptr) {
    std::vector<std::string> out;
    for (size_t i = 0; i < uci.size() && i < maxPlies; ++i) {
        Move m;
        if (!findLegalMoveByUci(pos, uci[i], m)) break;
        out.push_back(moveToSan(pos, m));
        pos = applyMove(pos, m);
    }
    if (end) *end = pos;
    return out;
}

std::string joinLine(const Position& start, const std::vector<std::string>& sans) {
    std::string s;
    int number = start.fullmoveNumber;
    Color side = start.sideToMove;
    for (size_t i = 0; i < sans.size(); ++i) {
        if (side == Color::White) s += std::to_string(number) + ". ";
        else if (i == 0) s += std::to_string(number) + "... ";
        s += sans[i];
        if (i + 1 < sans.size()) s += ' ';
        if (side == Color::Black) ++number;
        side = opposite(side);
    }
    return s;
}

const char* pieceNameForSan(const std::string& san) {
    if (san.empty()) return "piece";
    switch (san[0]) {
        case 'N': return "knight";
        case 'B': return "bishop";
        case 'R': return "rook";
        case 'Q': return "queen";
        case 'K': return "king";
        case 'O': return "king";
        default: return "pawn";
    }
}

std::string themeFor(const Position& pos, const Move& best, const UciScore& score) {
    if (score.isMate && score.value > 0) return "mate";
    Position after = applyMove(pos, best);
    if (isInCheck(after, after.sideToMove)) return "check";
    if (pos.board[best.to] != '.' || best.isEnPassant) return "capture";
    if (best.promotion) return "promotion";
    return "quiet";
}

}  // namespace

const char* moveClassName(MoveClass c) {
    switch (c) {
        case MoveClass::Book: return "Book";
        case MoveClass::Best: return "Best";
        case MoveClass::Excellent: return "Excellent";
        case MoveClass::Good: return "Good";
        case MoveClass::Inaccuracy: return "Inaccuracy";
        case MoveClass::Mistake: return "Mistake";
        case MoveClass::Blunder: return "Blunder";
        case MoveClass::MissedOpportunity: return "Missed opportunity";
    }
    return "Unknown";
}

double winPercentFromScore(const UciScore& s) {
    if (s.isMate) return s.value > 0 ? 100.0 : 0.0;  // "mate 0" = side to move is mated
    double cp = std::max(-1000, std::min(1000, s.value));
    return 50.0 + 50.0 * (2.0 / (1.0 + std::exp(-0.00368208 * cp)) - 1.0);
}

double moveAccuracy(double winLoss) {
    double a = 103.1668 * std::exp(-0.04354 * winLoss) - 3.1669;
    return std::max(0.0, std::min(100.0, a));
}

bool reviewGame(const ReviewInput& in, ReviewResult& out, std::string& error) {
    out = ReviewResult();
    const size_t n = in.moves.size();
    if (in.positions.size() != n + 1 || in.analysis.size() != n + 1) {
        error = "review input needs one position and one analysis per position (moves + 1)";
        return false;
    }
    if (!in.bookMoves.empty() && in.bookMoves.size() != n) {
        error = "bookMoves must have one entry per move";
        return false;
    }

    // White's win % after each ply, for the graph.
    auto whiteWin = [&](size_t i) -> double {
        const Position& p = in.positions[i];
        std::vector<Move> legal = legalMoves(p);
        if (legal.empty()) {
            if (!isInCheck(p, p.sideToMove)) return 50.0;
            return p.sideToMove == Color::White ? 0.0 : 100.0;
        }
        if (!in.analysis[i].valid) return kNan;
        double w = winPercentFromScore(in.analysis[i].score);
        return p.sideToMove == Color::White ? w : 100.0 - w;
    };
    for (size_t i = 0; i <= n; ++i) out.evaluationGraph.push_back(whiteWin(i));

    double previousOpponentLoss = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const Position& before = in.positions[i];
        const Position& after = in.positions[i + 1];
        const Move& move = in.moves[i];
        ReviewedMove r;
        r.ply = static_cast<int>(i);
        r.mover = before.sideToMove;
        r.uci = moveToUci(move);
        r.san = moveToSan(before, move);
        r.endgame = isEndgame(before);

        const PlyAnalysis& a = in.analysis[i];
        double afterWhite = out.evaluationGraph[i + 1];
        bool onlyMove = legalMoves(before).size() == 1;
        bool book = !in.bookMoves.empty() && in.bookMoves[i];
        if (a.valid && !std::isnan(afterWhite)) {
            r.analysed = true;
            r.winBefore = winPercentFromScore(a.score);
            r.winAfter = r.mover == Color::White ? afterWhite : 100.0 - afterWhite;
            r.winLoss = std::max(0.0, r.winBefore - r.winAfter);
            r.accuracy = moveAccuracy(r.winLoss);
            int bestCp = clampedCp(a.score);
            int afterCp;
            std::vector<Move> legalAfter = legalMoves(after);
            if (legalAfter.empty()) afterCp = isInCheck(after, after.sideToMove) ? 1000 : 0;
            else afterCp = -clampedCp(in.analysis[i + 1].score);
            r.cpLoss = std::max(0, bestCp - afterCp);
            Move best;
            if (findLegalMoveByUci(before, a.bestMove, best)) r.bestSan = moveToSan(before, best);

            bool isBest = r.uci == a.bestMove || onlyMove;
            if (book) r.moveClass = MoveClass::Book;
            else if (isBest) r.moveClass = MoveClass::Best;
            else if (r.winLoss < 2) r.moveClass = MoveClass::Excellent;
            else if (r.winLoss < 5) r.moveClass = MoveClass::Good;
            else if (r.winLoss < 10) r.moveClass = MoveClass::Inaccuracy;
            else if (r.winLoss < 20) r.moveClass = MoveClass::Mistake;
            else r.moveClass = MoveClass::Blunder;

            bool decided = r.winAfter >= 90.0 || r.winBefore <= 10.0;
            if (decided && (r.moveClass == MoveClass::Mistake || r.moveClass == MoveClass::Blunder))
                r.moveClass = MoveClass::Inaccuracy;
            // Never for the engine's move or a forced move: depth noise between consecutive
            // analyses can make even the best move show a loss.
            if (!book && !isBest && previousOpponentLoss >= 10.0 && r.winLoss >= 5.0 && r.winLoss < 20.0)
                r.moveClass = MoveClass::MissedOpportunity;

            // Grounded explanation.
            if (r.moveClass != MoveClass::Best && r.moveClass != MoveClass::Book && !r.bestSan.empty()) {
                std::string text;
                std::vector<std::string> bestLine = sanLine(before, a.pv, 6);
                text = "Engine preferred " + r.bestSan + " (" + describeScore(a.score) + ")";
                if (bestLine.size() > 1) text += ", line: " + joinLine(before, bestLine);
                text += ".";
                const PlyAnalysis& reply = in.analysis[i + 1];
                if (!legalAfter.empty() && reply.valid) {
                    UciScore afterForMover = reply.score;
                    afterForMover.value = -reply.score.value;
                    text += " After " + r.san + " the evaluation is " + describeScore(afterForMover) + ".";
                    Position endOfReply;
                    std::vector<std::string> replyLine = sanLine(after, reply.pv, 4, &endOfReply);
                    if (reply.score.isMate && reply.score.value > 0 && !replyLine.empty()) {
                        text += " It allows mate: " + joinLine(after, replyLine) + ".";
                    } else if (!replyLine.empty()) {
                        int swing = (material(endOfReply, r.mover) - material(endOfReply, opposite(r.mover))) -
                                    (material(after, r.mover) - material(after, opposite(r.mover)));
                        if (swing <= -2)
                            text += " The reply " + joinLine(after, replyLine) + " wins material (" +
                                    std::to_string(-swing) + " points along that line).";
                    }
                }
                if (r.moveClass == MoveClass::MissedOpportunity)
                    text += " The previous move by your opponent was an error that " + r.bestSan + " would have exploited.";
                r.explanation = text;
            }
        } else {
            r.moveClass = book ? MoveClass::Book : (onlyMove ? MoveClass::Best : MoveClass::Good);
            r.explanation = book || onlyMove ? "" : "Not analysed.";
        }
        previousOpponentLoss = r.analysed ? r.winLoss : 0.0;
        out.moves.push_back(r);
    }

    for (Color c : {Color::White, Color::Black}) {
        SideSummary& s = c == Color::White ? out.white : out.black;
        double harmonicDenominator = 0;
        int phaseCount[3] = {0, 0, 0};
        double phaseSum[3] = {0, 0, 0};
        long cpSum = 0;
        for (const ReviewedMove& m : out.moves) {
            if (m.mover != c) continue;
            s.counts[m.moveClass]++;
            if (!m.analysed) continue;
            ++s.moves;
            s.accuracy += m.accuracy;
            harmonicDenominator += 1.0 / std::max(m.accuracy, 1.0);
            cpSum += m.cpLoss;
            int phase = m.ply < 20 && !m.endgame ? 0 : (m.endgame ? 2 : 1);
            phaseSum[phase] += m.accuracy;
            phaseCount[phase]++;
        }
        if (s.moves > 0) {
            s.accuracy /= s.moves;
            s.harmonicAccuracy = s.moves / harmonicDenominator;
            s.averageCpLoss = static_cast<double>(cpSum) / s.moves;
        }
        for (int p = 0; p < 3; ++p) {
            s.phaseMoves[p] = phaseCount[p];
            s.phaseAccuracy[p] = phaseCount[p] > 0 ? phaseSum[p] / phaseCount[p] : -1.0;
        }
    }

    for (const ReviewedMove& m : out.moves)
        if (m.analysed && m.winLoss >= 10.0) out.criticalPlies.push_back(m.ply);
    std::stable_sort(out.criticalPlies.begin(), out.criticalPlies.end(),
                     [&](int a, int b) { return out.moves[a].winLoss > out.moves[b].winLoss; });
    return true;
}

std::vector<Exercise> exercisesFromReview(const ReviewInput& in, const ReviewResult& review, Color player) {
    std::vector<Exercise> result;
    for (const ReviewedMove& m : review.moves) {
        if (m.mover != player || !m.analysed) continue;
        if (m.moveClass != MoveClass::Mistake && m.moveClass != MoveClass::Blunder &&
            m.moveClass != MoveClass::MissedOpportunity)
            continue;
        const Position& pos = in.positions[m.ply];
        const PlyAnalysis& a = in.analysis[m.ply];
        Move best;
        if (!findLegalMoveByUci(pos, a.bestMove, best)) continue;
        Exercise e;
        e.fen = toFen(pos);
        e.solutionUci = a.bestMove;
        e.solutionSan = moveToSan(pos, best);
        e.lineSan = sanLine(pos, a.pv, 6);
        e.theme = themeFor(pos, best, a.score);
        e.winLossOfGameMove = m.winLoss;
        e.playedSan = m.san;
        e.ply = m.ply;
        e.acceptableUci.push_back(a.bestMove);
        double bestWin = winPercentFromScore(a.score);
        for (const auto& alt : a.alternatives) {
            Move am;
            if (alt.first == a.bestMove || !findLegalMoveByUci(pos, alt.first, am)) continue;
            if (bestWin - winPercentFromScore(alt.second) < 2.0) e.acceptableUci.push_back(alt.first);
        }
        result.push_back(e);
    }
    return result;
}

std::string exerciseHint(const Exercise& e, int level) {
    if (level <= 1) {
        if (e.theme == "mate") return "There is a forced mate.";
        if (e.theme == "check") return "Look for a check.";
        if (e.theme == "capture") return "Look for a capture.";
        if (e.theme == "promotion") return "Look at your pawns close to promotion.";
        return "The best move is a quiet move: look for a threat you can create or one you must stop.";
    }
    std::string piece = pieceNameForSan(e.solutionSan);
    if (level == 2) return "Move your " + piece + " from " + e.solutionUci.substr(0, 2) + ".";
    std::string line;
    for (size_t i = 0; i < e.lineSan.size() && i < 4; ++i) line += (i ? " " : "") + e.lineSan[i];
    return "The move is " + e.solutionSan + (line.size() > e.solutionSan.size() ? " (line: " + line + ")" : "") + ".";
}

bool exerciseAccepts(const Exercise& e, const std::string& uci) {
    return std::find(e.acceptableUci.begin(), e.acceptableUci.end(), uci) != e.acceptableUci.end();
}

void addGameToProfile(PlayerProfile& p, const ReviewInput& in, const ReviewResult& review, Color player,
                      const std::string& openingName, const std::string& result) {
    p.games++;
    std::vector<int> times;
    for (const ReviewedMove& m : review.moves) {
        if (m.mover != player) continue;
        p.counts[m.moveClass]++;
        if (!in.moveTimeMs.empty() && static_cast<size_t>(m.ply) < in.moveTimeMs.size() && in.moveTimeMs[m.ply] >= 0)
            times.push_back(in.moveTimeMs[m.ply]);
        if (!m.analysed) continue;
        p.moves++;
        p.accuracySum += m.accuracy;
        p.cpLossSum += m.cpLoss;
        int phase = m.ply < 20 && !m.endgame ? 0 : (m.endgame ? 2 : 1);
        p.phaseAccuracySum[phase] += m.accuracy;
        p.phaseMoves[phase]++;
        bool error = m.moveClass == MoveClass::Mistake || m.moveClass == MoveClass::Blunder ||
                     m.moveClass == MoveClass::MissedOpportunity;
        if (error) {
            const PlyAnalysis& a = in.analysis[m.ply];
            Move best;
            if (findLegalMoveByUci(in.positions[m.ply], a.bestMove, best)) {
                std::string theme = themeFor(in.positions[m.ply], best, a.score);
                if (theme != "quiet") p.missedTactics++;
            }
        }
    }
    if (!times.empty()) {
        long sum = 0;
        for (int t : times) sum += t;
        double average = static_cast<double>(sum) / times.size();
        p.totalTimeMs += sum;
        p.timedMoves += static_cast<int>(times.size());
        for (int t : times)
            if (t > 3.0 * average && t > 10000) p.longThinks++;
    }
    if (!openingName.empty()) {
        double points = 0.5;
        if (result == "1-0") points = player == Color::White ? 1.0 : 0.0;
        else if (result == "0-1") points = player == Color::Black ? 1.0 : 0.0;
        else if (result == "*") points = -1;
        auto& entry = p.openings[openingName];
        entry.first++;
        if (points >= 0) entry.second += points;
    }
}

std::vector<std::string> profileInsights(const PlayerProfile& p) {
    std::vector<std::string> out;
    if (p.moves == 0) {
        out.push_back("No analysed games yet.");
        return out;
    }
    char buf[256];
    std::snprintf(buf, sizeof buf, "Average accuracy %.1f%% and average centipawn loss %.0f over %d analysed moves in %d games.",
                  p.accuracySum / p.moves, p.cpLossSum / p.moves, p.moves, p.games);
    out.push_back(buf);
    const char* names[3] = {"opening", "middlegame", "endgame"};
    int weakest = -1;
    double weakestValue = 101;
    for (int i = 0; i < 3; ++i) {
        if (p.phaseMoves[i] < 10) continue;
        double acc = p.phaseAccuracySum[i] / p.phaseMoves[i];
        if (acc < weakestValue) {
            weakestValue = acc;
            weakest = i;
        }
    }
    if (weakest >= 0) {
        std::snprintf(buf, sizeof buf, "Lowest accuracy is in the %s (%.1f%% over %d moves).", names[weakest],
                      weakestValue, p.phaseMoves[weakest]);
        out.push_back(buf);
    }
    int errors = 0;
    for (MoveClass c : {MoveClass::Mistake, MoveClass::Blunder, MoveClass::MissedOpportunity}) {
        auto it = p.counts.find(c);
        if (it != p.counts.end()) errors += it->second;
    }
    if (errors > 0) {
        std::snprintf(buf, sizeof buf, "%d of %d serious errors were positions where the engine move was a check, capture or mate.",
                      p.missedTactics, errors);
        out.push_back(buf);
    }
    const std::pair<const std::string, std::pair<int, double>>* best = nullptr;
    const std::pair<const std::string, std::pair<int, double>>* worst = nullptr;
    for (const auto& o : p.openings) {
        if (o.second.first < 3) continue;
        double score = o.second.second / o.second.first;
        if (!best || score > best->second.second / best->second.first) best = &o;
        if (!worst || score < worst->second.second / worst->second.first) worst = &o;
    }
    if (best && worst && best != worst) {
        std::snprintf(buf, sizeof buf, "Best results with %s (%.0f%% in %d games); weakest with %s (%.0f%% in %d games).",
                      best->first.c_str(), 100.0 * best->second.second / best->second.first, best->second.first,
                      worst->first.c_str(), 100.0 * worst->second.second / worst->second.first, worst->second.first);
        out.push_back(buf);
    }
    if (p.timedMoves > 0) {
        std::snprintf(buf, sizeof buf, "Average %.1f s per move; %d moves took more than three times your average.",
                      p.totalTimeMs / 1000.0 / p.timedMoves, p.longThinks);
        out.push_back(buf);
    }
    return out;
}

}  // namespace chessassist
