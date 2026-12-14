#include "include/chess_core.h"

#include <cstring>
#include <string>

#include "ca_internal.h"
#include "game.h"

using chessassist::Color;
using chessassist::Game;

namespace {

int copyOut(const std::string& text, char* buf, int size) {
    if (buf != nullptr && size > 0) {
        size_t n = text.size();
        if (n > static_cast<size_t>(size - 1)) n = static_cast<size_t>(size - 1);
        std::memcpy(buf, text.data(), n);
        buf[n] = '\0';
    }
    return static_cast<int>(text.size());
}

Color toColor(int side) { return side == CA_BLACK ? Color::Black : Color::White; }

std::string textOrEmpty(const char* text) { return text == nullptr ? std::string() : std::string(text); }

}  // namespace

ca_game* ca_game_create(const char* fen, char* error_buf, int error_size) {
    ca_game* handle = new ca_game();
    std::string error;
    if (!handle->game.setup(textOrEmpty(fen), error)) {
        copyOut(error, error_buf, error_size);
        delete handle;
        return nullptr;
    }
    return handle;
}

ca_game* ca_game_create_from_pgn(const char* pgn, char* error_buf, int error_size) {
    ca_game* handle = new ca_game();
    std::string error;
    if (!handle->game.loadPgn(textOrEmpty(pgn), error)) {
        copyOut(error, error_buf, error_size);
        delete handle;
        return nullptr;
    }
    return handle;
}

void ca_game_destroy(ca_game* game) { delete game; }

int ca_game_fen(const ca_game* game, char* buf, int size) {
    return copyOut(chessassist::toFen(game->game.position()), buf, size);
}

int ca_game_start_fen(const ca_game* game, char* buf, int size) {
    return copyOut(chessassist::toFen(game->game.startPosition()), buf, size);
}

int ca_game_pgn(const ca_game* game, char* buf, int size) { return copyOut(game->game.pgn(), buf, size); }

int ca_game_result(const ca_game* game, char* buf, int size) { return copyOut(game->game.result(), buf, size); }

int ca_game_side_to_move(const ca_game* game) {
    return game->game.position().sideToMove == Color::White ? CA_WHITE : CA_BLACK;
}

char ca_game_piece_at(const ca_game* game, int square) {
    if (square < 0 || square > 63) return '?';
    return game->game.position().board[square];
}

int ca_game_in_check(const ca_game* game) {
    const chessassist::Position& pos = game->game.position();
    return chessassist::isInCheck(pos, pos.sideToMove) ? 1 : 0;
}

int ca_game_status(const ca_game* game) { return static_cast<int>(game->game.status()); }

int ca_game_legal_move_count(const ca_game* game) { return static_cast<int>(game->game.legalMoves().size()); }

int ca_game_legal_move_uci(const ca_game* game, int index, char* buf, int size) {
    std::vector<chessassist::Move> moves = game->game.legalMoves();
    if (index < 0 || index >= static_cast<int>(moves.size())) return copyOut("", buf, size);
    return copyOut(chessassist::moveToUci(moves[index]), buf, size);
}

int ca_game_play_uci(ca_game* game, const char* uci, char* error_buf, int error_size) {
    std::string error;
    if (game->game.playUci(textOrEmpty(uci), error)) return 1;
    copyOut(error, error_buf, error_size);
    return 0;
}

int ca_game_play_san(ca_game* game, const char* san, char* error_buf, int error_size) {
    std::string error;
    if (game->game.playSan(textOrEmpty(san), error)) return 1;
    copyOut(error, error_buf, error_size);
    return 0;
}

int ca_game_undo(ca_game* game) { return game->game.undo() ? 1 : 0; }
int ca_game_redo(ca_game* game) { return game->game.redo() ? 1 : 0; }

int ca_game_ply_count(const ca_game* game) { return game->game.plyCount(); }

int ca_game_san_at(const ca_game* game, int index, char* buf, int size) {
    if (index < 0 || index >= game->game.plyCount()) return copyOut("", buf, size);
    return copyOut(game->game.sanAt(index), buf, size);
}

int ca_game_uci_at(const ca_game* game, int index, char* buf, int size) {
    if (index < 0 || index >= game->game.plyCount()) return copyOut("", buf, size);
    return copyOut(chessassist::moveToUci(game->game.moveAt(index)), buf, size);
}

int ca_game_can_claim_draw(const ca_game* game) {
    if (game->game.isOver()) return 0;
    return (game->game.canClaimThreefold() || game->game.canClaimFiftyMove()) ? 1 : 0;
}

int ca_game_claim_draw(ca_game* game) { return game->game.claimDraw() ? 1 : 0; }
int ca_game_agree_draw(ca_game* game) { return game->game.agreeDraw() ? 1 : 0; }
int ca_game_resign(ca_game* game, int side) { return game->game.resign(toColor(side)) ? 1 : 0; }
int ca_game_timeout(ca_game* game, int side) { return game->game.timeout(toColor(side)) ? 1 : 0; }

void ca_game_set_tag(ca_game* game, const char* name, const char* value) {
    if (name == nullptr) return;
    game->game.setTag(name, textOrEmpty(value));
}

int ca_perft(const char* fen, int depth, uint64_t* nodes, char* error_buf, int error_size) {
    if (depth < 0 || depth > 8) {
        copyOut("Depth must be between 0 and 8", error_buf, error_size);
        return 0;
    }
    chessassist::Position pos;
    std::string error;
    std::string text = (fen == nullptr || fen[0] == '\0') ? std::string(chessassist::kStartFen) : std::string(fen);
    if (!chessassist::parseFen(text, pos, error)) {
        copyOut(error, error_buf, error_size);
        return 0;
    }
    if (nodes != nullptr) *nodes = chessassist::perft(pos, depth);
    return 1;
}
