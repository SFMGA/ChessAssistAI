// Chess position, move generation and notation.
// Board squares: index 0 = a1, 7 = h1, 56 = a8, 63 = h8 (index = rank * 8 + file).
// Pieces: '.' empty, upper case = white (PNBRQK), lower case = black (pnbrqk).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace chessassist {

enum class Color { White, Black };

inline Color opposite(Color c) { return c == Color::White ? Color::Black : Color::White; }

struct Move {
    int from = 0;
    int to = 0;
    char promotion = 0;  // 'q', 'r', 'b', 'n' or 0 when not a promotion
    bool isEnPassant = false;
    bool isCastle = false;
    bool isDoublePush = false;
};

struct Position {
    char board[64];
    Color sideToMove = Color::White;
    bool castleWhiteKing = false;
    bool castleWhiteQueen = false;
    bool castleBlackKing = false;
    bool castleBlackQueen = false;
    int epSquare = -1;  // square a pawn just skipped over, -1 when none
    int halfmoveClock = 0;
    int fullmoveNumber = 1;
};

extern const char* const kStartFen;

Position startPosition();
bool parseFen(const std::string& fen, Position& out, std::string& error);
std::string toFen(const Position& pos);

std::string squareName(int square);
bool parseSquare(const std::string& text, int& square);

bool isSquareAttacked(const Position& pos, int square, Color byColor);
bool isInCheck(const Position& pos, Color color);

std::vector<Move> legalMoves(const Position& pos);
Position applyMove(const Position& pos, const Move& move);

std::string moveToUci(const Move& move);
bool findLegalMoveByUci(const Position& pos, const std::string& uci, Move& out);

// SAN for a move that is legal in pos, including the + or # suffix.
std::string moveToSan(const Position& pos, const Move& move);
bool findLegalMoveBySan(const Position& pos, const std::string& san, Move& out);

uint64_t perft(const Position& pos, int depth);

// Key used for repetition: placement, side, castling rights and the
// en passant square only when an en passant capture is actually legal.
std::string repetitionKey(const Position& pos);

// Dead positions recognised: K v K, K+minor v K, and positions where the
// only non-king pieces are bishops all standing on one square colour.
bool isInsufficientMaterial(const Position& pos);

}  // namespace chessassist
