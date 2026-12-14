// A game: start position, move history, undo/redo, end-of-game rules, PGN.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "position.h"

namespace chessassist {

enum class GameStatus {
    Ongoing = 0,
    Checkmate = 1,
    Stalemate = 2,
    InsufficientMaterial = 3,
    FivefoldRepetition = 4,
    SeventyFiveMoveRule = 5,
    Resignation = 6,
    Timeout = 7,
    DrawClaimed = 8,
    DrawAgreed = 9,
    ResultFromRecord = 10,  // result given by an imported PGN, not by the rules
};

class Game {
public:
    Game();

    bool setup(const std::string& fen, std::string& error);
    bool loadPgn(const std::string& pgn, std::string& error);

    const Position& position() const { return positions_.back(); }
    const Position& startPosition() const { return positions_.front(); }
    // Every position of the game, start position first, current position last.
    const std::vector<Position>& positions() const { return positions_; }
    std::vector<Move> legalMoves() const;

    bool playUci(const std::string& uci, std::string& error);
    bool playSan(const std::string& san, std::string& error);
    bool playMove(const Move& move, std::string& error);

    bool undo();
    bool redo();
    bool canRedo() const { return !redoMoves_.empty(); }

    int plyCount() const { return static_cast<int>(moves_.size()); }
    const std::string& sanAt(int index) const { return sans_[index]; }
    const Move& moveAt(int index) const { return moves_[index]; }

    GameStatus status() const;
    bool isOver() const { return status() != GameStatus::Ongoing; }
    std::string result() const;  // "1-0", "0-1", "1/2-1/2" or "*"

    int repetitionCount() const;
    bool canClaimThreefold() const { return repetitionCount() >= 3; }
    bool canClaimFiftyMove() const { return position().halfmoveClock >= 100; }

    bool claimDraw();
    bool agreeDraw();
    bool resign(Color who);
    // Timeout: loses unless the opponent has only a king left, then draw.
    // That is a simplification of the FIDE "cannot checkmate by any legal
    // series of moves" rule.
    bool timeout(Color who);

    void setTag(const std::string& name, const std::string& value) { tags_[name] = value; }
    std::string tag(const std::string& name) const;
    std::string pgn() const;

private:
    bool rulesEnded() const;
    void clearManualResult();

    std::vector<Position> positions_;  // positions_[0] is the start position
    std::vector<Move> moves_;
    std::vector<std::string> sans_;
    std::vector<Move> redoMoves_;

    GameStatus manualStatus_ = GameStatus::Ongoing;
    std::string manualResult_;
    std::map<std::string, std::string> tags_;
};

}  // namespace chessassist
