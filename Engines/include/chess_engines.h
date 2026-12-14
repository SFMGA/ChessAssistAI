/* In-process UCI engines: Stockfish 18, Stockfish 19 and Rodent IV.
 * Each engine runs its own UCI loop on a background thread; you talk to it with
 * UCI text lines. Only one instance of each engine can run at a time (the engines
 * keep global state).
 *
 * data_path:
 *   Stockfish: directory containing its .nnue files (they are looked up by their
 *              default names; you can also send "setoption name EvalFile ...").
 *   Rodent IV: directory containing the personalities/ folder.
 */
#ifndef CHESS_ENGINES_H
#define CHESS_ENGINES_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
    CA_ENGINE_STOCKFISH_18 = 0,
    CA_ENGINE_STOCKFISH_19 = 1,
    CA_ENGINE_RODENT_IV = 2,
    CA_ENGINE_COUNT = 3
};

/* 1 if the engine was compiled into this build. */
int ca_engine_compiled(int engine);

/* Returns 1 when started, 0 when already running, unknown or not compiled in. */
int ca_engine_start(int engine, const char* data_path);
void ca_engine_send(int engine, const char* line);
/* Line length (>= 0), -1 on timeout, -2 when the engine has exited and all of its
 * output has been read, -3 for an unknown engine. */
int ca_engine_read_line(int engine, char* buf, int size, int timeout_ms);
int ca_engine_is_running(int engine);
int ca_engine_exit_code(int engine);
/* Sends "quit", closes input and joins the engine thread. */
void ca_engine_stop(int engine);

#ifdef __cplusplus
}
#endif

#endif
