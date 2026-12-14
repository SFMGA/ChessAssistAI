#include "position.h"

#include <cctype>
#include <sstream>

namespace chessassist {

const char* const kStartFen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

namespace {

// Steps are {file delta, rank delta}.
const int kKnightSteps[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
const int kKingSteps[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
const int kBishopDirs[4][2] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
const int kRookDirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

int makeSquare(int file, int rank) { return rank * 8 + file; }
bool onBoard(int file, int rank) { return file >= 0 && file < 8 && rank >= 0 && rank < 8; }

bool isWhitePiece(char p) { return p >= 'A' && p <= 'Z'; }
bool isBlackPiece(char p) { return p >= 'a' && p <= 'z'; }
bool belongsTo(char p, Color c) { return c == Color::White ? isWhitePiece(p) : isBlackPiece(p); }

char pieceFor(Color c, char upperKind) {
    return c == Color::White ? upperKind : static_cast<char>(std::tolower(upperKind));
}

bool parseNonNegativeInt(const std::string& text, int& value) {
    if (text.empty() || text.size() > 6) return false;
    value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
    }
    return true;
}

void addPawnMove(std::vector<Move>& out, int from, int to, bool promotes, bool doublePush) {
    if (promotes) {
        const char kinds[4] = {'q', 'r', 'b', 'n'};
        for (char kind : kinds) {
            Move m;
            m.from = from;
            m.to = to;
            m.promotion = kind;
            out.push_back(m);
        }
        return;
    }
    Move m;
    m.from = from;
    m.to = to;
    m.isDoublePush = doublePush;
    out.push_back(m);
}

void addSimpleMove(std::vector<Move>& out, int from, int to) {
    Move m;
    m.from = from;
    m.to = to;
    out.push_back(m);
}

void generateCastling(const Position& pos, std::vector<Move>& out) {
    Color us = pos.sideToMove;
    Color them = opposite(us);
    int base = (us == Color::White) ? 0 : 56;
    bool kingSide = (us == Color::White) ? pos.castleWhiteKing : pos.castleBlackKing;
    bool queenSide = (us == Color::White) ? pos.castleWhiteQueen : pos.castleBlackQueen;
    char king = pieceFor(us, 'K');
    char rook = pieceFor(us, 'R');

    if (pos.board[base + 4] != king) return;
    if (!kingSide && !queenSide) return;
    if (isSquareAttacked(pos, base + 4, them)) return;

    if (kingSide && pos.board[base + 7] == rook && pos.board[base + 5] == '.' && pos.board[base + 6] == '.' &&
        !isSquareAttacked(pos, base + 5, them) && !isSquareAttacked(pos, base + 6, them)) {
        Move m;
        m.from = base + 4;
        m.to = base + 6;
        m.isCastle = true;
        out.push_back(m);
    }
    if (queenSide && pos.board[base + 0] == rook && pos.board[base + 1] == '.' && pos.board[base + 2] == '.' &&
        pos.board[base + 3] == '.' && !isSquareAttacked(pos, base + 3, them) &&
        !isSquareAttacked(pos, base + 2, them)) {
        Move m;
        m.from = base + 4;
        m.to = base + 2;
        m.isCastle = true;
        out.push_back(m);
    }
}

void generatePseudoLegal(const Position& pos, std::vector<Move>& out) {
    Color us = pos.sideToMove;
    Color them = opposite(us);

    for (int from = 0; from < 64; ++from) {
        char piece = pos.board[from];
        if (!belongsTo(piece, us)) continue;
        int file = from % 8;
        int rank = from / 8;
        char kind = static_cast<char>(std::toupper(piece));

        if (kind == 'P') {
            int forward = (us == Color::White) ? 1 : -1;
            int startRank = (us == Color::White) ? 1 : 6;
            int lastRank = (us == Color::White) ? 7 : 0;
            int nextRank = rank + forward;
            if (nextRank < 0 || nextRank > 7) continue;

            int ahead = makeSquare(file, nextRank);
            if (pos.board[ahead] == '.') {
                addPawnMove(out, from, ahead, nextRank == lastRank, false);
                if (rank == startRank) {
                    int twoAhead = makeSquare(file, rank + 2 * forward);
                    if (pos.board[twoAhead] == '.') addPawnMove(out, from, twoAhead, false, true);
                }
            }
            for (int df = -1; df <= 1; df += 2) {
                int targetFile = file + df;
                if (targetFile < 0 || targetFile > 7) continue;
                int target = makeSquare(targetFile, nextRank);
                if (belongsTo(pos.board[target], them)) {
                    addPawnMove(out, from, target, nextRank == lastRank, false);
                } else if (target == pos.epSquare && pos.board[target] == '.') {
                    Move m;
                    m.from = from;
                    m.to = target;
                    m.isEnPassant = true;
                    out.push_back(m);
                }
            }
        } else if (kind == 'N' || kind == 'K') {
            const int (*steps)[2] = (kind == 'N') ? kKnightSteps : kKingSteps;
            for (int i = 0; i < 8; ++i) {
                int f = file + steps[i][0];
                int r = rank + steps[i][1];
                if (!onBoard(f, r)) continue;
                int to = makeSquare(f, r);
                if (!belongsTo(pos.board[to], us)) addSimpleMove(out, from, to);
            }
        } else {
            bool diagonal = (kind == 'B' || kind == 'Q');
            bool straight = (kind == 'R' || kind == 'Q');
            for (int group = 0; group < 2; ++group) {
                if (group == 0 && !diagonal) continue;
                if (group == 1 && !straight) continue;
                const int (*dirs)[2] = (group == 0) ? kBishopDirs : kRookDirs;
                for (int d = 0; d < 4; ++d) {
                    int f = file + dirs[d][0];
                    int r = rank + dirs[d][1];
                    while (onBoard(f, r)) {
                        int to = makeSquare(f, r);
                        char target = pos.board[to];
                        if (belongsTo(target, us)) break;
                        addSimpleMove(out, from, to);
                        if (target != '.') break;
                        f += dirs[d][0];
                        r += dirs[d][1];
                    }
                }
            }
        }
    }
    generateCastling(pos, out);
}

bool hasAnyLegalMove(const Position& pos) { return !legalMoves(pos).empty(); }

std::string stripSanDecorations(const std::string& san) {
    std::string result;
    for (char c : san) {
        if (c == '+' || c == '#' || c == '!' || c == '?') continue;
        result += c;
    }
    // Accept zero-based castling notation as well.
    if (result == "0-0") result = "O-O";
    if (result == "0-0-0") result = "O-O-O";
    return result;
}

}  // namespace

Position startPosition() {
    Position pos;
    std::string error;
    parseFen(kStartFen, pos, error);
    return pos;
}

std::string squareName(int square) {
    std::string name;
    name += static_cast<char>('a' + square % 8);
    name += static_cast<char>('1' + square / 8);
    return name;
}

bool parseSquare(const std::string& text, int& square) {
    if (text.size() != 2) return false;
    char f = text[0];
    char r = text[1];
    if (f < 'a' || f > 'h' || r < '1' || r > '8') return false;
    square = makeSquare(f - 'a', r - '1');
    return true;
}

bool parseFen(const std::string& fen, Position& out, std::string& error) {
    std::istringstream in(fen);
    std::string placement, side, castling, ep;
    if (!(in >> placement >> side >> castling >> ep)) {
        error = "FEN needs at least 4 fields";
        return false;
    }
    int halfmove = 0;
    int fullmove = 1;
    std::string halfText, fullText, extra;
    if (in >> halfText) {
        if (!(in >> fullText)) {
            error = "FEN has a halfmove clock but no fullmove number";
            return false;
        }
        if (!parseNonNegativeInt(halfText, halfmove)) {
            error = "Invalid halfmove clock";
            return false;
        }
        if (!parseNonNegativeInt(fullText, fullmove) || fullmove < 1) {
            error = "Invalid fullmove number";
            return false;
        }
        if (in >> extra) {
            error = "FEN has too many fields";
            return false;
        }
    }

    Position pos;
    for (int i = 0; i < 64; ++i) pos.board[i] = '.';

    int rank = 7;
    int file = 0;
    for (char c : placement) {
        if (c == '/') {
            if (file != 8) {
                error = "Rank " + std::to_string(rank + 1) + " does not have 8 squares";
                return false;
            }
            --rank;
            file = 0;
            if (rank < 0) {
                error = "Too many ranks";
                return false;
            }
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
            if (file > 8) {
                error = "Rank " + std::to_string(rank + 1) + " has more than 8 squares";
                return false;
            }
        } else if (std::string("PNBRQKpnbrqk").find(c) != std::string::npos) {
            if (file > 7) {
                error = "Rank " + std::to_string(rank + 1) + " has more than 8 squares";
                return false;
            }
            pos.board[makeSquare(file, rank)] = c;
            ++file;
        } else {
            error = std::string("Invalid character in placement: ") + c;
            return false;
        }
    }
    if (rank != 0 || file != 8) {
        error = "Placement must describe exactly 8 ranks of 8 squares";
        return false;
    }

    if (side == "w") {
        pos.sideToMove = Color::White;
    } else if (side == "b") {
        pos.sideToMove = Color::Black;
    } else {
        error = "Side to move must be w or b";
        return false;
    }

    if (castling != "-") {
        for (char c : castling) {
            bool* flag = nullptr;
            if (c == 'K') flag = &pos.castleWhiteKing;
            if (c == 'Q') flag = &pos.castleWhiteQueen;
            if (c == 'k') flag = &pos.castleBlackKing;
            if (c == 'q') flag = &pos.castleBlackQueen;
            if (flag == nullptr || *flag) {
                error = "Invalid castling field: " + castling;
                return false;
            }
            *flag = true;
        }
    }

    if (ep != "-") {
        if (!parseSquare(ep, pos.epSquare)) {
            error = "Invalid en passant square: " + ep;
            return false;
        }
    }
    pos.halfmoveClock = halfmove;
    pos.fullmoveNumber = fullmove;

    // Material sanity.
    int whiteKings = 0, blackKings = 0, whitePawns = 0, blackPawns = 0, whiteCount = 0, blackCount = 0;
    for (int sq = 0; sq < 64; ++sq) {
        char p = pos.board[sq];
        if (p == '.') continue;
        if (isWhitePiece(p)) ++whiteCount; else ++blackCount;
        if (p == 'K') ++whiteKings;
        if (p == 'k') ++blackKings;
        if (p == 'P') ++whitePawns;
        if (p == 'p') ++blackPawns;
        if ((p == 'P' || p == 'p') && (sq / 8 == 0 || sq / 8 == 7)) {
            error = "Pawn on the first or last rank at " + squareName(sq);
            return false;
        }
    }
    if (whiteKings != 1 || blackKings != 1) {
        error = "Each side must have exactly one king";
        return false;
    }
    if (whitePawns > 8 || blackPawns > 8 || whiteCount > 16 || blackCount > 16) {
        error = "Too many pieces or pawns for one side";
        return false;
    }

    // Castling rights must match king and rook placement.
    if ((pos.castleWhiteKing && (pos.board[4] != 'K' || pos.board[7] != 'R')) ||
        (pos.castleWhiteQueen && (pos.board[4] != 'K' || pos.board[0] != 'R')) ||
        (pos.castleBlackKing && (pos.board[60] != 'k' || pos.board[63] != 'r')) ||
        (pos.castleBlackQueen && (pos.board[60] != 'k' || pos.board[56] != 'r'))) {
        error = "Castling rights do not match king and rook placement";
        return false;
    }

    // En passant square must sit behind a pawn that just made a double push.
    if (pos.epSquare >= 0) {
        int sq = pos.epSquare;
        bool ok = false;
        if (pos.sideToMove == Color::Black && sq / 8 == 2) {
            ok = pos.board[sq] == '.' && pos.board[sq - 8] == '.' && pos.board[sq + 8] == 'P';
        } else if (pos.sideToMove == Color::White && sq / 8 == 5) {
            ok = pos.board[sq] == '.' && pos.board[sq + 8] == '.' && pos.board[sq - 8] == 'p';
        }
        if (!ok) {
            error = "En passant square " + ep + " is not consistent with the position";
            return false;
        }
    }

    if (isInCheck(pos, opposite(pos.sideToMove))) {
        error = "The side not to move is in check";
        return false;
    }

    out = pos;
    return true;
}

std::string toFen(const Position& pos) {
    std::string fen;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            char p = pos.board[makeSquare(file, rank)];
            if (p == '.') {
                ++empty;
            } else {
                if (empty > 0) fen += static_cast<char>('0' + empty);
                empty = 0;
                fen += p;
            }
        }
        if (empty > 0) fen += static_cast<char>('0' + empty);
        if (rank > 0) fen += '/';
    }
    fen += (pos.sideToMove == Color::White) ? " w " : " b ";
    std::string castling;
    if (pos.castleWhiteKing) castling += 'K';
    if (pos.castleWhiteQueen) castling += 'Q';
    if (pos.castleBlackKing) castling += 'k';
    if (pos.castleBlackQueen) castling += 'q';
    fen += castling.empty() ? "-" : castling;
    fen += ' ';
    fen += (pos.epSquare >= 0) ? squareName(pos.epSquare) : "-";
    fen += ' ' + std::to_string(pos.halfmoveClock) + ' ' + std::to_string(pos.fullmoveNumber);
    return fen;
}

bool isSquareAttacked(const Position& pos, int square, Color byColor) {
    int file = square % 8;
    int rank = square / 8;

    // Pawns attack diagonally forward, so look one rank "behind" the square.
    int pawnRank = (byColor == Color::White) ? rank - 1 : rank + 1;
    char pawn = pieceFor(byColor, 'P');
    for (int df = -1; df <= 1; df += 2) {
        if (onBoard(file + df, pawnRank) && pos.board[makeSquare(file + df, pawnRank)] == pawn) return true;
    }

    char knight = pieceFor(byColor, 'N');
    char king = pieceFor(byColor, 'K');
    for (int i = 0; i < 8; ++i) {
        int f = file + kKnightSteps[i][0];
        int r = rank + kKnightSteps[i][1];
        if (onBoard(f, r) && pos.board[makeSquare(f, r)] == knight) return true;
        f = file + kKingSteps[i][0];
        r = rank + kKingSteps[i][1];
        if (onBoard(f, r) && pos.board[makeSquare(f, r)] == king) return true;
    }

    char bishop = pieceFor(byColor, 'B');
    char rook = pieceFor(byColor, 'R');
    char queen = pieceFor(byColor, 'Q');
    for (int d = 0; d < 4; ++d) {
        int f = file + kBishopDirs[d][0];
        int r = rank + kBishopDirs[d][1];
        while (onBoard(f, r)) {
            char p = pos.board[makeSquare(f, r)];
            if (p != '.') {
                if (p == bishop || p == queen) return true;
                break;
            }
            f += kBishopDirs[d][0];
            r += kBishopDirs[d][1];
        }
        f = file + kRookDirs[d][0];
        r = rank + kRookDirs[d][1];
        while (onBoard(f, r)) {
            char p = pos.board[makeSquare(f, r)];
            if (p != '.') {
                if (p == rook || p == queen) return true;
                break;
            }
            f += kRookDirs[d][0];
            r += kRookDirs[d][1];
        }
    }
    return false;
}

bool isInCheck(const Position& pos, Color color) {
    char king = pieceFor(color, 'K');
    for (int sq = 0; sq < 64; ++sq) {
        if (pos.board[sq] == king) return isSquareAttacked(pos, sq, opposite(color));
    }
    return false;
}

Position applyMove(const Position& pos, const Move& move) {
    Position next = pos;
    char piece = pos.board[move.from];
    char captured = pos.board[move.to];
    bool isPawn = (piece == 'P' || piece == 'p');
    Color us = pos.sideToMove;

    next.board[move.from] = '.';
    next.board[move.to] = piece;

    if (move.isEnPassant) {
        int capturedSquare = makeSquare(move.to % 8, move.from / 8);
        captured = next.board[capturedSquare];
        next.board[capturedSquare] = '.';
    }
    if (move.promotion != 0) {
        next.board[move.to] = pieceFor(us, static_cast<char>(std::toupper(move.promotion)));
    }
    if (move.isCastle) {
        int base = (us == Color::White) ? 0 : 56;
        bool kingSide = (move.to % 8 == 6);
        int rookFrom = base + (kingSide ? 7 : 0);
        int rookTo = base + (kingSide ? 5 : 3);
        next.board[rookTo] = next.board[rookFrom];
        next.board[rookFrom] = '.';
    }

    if (piece == 'K') next.castleWhiteKing = next.castleWhiteQueen = false;
    if (piece == 'k') next.castleBlackKing = next.castleBlackQueen = false;
    if (move.from == 0 || move.to == 0) next.castleWhiteQueen = false;
    if (move.from == 7 || move.to == 7) next.castleWhiteKing = false;
    if (move.from == 56 || move.to == 56) next.castleBlackQueen = false;
    if (move.from == 63 || move.to == 63) next.castleBlackKing = false;

    next.epSquare = move.isDoublePush ? (move.from + move.to) / 2 : -1;
    next.halfmoveClock = (isPawn || captured != '.') ? 0 : pos.halfmoveClock + 1;
    if (us == Color::Black) next.fullmoveNumber = pos.fullmoveNumber + 1;
    next.sideToMove = opposite(us);
    return next;
}

std::vector<Move> legalMoves(const Position& pos) {
    std::vector<Move> pseudo;
    pseudo.reserve(64);
    generatePseudoLegal(pos, pseudo);

    std::vector<Move> legal;
    legal.reserve(pseudo.size());
    for (const Move& m : pseudo) {
        Position next = applyMove(pos, m);
        if (!isInCheck(next, pos.sideToMove)) legal.push_back(m);
    }
    return legal;
}

std::string moveToUci(const Move& move) {
    std::string uci = squareName(move.from) + squareName(move.to);
    if (move.promotion != 0) uci += move.promotion;
    return uci;
}

bool findLegalMoveByUci(const Position& pos, const std::string& uci, Move& out) {
    std::string normalized;
    for (char c : uci) normalized += static_cast<char>(std::tolower(c));
    for (const Move& m : legalMoves(pos)) {
        if (moveToUci(m) == normalized) {
            out = m;
            return true;
        }
    }
    return false;
}

std::string moveToSan(const Position& pos, const Move& move) {
    std::string san;
    char piece = pos.board[move.from];
    char kind = static_cast<char>(std::toupper(piece));

    if (move.isCastle) {
        san = (move.to % 8 == 6) ? "O-O" : "O-O-O";
    } else {
        bool capture = (pos.board[move.to] != '.') || move.isEnPassant;
        if (kind == 'P') {
            if (capture) {
                san += static_cast<char>('a' + move.from % 8);
                san += 'x';
            }
            san += squareName(move.to);
            if (move.promotion != 0) {
                san += '=';
                san += static_cast<char>(std::toupper(move.promotion));
            }
        } else {
            san += kind;
            bool ambiguous = false, sameFile = false, sameRank = false;
            for (const Move& other : legalMoves(pos)) {
                if (other.from == move.from || other.to != move.to) continue;
                if (pos.board[other.from] != piece) continue;
                ambiguous = true;
                if (other.from % 8 == move.from % 8) sameFile = true;
                if (other.from / 8 == move.from / 8) sameRank = true;
            }
            if (ambiguous) {
                if (!sameFile) {
                    san += static_cast<char>('a' + move.from % 8);
                } else if (!sameRank) {
                    san += static_cast<char>('1' + move.from / 8);
                } else {
                    san += squareName(move.from);
                }
            }
            if (capture) san += 'x';
            san += squareName(move.to);
        }
    }

    Position after = applyMove(pos, move);
    if (isInCheck(after, after.sideToMove)) san += hasAnyLegalMove(after) ? "+" : "#";
    return san;
}

bool findLegalMoveBySan(const Position& pos, const std::string& san, Move& out) {
    std::string wanted = stripSanDecorations(san);
    if (wanted.empty()) return false;
    for (const Move& m : legalMoves(pos)) {
        if (stripSanDecorations(moveToSan(pos, m)) == wanted) {
            out = m;
            return true;
        }
    }
    return false;
}

uint64_t perft(const Position& pos, int depth) {
    if (depth <= 0) return 1;
    std::vector<Move> moves = legalMoves(pos);
    if (depth == 1) return moves.size();
    uint64_t total = 0;
    for (const Move& m : moves) total += perft(applyMove(pos, m), depth - 1);
    return total;
}

std::string repetitionKey(const Position& pos) {
    std::string fen = toFen(pos);
    // Keep placement, side and castling (first three fields).
    std::istringstream in(fen);
    std::string placement, side, castling;
    in >> placement >> side >> castling;
    std::string key = placement + ' ' + side + ' ' + castling + ' ';

    bool epCaptureLegal = false;
    if (pos.epSquare >= 0) {
        for (const Move& m : legalMoves(pos)) {
            if (m.isEnPassant) {
                epCaptureLegal = true;
                break;
            }
        }
    }
    key += epCaptureLegal ? squareName(pos.epSquare) : "-";
    return key;
}

bool isInsufficientMaterial(const Position& pos) {
    int others = 0;
    int minors = 0;
    int bishops = 0;
    int bishopsOnLight = 0;
    for (int sq = 0; sq < 64; ++sq) {
        char p = pos.board[sq];
        if (p == '.' || p == 'K' || p == 'k') continue;
        ++others;
        char kind = static_cast<char>(std::toupper(p));
        if (kind == 'N' || kind == 'B') ++minors;
        if (kind == 'B') {
            ++bishops;
            bool light = ((sq % 8) + (sq / 8)) % 2 == 1;
            if (light) ++bishopsOnLight;
        }
    }
    if (others == 0) return true;
    if (others == 1 && minors == 1) return true;
    if (bishops == others && (bishopsOnLight == 0 || bishopsOnLight == bishops)) return true;
    return false;
}

}  // namespace chessassist
