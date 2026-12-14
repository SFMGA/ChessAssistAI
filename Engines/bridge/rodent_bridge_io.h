// Force-included into every Rodent IV translation unit (-include).
// Rodent uses C stdio for UCI; these macros route stdin/stdout through in-memory
// queues and turn exit() into an exception. All system headers that declare the
// wrapped functions are included first, so the macros never rename a declaration.
#pragma once

#include <cctype>
#include <cinttypes>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

struct RodentExit {
    int code;
};

char* rodent_bridge_fgets(char* s, int n, FILE* f);
int rodent_bridge_printf(const char* fmt, ...);
int rodent_bridge_fprintf(FILE* f, const char* fmt, ...);
int rodent_bridge_vfprintf(FILE* f, const char* fmt, va_list ap);
int rodent_bridge_fflush(FILE* f);
void rodent_bridge_setbuf(FILE* f, char* buf);
[[noreturn]] void rodent_bridge_exit(int code);

#define fgets(s, n, f) rodent_bridge_fgets(s, n, f)
#define printf(...) rodent_bridge_printf(__VA_ARGS__)
#define fprintf(...) rodent_bridge_fprintf(__VA_ARGS__)
#define vfprintf(f, fmt, ap) rodent_bridge_vfprintf(f, fmt, ap)
#define fflush(f) rodent_bridge_fflush(f)
#define setbuf(f, b) rodent_bridge_setbuf(f, b)
#define exit(c) rodent_bridge_exit(c)
