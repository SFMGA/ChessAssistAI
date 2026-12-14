// Parsing of UCI engine output.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace chessassist {

struct UciScore {
    bool valid = false;
    bool isMate = false;
    int value = 0;            // centipawns, or moves to mate (negative = getting mated)
    bool lowerBound = false;
    bool upperBound = false;
};

struct UciInfo {
    int depth = -1;
    int selDepth = -1;
    int multiPv = 1;
    UciScore score;
    bool hasWdl = false;
    int wdl[3] = {0, 0, 0};  // per mille, side to move
    int64_t nodes = -1;
    int64_t nps = -1;
    int64_t timeMs = -1;
    int hashFull = -1;
    int64_t tbHits = -1;
    std::vector<std::string> pv;
    std::string currMove;
    std::string string;  // text of "info string ..."
};

// Returns false for lines that are not "info ..." lines.
bool parseUciInfo(const std::string& line, UciInfo& out);

// "bestmove e2e4 ponder e7e5" -> bestMove, ponder. False for other lines.
bool parseUciBestMove(const std::string& line, std::string& bestMove, std::string& ponder);

struct UciOption {
    std::string name;
    std::string type;  // check, spin, combo, button, string
    std::string defaultValue;
    bool hasMin = false, hasMax = false;
    int64_t min = 0, max = 0;
    std::vector<std::string> vars;
};

bool parseUciOption(const std::string& line, UciOption& out);

// Score from White's point of view, given the side to move when the score was reported.
UciScore scoreForWhite(const UciScore& s, bool whiteToMove);

}  // namespace chessassist
