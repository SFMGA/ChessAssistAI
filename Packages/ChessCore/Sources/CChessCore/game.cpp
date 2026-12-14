#include "game.h"

#include <cctype>
#include <sstream>

namespace chessassist {

namespace {

bool isResultToken(const std::string& t) { return t == "1-0" || t == "0-1" || t == "1/2-1/2" || t == "*"; }

bool hasOnlyKing(const Position& pos, Color c) {
    for (int sq = 0; sq < 64; ++sq) {
        char p = pos.board[sq];
        if (p == '.' || p == 'K' || p == 'k') continue;
        bool white = (p >= 'A' && p <= 'Z');
        if ((c == Color::White) == white) return false;
    }
    return true;
}

// Removes {comments}, ; line comments, (variations) and $NAGs from movetext.
std::string cleanMovetext(const std::string& text, std::string& error) {
    std::string out;
    int variationDepth = 0;
    size_t i = 0;
    while (i < text.size()) {
        char c = text[i];
        if (c == '{') {
            size_t end = text.find('}', i);
            if (end == std::string::npos) {
                error = "Unclosed { comment";
                return "";
            }
            i = end + 1;
            out += ' ';
            continue;
        }
        if (c == ';') {
            size_t end = text.find('\n', i);
            i = (end == std::string::npos) ? text.size() : end + 1;
            out += ' ';
            continue;
        }
        if (c == '(') {
            ++variationDepth;
            ++i;
            continue;
        }
        if (c == ')') {
            if (variationDepth == 0) {
                error = "Unbalanced ) in movetext";
                return "";
            }
            --variationDepth;
            ++i;
            out += ' ';
            continue;
        }
        if (variationDepth > 0) {
            ++i;
            continue;
        }
        if (c == '$') {
            ++i;
            while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]))) ++i;
            out += ' ';
            continue;
        }
        out += c;
        ++i;
    }
    if (variationDepth != 0) {
        error = "Unclosed ( variation";
        return "";
    }
    return out;
}

// "12.e4" -> "e4", "12..." -> "", "e4" -> "e4".
std::string stripMoveNumber(const std::string& token) {
    size_t i = 0;
    while (i < token.size() && std::isdigit(static_cast<unsigned char>(token[i]))) ++i;
    if (i == 0 || i == token.size() || token[i] != '.') return token;
    while (i < token.size() && token[i] == '.') ++i;
    return token.substr(i);
}

}  // namespace

Game::Game() { positions_.push_back(chessassist::startPosition()); }

bool Game::setup(const std::string& fen, std::string& error) {
    Position pos;
    std::string text = fen.empty() ? std::string(kStartFen) : fen;
    if (!parseFen(text, pos, error)) return false;
    positions_.clear();
    positions_.push_back(pos);
    moves_.clear();
    sans_.clear();
    redoMoves_.clear();
    clearManualResult();
    return true;
}

std::vector<Move> Game::legalMoves() const {
    if (isOver()) return {};
    return chessassist::legalMoves(position());
}

bool Game::playMove(const Move& move, std::string& error) {
    if (isOver()) {
        error = "The game is already over";
        return false;
    }
    Move legal;
    if (!findLegalMoveByUci(position(), moveToUci(move), legal)) {
        error = "Illegal move: " + moveToUci(move);
        return false;
    }
    sans_.push_back(moveToSan(position(), legal));
    positions_.push_back(applyMove(position(), legal));
    moves_.push_back(legal);
    redoMoves_.clear();
    return true;
}

bool Game::playUci(const std::string& uci, std::string& error) {
    Move move;
    if (isOver()) {
        error = "The game is already over";
        return false;
    }
    if (!findLegalMoveByUci(position(), uci, move)) {
        error = "Illegal or malformed UCI move: " + uci;
        return false;
    }
    return playMove(move, error);
}

bool Game::playSan(const std::string& san, std::string& error) {
    Move move;
    if (isOver()) {
        error = "The game is already over";
        return false;
    }
    if (!findLegalMoveBySan(position(), san, move)) {
        error = "Illegal or ambiguous SAN move: " + san;
        return false;
    }
    return playMove(move, error);
}

bool Game::undo() {
    if (manualStatus_ != GameStatus::Ongoing) {
        clearManualResult();
        return true;
    }
    if (moves_.empty()) return false;
    redoMoves_.push_back(moves_.back());
    moves_.pop_back();
    sans_.pop_back();
    positions_.pop_back();
    return true;
}

bool Game::redo() {
    if (redoMoves_.empty()) return false;
    Move move = redoMoves_.back();
    std::vector<Move> remaining = redoMoves_;
    remaining.pop_back();
    std::string error;
    if (!playMove(move, error)) return false;
    redoMoves_ = remaining;
    return true;
}

int Game::repetitionCount() const {
    std::string current = repetitionKey(position());
    int count = 0;
    for (const Position& p : positions_) {
        if (repetitionKey(p) == current) ++count;
    }
    return count;
}

bool Game::rulesEnded() const {
    const Position& pos = position();
    if (chessassist::legalMoves(pos).empty()) return true;
    if (isInsufficientMaterial(pos)) return true;
    if (repetitionCount() >= 5) return true;
    if (pos.halfmoveClock >= 150) return true;
    return false;
}

GameStatus Game::status() const {
    if (manualStatus_ != GameStatus::Ongoing) return manualStatus_;
    const Position& pos = position();
    if (chessassist::legalMoves(pos).empty()) {
        return isInCheck(pos, pos.sideToMove) ? GameStatus::Checkmate : GameStatus::Stalemate;
    }
    if (isInsufficientMaterial(pos)) return GameStatus::InsufficientMaterial;
    if (repetitionCount() >= 5) return GameStatus::FivefoldRepetition;
    if (pos.halfmoveClock >= 150) return GameStatus::SeventyFiveMoveRule;
    return GameStatus::Ongoing;
}

std::string Game::result() const {
    GameStatus s = status();
    switch (s) {
        case GameStatus::Ongoing:
            return "*";
        case GameStatus::Checkmate:
            return position().sideToMove == Color::White ? "0-1" : "1-0";
        case GameStatus::Resignation:
        case GameStatus::Timeout:
        case GameStatus::ResultFromRecord:
            return manualResult_;
        default:
            return "1/2-1/2";
    }
}

bool Game::claimDraw() {
    if (isOver()) return false;
    if (!canClaimThreefold() && !canClaimFiftyMove()) return false;
    manualStatus_ = GameStatus::DrawClaimed;
    manualResult_ = "1/2-1/2";
    return true;
}

bool Game::agreeDraw() {
    if (isOver()) return false;
    manualStatus_ = GameStatus::DrawAgreed;
    manualResult_ = "1/2-1/2";
    return true;
}

bool Game::resign(Color who) {
    if (isOver()) return false;
    manualStatus_ = GameStatus::Resignation;
    manualResult_ = (who == Color::White) ? "0-1" : "1-0";
    return true;
}

bool Game::timeout(Color who) {
    if (isOver()) return false;
    manualStatus_ = GameStatus::Timeout;
    if (hasOnlyKing(position(), opposite(who))) {
        manualResult_ = "1/2-1/2";
    } else {
        manualResult_ = (who == Color::White) ? "0-1" : "1-0";
    }
    return true;
}

void Game::clearManualResult() {
    manualStatus_ = GameStatus::Ongoing;
    manualResult_.clear();
}

std::string Game::tag(const std::string& name) const {
    auto it = tags_.find(name);
    return it == tags_.end() ? std::string() : it->second;
}

std::string Game::pgn() const {
    const char* roster[7] = {"Event", "Site", "Date", "Round", "White", "Black", "Result"};
    const char* defaults[7] = {"?", "?", "????.??.??", "?", "?", "?", ""};

    std::string out;
    for (int i = 0; i < 7; ++i) {
        std::string name = roster[i];
        std::string value = (name == "Result") ? result() : tag(name);
        if (value.empty()) value = defaults[i];
        out += "[" + name + " \"" + value + "\"]\n";
    }
    for (const auto& entry : tags_) {
        bool inRoster = false;
        for (const char* r : roster) inRoster = inRoster || entry.first == r;
        if (inRoster || entry.first == "SetUp" || entry.first == "FEN") continue;
        out += "[" + entry.first + " \"" + entry.second + "\"]\n";
    }
    std::string startFen = toFen(startPosition());
    if (startFen != kStartFen) {
        out += "[SetUp \"1\"]\n";
        out += "[FEN \"" + startFen + "\"]\n";
    }
    out += "\n";

    std::vector<std::string> tokens;
    for (int i = 0; i < plyCount(); ++i) {
        const Position& before = positions_[i];
        if (before.sideToMove == Color::White) {
            tokens.push_back(std::to_string(before.fullmoveNumber) + ".");
        } else if (i == 0) {
            tokens.push_back(std::to_string(before.fullmoveNumber) + "...");
        }
        tokens.push_back(sans_[i]);
    }
    tokens.push_back(result());

    std::string line;
    for (const std::string& t : tokens) {
        if (!line.empty() && line.size() + 1 + t.size() > 80) {
            out += line + "\n";
            line.clear();
        }
        if (!line.empty()) line += ' ';
        line += t;
    }
    out += line + "\n";
    return out;
}

bool Game::loadPgn(const std::string& pgn, std::string& error) {
    std::istringstream in(pgn);
    std::string line;
    std::string movetext;
    std::map<std::string, std::string> tags;

    while (std::getline(in, line)) {
        size_t start = line.find_first_not_of(" \t\r");
        if (start != std::string::npos && line[start] == '[') {
            size_t nameEnd = line.find(' ', start);
            size_t quoteOpen = line.find('"', start);
            size_t quoteClose = line.rfind('"');
            if (nameEnd == std::string::npos || quoteOpen == std::string::npos || quoteClose <= quoteOpen) {
                error = "Malformed tag line: " + line;
                return false;
            }
            std::string name = line.substr(start + 1, nameEnd - start - 1);
            tags[name] = line.substr(quoteOpen + 1, quoteClose - quoteOpen - 1);
        } else {
            movetext += line + "\n";
        }
    }

    Game loaded;
    std::string startFen;
    auto fenIt = tags.find("FEN");
    if (fenIt != tags.end()) startFen = fenIt->second;
    if (!loaded.setup(startFen, error)) return false;

    std::string cleaned = cleanMovetext(movetext, error);
    if (!error.empty()) return false;

    std::istringstream tokens(cleaned);
    std::string token;
    std::string endToken;
    while (tokens >> token) {
        if (isResultToken(token)) {
            endToken = token;
            break;
        }
        std::string san = stripMoveNumber(token);
        if (san.empty()) continue;
        if (!loaded.playSan(san, error)) {
            error = "Move " + std::to_string(loaded.plyCount() + 1) + ": " + error;
            return false;
        }
    }

    for (const auto& entry : tags) loaded.tags_[entry.first] = entry.second;

    std::string recorded = endToken;
    if (recorded.empty()) {
        auto resultIt = tags.find("Result");
        if (resultIt != tags.end()) recorded = resultIt->second;
    }
    if (!loaded.rulesEnded() && (recorded == "1-0" || recorded == "0-1" || recorded == "1/2-1/2")) {
        loaded.manualStatus_ = GameStatus::ResultFromRecord;
        loaded.manualResult_ = recorded;
    }
    loaded.tags_.erase("Result");

    *this = loaded;
    return true;
}

}  // namespace chessassist
