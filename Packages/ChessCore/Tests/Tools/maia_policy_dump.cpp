// Prints Maia policy and WDL for positions read from stdin, one per line:
//   <fen or "startpos"> | <space-separated uci moves>
// Output per position: "position <n>", "wdl <w> <d> <l>", then "<uci> <index> <percent> <logit>" per legal move.
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>

#include "game.h"
#include "maia.h"

using namespace chessassist;

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: maia_policy_dump <weights.pb.gz>\n"); return 2; }
    MaiaNetwork net;
    std::string error;
    if (!net.loadFile(argv[1], error)) { std::fprintf(stderr, "load failed: %s\n", error.c_str()); return 1; }
    std::string line;
    int n = 0;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        size_t bar = line.find('|');
        std::string fen = line.substr(0, bar);
        std::string moves = bar == std::string::npos ? "" : line.substr(bar + 1);
        while (!fen.empty() && fen.back() == ' ') fen.pop_back();
        Game game;
        if (fen != "startpos" && !game.setup(fen, error)) { std::printf("error %s\n", error.c_str()); continue; }
        std::istringstream ms(moves);
        std::string m;
        bool ok = true;
        while (ms >> m) ok = ok && game.playUci(m, error);
        if (!ok) { std::printf("error %s\n", error.c_str()); continue; }
        PolicyResult r;
        if (!evaluatePolicy(net, game.positions(), r, error)) { std::printf("error %s\n", error.c_str()); continue; }
        std::printf("position %d\nwdl %.6f %.6f %.6f\n", n++, r.wdl[0], r.wdl[1], r.wdl[2]);
        for (const PolicyMove& pm : r.moves)
            std::printf("%s %d %.6f %.7f\n", pm.uci.c_str(), policyIndexForMove(game.position(), pm.move), pm.probability * 100.0, pm.logit);
    }
    return 0;
}
