// Force-included into every patched Stockfish translation unit (-include).
// The build renames the namespace per version (-DStockfish=Stockfish18 etc.), so each
// version gets its own streams and entry points.
#pragma once

#include <iostream>

namespace Stockfish {
namespace Bridge {

std::istream& in();
std::ostream& out();
std::ostream& err();

// Thrown instead of exiting the process.
struct FatalError {
    int code;
};

[[noreturn]] void fatal(int code);

}  // namespace Bridge
}  // namespace Stockfish
