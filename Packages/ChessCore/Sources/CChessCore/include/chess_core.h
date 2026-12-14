/* C interface to the chess rules core, used by the Swift layer.
 * Squares: 0 = a1 ... 7 = h1, 56 = a8 ... 63 = h8.
 * String getters copy into buf (NUL-terminated, truncated if needed) and
 * return the full length of the string without the NUL. Call with
 * buf = NULL, size = 0 to ask for the length first. */
#ifndef CHESS_CORE_H
#define CHESS_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ca_game ca_game;

enum {
    CA_WHITE = 0,
    CA_BLACK = 1
};

enum {
    CA_STATUS_ONGOING = 0,
    CA_STATUS_CHECKMATE = 1,
    CA_STATUS_STALEMATE = 2,
    CA_STATUS_INSUFFICIENT_MATERIAL = 3,
    CA_STATUS_FIVEFOLD_REPETITION = 4,
    CA_STATUS_SEVENTY_FIVE_MOVE = 5,
    CA_STATUS_RESIGNATION = 6,
    CA_STATUS_TIMEOUT = 7,
    CA_STATUS_DRAW_CLAIMED = 8,
    CA_STATUS_DRAW_AGREED = 9,
    CA_STATUS_RESULT_FROM_RECORD = 10
};

/* fen may be NULL or "" for the standard start position. Returns NULL on error. */
ca_game* ca_game_create(const char* fen, char* error_buf, int error_size);
ca_game* ca_game_create_from_pgn(const char* pgn, char* error_buf, int error_size);
void ca_game_destroy(ca_game* game);

int ca_game_fen(const ca_game* game, char* buf, int size);
int ca_game_start_fen(const ca_game* game, char* buf, int size);
int ca_game_pgn(const ca_game* game, char* buf, int size);
int ca_game_result(const ca_game* game, char* buf, int size);

int ca_game_side_to_move(const ca_game* game);
char ca_game_piece_at(const ca_game* game, int square); /* '.' when empty, '?' when out of range */
int ca_game_in_check(const ca_game* game);
int ca_game_status(const ca_game* game);

int ca_game_legal_move_count(const ca_game* game);
int ca_game_legal_move_uci(const ca_game* game, int index, char* buf, int size);

/* Return 1 on success, 0 on failure (error text written to error_buf). */
int ca_game_play_uci(ca_game* game, const char* uci, char* error_buf, int error_size);
int ca_game_play_san(ca_game* game, const char* san, char* error_buf, int error_size);
int ca_game_undo(ca_game* game);
int ca_game_redo(ca_game* game);

int ca_game_ply_count(const ca_game* game);
int ca_game_san_at(const ca_game* game, int index, char* buf, int size);
int ca_game_uci_at(const ca_game* game, int index, char* buf, int size);

int ca_game_can_claim_draw(const ca_game* game);
int ca_game_claim_draw(ca_game* game);
int ca_game_agree_draw(ca_game* game);
int ca_game_resign(ca_game* game, int side);
int ca_game_timeout(ca_game* game, int side);

void ca_game_set_tag(ca_game* game, const char* name, const char* value);

/* Returns 1 and writes the node count on success, 0 on invalid FEN or depth. */
int ca_perft(const char* fen, int depth, uint64_t* nodes, char* error_buf, int error_size);

#ifdef __cplusplus
}
#endif

#endif
