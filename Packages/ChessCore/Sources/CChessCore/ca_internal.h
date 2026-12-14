// Definitions of the opaque C API handles shared between the C API source files.
#pragma once

#include "game.h"

struct ca_game {
    chessassist::Game game;
};
