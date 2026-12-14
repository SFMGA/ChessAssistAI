// Post-game review: move classification, accuracy, explanations, exercises, profile.
//
// Every number comes from engine analysis supplied by the caller; this module only
// does arithmetic and replays moves with the rules engine, so explanations never
// mention a move or line that was not in the analysis.
//
// Definitions (documented in Documentation/GAME_REVIEW.md):
//   win% (side to move)  = 50 + 50 * (2 / (1 + exp(-0.00368208 * cp)) - 1); mate for = 100, against = 0
//   win% loss of a move  = win% before (engine best) - win% after the played move, floored at 0
//   move accuracy        = clamp(103.1668 * exp(-0.04354 * loss) - 3.1669, 0, 100)
//   centipawn loss       = best cp - played cp, scores clamped to +-1000, mates counted as +-1000
//   classes by loss      : Best (engine move or only legal move), Excellent < 2, Good < 5,
//                          Inaccuracy < 10, Mistake < 20, Blunder >= 20.
//   context rules        : Book when flagged by the caller. MissedOpportunity when the
//                          opponent's previous move lost >= 10 and this one (not the engine
//                          move, not forced) loses >= 5 (but < 20). Mistake/Blunder are capped at Inaccuracy when the mover
//                          still has >= 90 % after the move, or had <= 10 % before it.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "position.h"
#include "uci.h"

namespace chessassist {

enum class MoveClass { Book, Best, Excellent, Good, Inaccuracy, Mistake, Blunder, MissedOpportunity };
const char* moveClassName(MoveClass c);

struct PlyAnalysis {
    bool valid = false;        // false when the position was not analysed (or is terminal)
    UciScore score;            // best line, side to move's point of view
    std::string bestMove;      // UCI
    std::vector<std::string> pv;
    int depth = 0;
    // Other good moves (UCI) the engine reported via MultiPV with their scores.
    std::vector<std::pair<std::string, UciScore>> alternatives;
};

struct ReviewInput {
    std::vector<Position> positions;     // start position plus the position after each move
    std::vector<Move> moves;             // positions.size() - 1 moves
    std::vector<PlyAnalysis> analysis;   // one per position
    std::vector<bool> bookMoves;         // optional, one per move
    std::vector<int> moveTimeMs;         // optional, one per move
};

struct ReviewedMove {
    int ply = 0;
    std::string san;
    std::string uci;
    Color mover = Color::White;
    MoveClass moveClass = MoveClass::Good;
    bool analysed = false;
    double winBefore = 50, winAfter = 50, winLoss = 0;
    double accuracy = 100;
    int cpLoss = 0;
    std::string bestSan;
    std::string explanation;
    bool endgame = false;
};

struct SideSummary {
    int moves = 0;
    double accuracy = 0;       // mean of move accuracies
    double harmonicAccuracy = 0;
    double averageCpLoss = 0;
    std::map<MoveClass, int> counts;
    double phaseAccuracy[3] = {0, 0, 0};  // opening (first 20 plies), middlegame, endgame; -1 if none
    int phaseMoves[3] = {0, 0, 0};
};

struct ReviewResult {
    std::vector<ReviewedMove> moves;
    SideSummary white, black;
    std::vector<int> criticalPlies;           // largest swings first (loss >= 10)
    std::vector<double> evaluationGraph;      // White's win % after each ply (index 0 = start)
};

double winPercentFromScore(const UciScore& s);
double moveAccuracy(double winLoss);

bool reviewGame(const ReviewInput& input, ReviewResult& out, std::string& error);

struct Exercise {
    std::string fen;
    std::string solutionUci;
    std::string solutionSan;
    std::vector<std::string> lineSan;           // engine line starting with the solution
    std::vector<std::string> acceptableUci;     // solution plus alternatives within 2 % win
    std::string theme;                          // mate, check, capture, promotion, quiet
    double winLossOfGameMove = 0;
    std::string playedSan;
    int ply = 0;
};

std::vector<Exercise> exercisesFromReview(const ReviewInput& input, const ReviewResult& review, Color player);
std::string exerciseHint(const Exercise& e, int level);  // level 1..3, increasingly specific
bool exerciseAccepts(const Exercise& e, const std::string& uci);

struct PlayerProfile {
    int games = 0;
    int moves = 0;
    double accuracySum = 0;
    double cpLossSum = 0;
    double phaseAccuracySum[3] = {0, 0, 0};
    int phaseMoves[3] = {0, 0, 0};
    std::map<MoveClass, int> counts;
    int missedTactics = 0;           // mistakes/blunders/missed opportunities where the engine move was a check, capture or mate
    std::map<std::string, std::pair<int, double>> openings;  // name -> games, points
    long totalTimeMs = 0;
    int timedMoves = 0;
    int longThinks = 0;              // moves that used more than 3x the player's average time
};

void addGameToProfile(PlayerProfile& profile, const ReviewInput& input, const ReviewResult& review, Color player,
                      const std::string& openingName, const std::string& result);
// Short, factual statements derived from the profile (nothing is said without data behind it).
std::vector<std::string> profileInsights(const PlayerProfile& profile);

}  // namespace chessassist
