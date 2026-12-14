// Chess Assist Human AI: picks moves from Maia's learned human move distribution.
//
// Pipeline (spec section 4): validate -> legal moves -> encode -> infer -> mask illegal
// -> normalise -> apply style -> select -> return candidates and diagnostics.
//
// What each style setting does is documented on HumanStyle. The style adjustments are
// hand-designed tilts applied on top of the network's distribution; they change real
// move choices but have NOT been calibrated against human games.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "maia.h"

namespace chessassist {

// Every setting runs from 0 to 1; 0.5 leaves Maia's distribution unchanged.
struct HumanStyle {
    double aggressiveness = 0.5;        // + checks, captures, moves toward the enemy king
    double tacticalAwareness = 0.5;     // blends with a stronger (>0.5) or weaker (<0.5) Maia model
    double positionalPreference = 0.5;  // + development and centralisation
    double exchangePreference = 0.5;    // + equal-value captures
    double kingSafety = 0.5;            // + castling, - king walks and pawn moves in front of the king
    double pawnStructure = 0.5;         // - moves that create doubled or isolated pawns
    double openingFamiliarity = 0.5;    // sharper choice of popular moves in the first 10 moves
    double endgameProficiency = 0.5;    // like tacticalAwareness, but only in endgames
    double riskTolerance = 0.5;         // + moves that put a piece en prise
    double moveDiversity = 0.5;         // sampling temperature: 0 -> 0.25, 0.5 -> 1.0, 1 -> 1.75
};

enum class Personality {
    Balanced = 0,
    AggressiveAttacker,
    PositionalStrategist,
    DefensiveSpecialist,
    TacticalPlayer,
    GambitSpecialist,
    EndgameSpecialist,
    CreativePlayer,
    ClassicalPlayer,
    RiskAverse,
    Counterattacking,
    Custom,
};

HumanStyle styleForPersonality(Personality p);
const char* personalityName(Personality p);

struct MoveFeatures {
    bool capture = false;
    bool check = false;
    bool castle = false;
    bool promotion = false;
    bool exchange = false;        // capture of a piece of equal value
    bool enPrise = false;         // lands on a square where a cheaper piece attacks it, or undefended and attacked
    bool kingWalk = false;        // non-castling king move while queens are on the board
    bool weakensKingShield = false;
    bool development = false;     // minor piece leaves its back rank in the first 15 moves
    bool createsDoubledPawn = false;
    bool createsIsolatedPawn = false;
    double kingApproach = 0.0;    // change in distance to the enemy king, -1..1 (1 = closer)
    double centralization = 0.0;  // change in distance to the centre, -1..1 (1 = more central)
};

MoveFeatures computeMoveFeatures(const Position& pos, const Move& move);

struct HumanCandidate {
    std::string uci;
    std::string san;
    double modelProbability = 0.0;      // target Maia model, exact softmax
    double referenceProbability = -1.0; // blended reference model, or -1 when none was used
    double finalProbability = 0.0;      // after blending, style and temperature
    MoveFeatures features;
};

struct HumanDecision {
    std::vector<HumanCandidate> candidates;  // sorted by finalProbability
    std::string chosenUci;
    std::string chosenSan;
    float wdl[3] = {0, 0, 0};  // target model's value head, side to move
    double temperature = 1.0;
    double referenceWeight = 0.0;
    bool endgamePhase = false;
    uint64_t seed = 0;
};

struct HumanSelectorInput {
    const MaiaNetwork* target = nullptr;     // required
    const MaiaNetwork* stronger = nullptr;   // optional, used when a blend weight > 0
    const MaiaNetwork* weaker = nullptr;     // optional
    HumanStyle style;
    uint64_t seed = 1;
    bool deterministic = false;  // pick the most likely move instead of sampling
};

bool chooseHumanMove(const HumanSelectorInput& input, const std::vector<Position>& history, HumanDecision& out,
                     std::string& error);

bool isEndgame(const Position& pos);

}  // namespace chessassist
