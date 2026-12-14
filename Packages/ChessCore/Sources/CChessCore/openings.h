// Polyglot opening books (read, build from games, weighted and dynamic selection)
// and ECO classification.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "game.h"
#include "position.h"

namespace chessassist {

// Standard Polyglot key (verified against the published test vectors).
uint64_t polyglotKey(const Position& pos);

struct BookEntry {
    uint64_t key = 0;
    uint16_t move = 0;  // Polyglot move encoding
    uint16_t weight = 0;
    uint32_t learn = 0;
};

struct BookMove {
    std::string uci;  // converted to normal UCI (castling as king two squares)
    Move move;
    uint16_t weight = 0;
    uint32_t learn = 0;
};

class PolyglotBook {
public:
    // Loads a .bin file. Rejects files whose size is not a multiple of 16 or whose keys
    // are not sorted.
    bool loadFile(const std::string& path, std::string& error);
    bool loadBytes(const std::vector<uint8_t>& bytes, std::string& error);

    // Legal book moves for the position; entries that do not map to a legal move are skipped.
    std::vector<BookMove> movesFor(const Position& pos) const;

    size_t entryCount() const { return entries_.size(); }
    const std::vector<BookEntry>& entries() const { return entries_; }

    // Builds a book from games. Each move scores 2 for a win, 1 for a draw and 0 for a loss
    // from the mover's point of view (games without a result count as draws); positions are
    // taken up to maxPly half-moves. Moves with a total score below minScore are dropped and
    // weights are scaled to fit 16 bits.
    static PolyglotBook build(const std::vector<Game>& games, int maxPly, int minScore);
    std::vector<uint8_t> serialize() const;

private:
    std::vector<BookEntry> entries_;
};

uint16_t encodePolyglotMove(const Position& pos, const Move& move);

struct BookSelectionOptions {
    int maxBookPly = 30;                 // stop using the book after this many half-moves
    uint16_t minWeight = 1;              // ignore entries below this weight
    std::set<std::string> excludedMoves; // UCI moves never chosen
    double weightExponent = 1.0;         // 0 = uniform among book moves, 1 = proportional, >1 = favour main lines
    // Dynamic book: optional per-move multipliers, e.g. Maia's probability for the target
    // rating, the user's repertoire, or a penalty for lines played recently.
    std::map<std::string, double> humanProbability;  // move -> probability from the human model
    double humanBlend = 0.0;                         // 0 = book weights only, 1 = human model only
    std::set<std::string> repertoire;                // moves from the user's repertoire
    double repertoireBonus = 1.0;                    // multiplier for repertoire moves
    std::map<std::string, int> recentUse;            // move -> times chosen recently in this position
    double recentPenalty = 0.0;                      // each recent use divides the score by (1 + penalty)
};

struct BookChoice {
    bool found = false;
    BookMove move;
    std::vector<std::pair<BookMove, double>> distribution;  // move and final probability
};

BookChoice chooseBookMove(const std::vector<BookMove>& candidates, int plyFromStart,
                          const BookSelectionOptions& options, uint64_t seed);

// ECO classification by position (handles transpositions).
struct OpeningInfo {
    std::string eco;
    std::string name;
    int ply = 0;  // length of the named line
};

class OpeningClassifier {
public:
    // Reads lines "eco<TAB>name<TAB>uci moves"; '#' lines are comments.
    bool loadTsv(const std::string& text, std::string& error);
    size_t size() const { return byKey_.size(); }

    // Deepest named position reached in the game, if any.
    bool classify(const std::vector<Position>& positions, OpeningInfo& out) const;
    bool lookup(const Position& pos, OpeningInfo& out) const;
    // True when the position occurs anywhere along a named opening line (named or not
    // itself), reached by any move order. Used to mark book moves in reviews.
    bool isTheoryPosition(const Position& pos) const;
    // Openings whose name contains the text (case-insensitive), up to `limit`.
    std::vector<OpeningInfo> search(const std::string& text, size_t limit) const;
    // The moves of a named line (UCI), if known.
    std::vector<std::string> movesFor(const std::string& eco, const std::string& name) const;

private:
    std::map<std::string, OpeningInfo> byKey_;
    std::set<std::string> onLine_;
    struct Line {
        OpeningInfo info;
        std::vector<std::string> moves;
    };
    std::vector<Line> lines_;
};

// Position key without move counters (placement, side, castling, legal ep square).
std::string positionKey(const Position& pos);

}  // namespace chessassist
