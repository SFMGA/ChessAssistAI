/* C interface to the analysis, human-engine, book, review, vision and live modules.
 * Structured results are returned as JSON strings allocated with malloc; release them
 * with ca_free_string. Functions returning a handle return NULL on failure and write a
 * message into error_buf. All functions are safe to call with NULL handles (they fail). */
#ifndef CHESS_AI_H
#define CHESS_AI_H

#include <stdint.h>

#include "chess_core.h"

#ifdef __cplusplus
extern "C" {
#endif

void ca_free_string(char* s);

/* ---- Maia networks and the human engine ---------------------------------------- */
typedef struct ca_maia ca_maia;
ca_maia* ca_maia_load(const char* path, char* error_buf, int error_size);
void ca_maia_free(ca_maia* net);
/* {"moves":[{"uci","san","probability"}...],"wdl":[w,d,l]} for the game's current position. */
char* ca_maia_policy_json(const ca_maia* net, const ca_game* game);
/* style_json: {"aggressiveness":0.5,...,"personality":"AggressiveAttacker"} (missing keys = 0.5;
 * a personality fills defaults that explicit keys then override). stronger/weaker may be NULL.
 * Returns the decision JSON or {"error": "..."}. */
char* ca_human_choose_json(const ca_maia* target, const ca_maia* stronger, const ca_maia* weaker,
                           const ca_game* game, const char* style_json, uint64_t seed, int deterministic);
/* [{"id":0,"name":"Balanced","style":{...}}, ...] */
char* ca_personalities_json(void);

/* ---- Opening books and ECO -------------------------------------------------------- */
typedef struct ca_book ca_book;
ca_book* ca_book_load(const char* path, char* error_buf, int error_size);
/* Builds a book from PGN text (many games). Returns NULL on error. */
ca_book* ca_book_build_from_pgn(const char* pgn_text, int max_ply, int min_score, char* error_buf, int error_size);
int ca_book_save(const ca_book* book, const char* path);
int ca_book_entry_count(const ca_book* book);
void ca_book_free(ca_book* book);
char* ca_book_moves_json(const ca_book* book, const ca_game* game);
/* options_json: {"maxBookPly","minWeight","excluded":[],"weightExponent","human":{uci:p},
 * "humanBlend","repertoire":[],"repertoireBonus","recent":{uci:n},"recentPenalty"} */
char* ca_book_choose_json(const ca_book* book, const ca_game* game, const char* options_json, uint64_t seed);
uint64_t ca_polyglot_key(const ca_game* game);

typedef struct ca_eco ca_eco;
ca_eco* ca_eco_load(const char* tsv_text, char* error_buf, int error_size);
void ca_eco_free(ca_eco* eco);
char* ca_eco_classify_json(const ca_eco* eco, const ca_game* game); /* {"eco","name","ply"} or {} */
/* Name of the game's current position only (no earlier positions), or {}. */
char* ca_eco_lookup_json(const ca_eco* eco, const ca_game* game);
/* 1 when the current position lies on any named opening line (any move order), else 0. */
int ca_eco_is_theory(const ca_eco* eco, const ca_game* game);
char* ca_eco_search_json(const ca_eco* eco, const char* text, int limit);

/* ---- UCI output parsing ------------------------------------------------------------ */
char* ca_uci_parse_info_json(const char* line);   /* {} when not an info line */
char* ca_uci_parse_option_json(const char* line); /* {} when not an option line */

/* ---- Review -------------------------------------------------------------------------- */
/* input_json: {"pgn": "...", "analysis":[{"valid":true,"mate":false,"score":34,"best":"e2e4",
 *   "pv":["e2e4",...],"depth":18,"alternatives":[{"move":"d2d4","mate":false,"score":30}]}...],
 *   "book":[true,false,...], "times":[ms,...]}
 * analysis has one entry per position (moves + 1). Returns review JSON (moves, summaries,
 * critical plies, graph, exercises for both colours) or {"error": "..."}. */
char* ca_review_json(const char* input_json);
/* profile_json: accumulated profile (or "{}"), review_input_json: as above,
 * player: 0 white / 1 black. Returns the updated profile JSON with "insights". */
char* ca_profile_add_game_json(const char* profile_json, const char* review_input_json, int player,
                               const char* opening_name, const char* result);
char* ca_exercise_hint(const char* exercise_json, int level);

/* ---- Vision ------------------------------------------------------------------------- */
/* Gray images: 8-bit, `stride` bytes per row. Corners: 8 doubles x,y for a8,h8,h1,a1. */
int ca_vision_warp(const uint8_t* gray, int width, int height, int stride, const double* corners, int size,
                   uint8_t* out /* size*size */);
int ca_vision_quad_plausible(const double* corners, int width, int height);
typedef struct ca_squares ca_squares;
ca_squares* ca_vision_describe(const uint8_t* rectified, int size);
void ca_vision_squares_free(ca_squares* s);
void ca_vision_change_scores(const ca_squares* reference, const ca_squares* current, float* out64);
double ca_vision_mean_abs_diff(const uint8_t* a, const uint8_t* b, int count);
double ca_vision_grid_alignment(const uint8_t* rectified, int size);
/* Returns 1 and writes x,y,size when a digital board is found. */
int ca_vision_locate_digital(const uint8_t* gray, int width, int height, int stride, int min_size, int* x, int* y,
                             int* size);
typedef struct ca_classifier ca_classifier;
/* placement: 64 chars, index = square (a1 = 0); NULL = standard start position. */
ca_classifier* ca_classifier_calibrate(const uint8_t* rectified, int size, const char* placement, char* error_buf,
                                       int error_size);
void ca_classifier_free(ca_classifier* c);
void ca_classifier_classify(const ca_classifier* c, const uint8_t* rectified, int size, char* labels64,
                            float* confidence64);
/* Refines the classifier from a board whose placement (64 chars) is confirmed. */
void ca_classifier_learn(ca_classifier* c, const uint8_t* rectified, int size, const char* placement);
int ca_vision_white_at_bottom(const uint8_t* rectified, int size);

/* ---- Live synchronisation and session policy --------------------------------------- */
typedef struct ca_sync ca_sync;
ca_sync* ca_sync_create(const ca_game* start, float change_threshold, int stable_frames);
void ca_sync_free(ca_sync* s);
/* Observation: stable/obstructed/aligned flags, optional change[64], change_prev[64],
 * labels[64]+confidence[64] (pass NULL for absent arrays). Returns event JSON
 * {"type":"MoveApplied","uci":..,"san":..,"candidates":[..],"squares":[..],"generation":n}. */
char* ca_sync_process(ca_sync* s, int stable, int obstructed, int aligned, const float* change,
                      const float* change_prev, const char* labels, const float* confidence);
int ca_sync_apply_user_move(ca_sync* s, const char* uci, char* error_buf, int error_size);
int ca_sync_undo(ca_sync* s);
uint64_t ca_sync_generation(const ca_sync* s);
int ca_sync_needs_reference(const ca_sync* s);
void ca_sync_reference_taken(ca_sync* s);
/* Copy of the synchroniser's game (caller frees with ca_game_destroy). */
ca_game* ca_sync_copy_game(const ca_sync* s);

/* type and source use the order of SessionType / InputSource in live.h. */
char* ca_session_capabilities_json(int type, int source, int game_finished);

#ifdef __cplusplus
}
#endif

#endif
