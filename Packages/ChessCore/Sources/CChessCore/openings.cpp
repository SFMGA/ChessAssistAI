#include "openings.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>

#include "polyglot_random.h"

namespace chessassist {

namespace {

// Polyglot piece index: black pawn 0, white pawn 1, black knight 2, ... white king 11.
int polyglotPiece(char p) {
    static const std::string order = "pPnNbBrRqQkK";
    size_t i = order.find(p);
    return i == std::string::npos ? -1 : static_cast<int>(i);
}

bool epCapturePossible(const Position& pos) {
    if (pos.epSquare < 0) return false;
    // Polyglot hashes the ep file only if a pawn of the side to move stands next to the
    // pawn that just made the double push (legality of the capture is not checked).
    int pushed = pos.sideToMove == Color::White ? pos.epSquare - 8 : pos.epSquare + 8;
    char ours = pos.sideToMove == Color::White ? 'P' : 'p';
    int file = pushed % 8;
    return (file > 0 && pos.board[pushed - 1] == ours) || (file < 7 && pos.board[pushed + 1] == ours);
}

uint64_t readBE64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
    return v;
}

void writeBE(std::vector<uint8_t>& out, uint64_t v, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace

uint64_t polyglotKey(const Position& pos) {
    uint64_t key = 0;
    for (int sq = 0; sq < 64; ++sq) {
        int piece = polyglotPiece(pos.board[sq]);
        if (piece < 0) continue;
        key ^= polyglot::kRandom64[64 * piece + 8 * (sq / 8) + (sq % 8)];
    }
    if (pos.castleWhiteKing) key ^= polyglot::kRandom64[768];
    if (pos.castleWhiteQueen) key ^= polyglot::kRandom64[769];
    if (pos.castleBlackKing) key ^= polyglot::kRandom64[770];
    if (pos.castleBlackQueen) key ^= polyglot::kRandom64[771];
    if (epCapturePossible(pos)) key ^= polyglot::kRandom64[772 + pos.epSquare % 8];
    if (pos.sideToMove == Color::White) key ^= polyglot::kRandom64[780];
    return key;
}

uint16_t encodePolyglotMove(const Position& pos, const Move& move) {
    int from = move.from;
    int to = move.to;
    if (move.isCastle) to = (move.to % 8 == 6) ? from + 3 : from - 4;  // king takes own rook
    int promo = 0;
    switch (move.promotion) {
        case 'n': promo = 1; break;
        case 'b': promo = 2; break;
        case 'r': promo = 3; break;
        case 'q': promo = 4; break;
        default: break;
    }
    (void)pos;
    return static_cast<uint16_t>((to % 8) | ((to / 8) << 3) | ((from % 8) << 6) | ((from / 8) << 9) | (promo << 12));
}

bool PolyglotBook::loadFile(const std::string& path, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "cannot open " + path;
        return false;
    }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return loadBytes(bytes, error);
}

bool PolyglotBook::loadBytes(const std::vector<uint8_t>& bytes, std::string& error) {
    if (bytes.size() % 16 != 0) {
        error = "not a Polyglot book: size is not a multiple of 16 bytes";
        return false;
    }
    std::vector<BookEntry> entries(bytes.size() / 16);
    for (size_t i = 0; i < entries.size(); ++i) {
        const uint8_t* p = &bytes[i * 16];
        entries[i].key = readBE64(p);
        entries[i].move = static_cast<uint16_t>((p[8] << 8) | p[9]);
        entries[i].weight = static_cast<uint16_t>((p[10] << 8) | p[11]);
        entries[i].learn = (static_cast<uint32_t>(p[12]) << 24) | (p[13] << 16) | (p[14] << 8) | p[15];
        if (i > 0 && entries[i].key < entries[i - 1].key) {
            error = "not a Polyglot book: keys are not sorted";
            return false;
        }
    }
    entries_ = std::move(entries);
    return true;
}

std::vector<BookMove> PolyglotBook::movesFor(const Position& pos) const {
    std::vector<BookMove> result;
    uint64_t key = polyglotKey(pos);
    auto it = std::lower_bound(entries_.begin(), entries_.end(), key,
                               [](const BookEntry& e, uint64_t k) { return e.key < k; });
    if (it == entries_.end() || it->key != key) return result;
    std::vector<Move> legal = legalMoves(pos);
    for (; it != entries_.end() && it->key == key; ++it) {
        for (const Move& m : legal) {
            if (encodePolyglotMove(pos, m) != it->move) continue;
            bool duplicate = false;
            for (BookMove& existing : result) {
                if (existing.uci == moveToUci(m)) {
                    existing.weight = static_cast<uint16_t>(std::min<int>(65535, existing.weight + it->weight));
                    duplicate = true;
                }
            }
            if (!duplicate) result.push_back(BookMove{moveToUci(m), m, it->weight, it->learn});
            break;
        }
    }
    std::stable_sort(result.begin(), result.end(), [](const BookMove& a, const BookMove& b) { return a.weight > b.weight; });
    return result;
}

PolyglotBook PolyglotBook::build(const std::vector<Game>& games, int maxPly, int minScore) {
    std::map<std::pair<uint64_t, uint16_t>, long> scores;
    for (const Game& game : games) {
        std::string result = game.result();
        int count = std::min(game.plyCount(), maxPly);
        for (int i = 0; i < count; ++i) {
            const Position& before = game.positions()[i];
            int score = 1;
            if (result == "1-0") score = before.sideToMove == Color::White ? 2 : 0;
            if (result == "0-1") score = before.sideToMove == Color::Black ? 2 : 0;
            scores[{polyglotKey(before), encodePolyglotMove(before, game.moveAt(i))}] += score;
        }
    }
    long maxScore = 1;
    for (const auto& e : scores) maxScore = std::max(maxScore, e.second);
    PolyglotBook book;
    for (const auto& e : scores) {
        if (e.second < minScore || e.second == 0) continue;
        BookEntry entry;
        entry.key = e.first.first;
        entry.move = e.first.second;
        long w = maxScore > 65535 ? std::max<long>(1, e.second * 65535 / maxScore) : e.second;
        entry.weight = static_cast<uint16_t>(w);
        book.entries_.push_back(entry);
    }
    std::stable_sort(book.entries_.begin(), book.entries_.end(), [](const BookEntry& a, const BookEntry& b) {
        return a.key != b.key ? a.key < b.key : a.weight > b.weight;
    });
    return book;
}

std::vector<uint8_t> PolyglotBook::serialize() const {
    std::vector<uint8_t> out;
    out.reserve(entries_.size() * 16);
    for (const BookEntry& e : entries_) {
        writeBE(out, e.key, 8);
        writeBE(out, e.move, 2);
        writeBE(out, e.weight, 2);
        writeBE(out, e.learn, 4);
    }
    return out;
}

BookChoice chooseBookMove(const std::vector<BookMove>& candidates, int plyFromStart,
                          const BookSelectionOptions& options, uint64_t seed) {
    BookChoice choice;
    if (plyFromStart >= options.maxBookPly) return choice;
    std::vector<std::pair<BookMove, double>> scored;
    for (const BookMove& m : candidates) {
        if (m.weight < options.minWeight || options.excludedMoves.count(m.uci)) continue;
        double bookPart = std::pow(static_cast<double>(m.weight), options.weightExponent);
        double score = bookPart;
        if (options.humanBlend > 0.0) {
            auto it = options.humanProbability.find(m.uci);
            double human = it != options.humanProbability.end() ? it->second : 0.0;
            score = std::pow(bookPart, 1.0 - options.humanBlend) * std::pow(human, options.humanBlend);
        }
        if (options.repertoire.count(m.uci)) score *= options.repertoireBonus;
        auto recent = options.recentUse.find(m.uci);
        if (recent != options.recentUse.end()) score /= std::pow(1.0 + options.recentPenalty, recent->second);
        if (score > 0.0) scored.emplace_back(m, score);
    }
    double total = 0.0;
    for (auto& s : scored) total += s.second;
    if (scored.empty() || total <= 0.0) return choice;
    for (auto& s : scored) s.second /= total;
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.second > b.second; });

    std::mt19937_64 rng(seed);
    double r = std::uniform_real_distribution<double>(0.0, 1.0)(rng);
    double acc = 0.0;
    size_t pick = scored.size() - 1;
    for (size_t i = 0; i < scored.size(); ++i) {
        acc += scored[i].second;
        if (r < acc) {
            pick = i;
            break;
        }
    }
    choice.found = true;
    choice.move = scored[pick].first;
    choice.distribution = std::move(scored);
    return choice;
}

std::string positionKey(const Position& pos) { return repetitionKey(pos); }

bool OpeningClassifier::loadTsv(const std::string& text, std::string& error) {
    byKey_.clear();
    onLine_.clear();
    lines_.clear();
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        if (line.empty() || line[0] == '#') continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t t1 = line.find('\t');
        size_t t2 = t1 == std::string::npos ? std::string::npos : line.find('\t', t1 + 1);
        if (t2 == std::string::npos) {
            error = "line " + std::to_string(lineNo) + ": expected 3 tab-separated columns";
            return false;
        }
        Line entry;
        entry.info.eco = line.substr(0, t1);
        entry.info.name = line.substr(t1 + 1, t2 - t1 - 1);
        std::istringstream moves(line.substr(t2 + 1));
        std::string uci;
        Position pos = startPosition();
        while (moves >> uci) {
            Move m;
            if (!findLegalMoveByUci(pos, uci, m)) {
                error = "line " + std::to_string(lineNo) + ": illegal move " + uci;
                return false;
            }
            pos = applyMove(pos, m);
            onLine_.insert(positionKey(pos));
            entry.moves.push_back(uci);
        }
        entry.info.ply = static_cast<int>(entry.moves.size());
        // The first (shortest) line reaching a position names it.
        byKey_.emplace(positionKey(pos), entry.info);
        lines_.push_back(std::move(entry));
    }
    return true;
}

bool OpeningClassifier::lookup(const Position& pos, OpeningInfo& out) const {
    auto it = byKey_.find(positionKey(pos));
    if (it == byKey_.end()) return false;
    out = it->second;
    return true;
}

bool OpeningClassifier::isTheoryPosition(const Position& pos) const { return onLine_.count(positionKey(pos)) > 0; }

bool OpeningClassifier::classify(const std::vector<Position>& positions, OpeningInfo& out) const {
    bool found = false;
    for (const Position& p : positions) {
        OpeningInfo info;
        if (lookup(p, info)) {
            out = info;
            found = true;
        }
    }
    return found;
}

std::vector<OpeningInfo> OpeningClassifier::search(const std::string& text, size_t limit) const {
    std::vector<OpeningInfo> result;
    std::string needle = lower(text);
    for (const Line& l : lines_) {
        if (result.size() >= limit) break;
        if (lower(l.info.name).find(needle) != std::string::npos || lower(l.info.eco) == needle) result.push_back(l.info);
    }
    return result;
}

std::vector<std::string> OpeningClassifier::movesFor(const std::string& eco, const std::string& name) const {
    for (const Line& l : lines_)
        if (l.info.eco == eco && l.info.name == name) return l.moves;
    return {};
}

}  // namespace chessassist
