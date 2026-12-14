#include "../include/chess_engines.h"

extern "C" {
#ifdef CA_HAVE_SF18
int sf18_start(const char*);
void sf18_send(const char*);
int sf18_read_line(char*, int, int);
int sf18_is_running(void);
int sf18_exit_code(void);
void sf18_stop(void);
#endif
#ifdef CA_HAVE_SF19
int sf19_start(const char*);
void sf19_send(const char*);
int sf19_read_line(char*, int, int);
int sf19_is_running(void);
int sf19_exit_code(void);
void sf19_stop(void);
#endif
#ifdef CA_HAVE_RODENT
int rodent_start(const char*);
void rodent_send(const char*);
int rodent_read_line(char*, int, int);
int rodent_is_running(void);
int rodent_exit_code(void);
void rodent_stop(void);
#endif
}

namespace {

struct EngineTable {
    int (*start)(const char*);
    void (*send)(const char*);
    int (*readLine)(char*, int, int);
    int (*isRunning)(void);
    int (*exitCode)(void);
    void (*stop)(void);
};

const EngineTable* table(int engine) {
    switch (engine) {
#ifdef CA_HAVE_SF18
        case CA_ENGINE_STOCKFISH_18: {
            static const EngineTable t{sf18_start, sf18_send, sf18_read_line, sf18_is_running, sf18_exit_code, sf18_stop};
            return &t;
        }
#endif
#ifdef CA_HAVE_SF19
        case CA_ENGINE_STOCKFISH_19: {
            static const EngineTable t{sf19_start, sf19_send, sf19_read_line, sf19_is_running, sf19_exit_code, sf19_stop};
            return &t;
        }
#endif
#ifdef CA_HAVE_RODENT
        case CA_ENGINE_RODENT_IV: {
            static const EngineTable t{rodent_start, rodent_send, rodent_read_line, rodent_is_running,
                                       rodent_exit_code, rodent_stop};
            return &t;
        }
#endif
        default:
            return nullptr;
    }
}

}  // namespace

extern "C" {

int ca_engine_compiled(int engine) { return table(engine) != nullptr ? 1 : 0; }

int ca_engine_start(int engine, const char* data_path) {
    const EngineTable* t = table(engine);
    return t != nullptr ? t->start(data_path) : 0;
}

void ca_engine_send(int engine, const char* line) {
    if (const EngineTable* t = table(engine)) t->send(line);
}

int ca_engine_read_line(int engine, char* buf, int size, int timeout_ms) {
    const EngineTable* t = table(engine);
    return t != nullptr ? t->readLine(buf, size, timeout_ms) : -3;
}

int ca_engine_is_running(int engine) {
    const EngineTable* t = table(engine);
    return t != nullptr ? t->isRunning() : 0;
}

int ca_engine_exit_code(int engine) {
    const EngineTable* t = table(engine);
    return t != nullptr ? t->exitCode() : -1;
}

void ca_engine_stop(int engine) {
    if (const EngineTable* t = table(engine)) t->stop();
}

}  // extern "C"
