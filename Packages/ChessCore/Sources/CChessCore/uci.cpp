#include "uci.h"

#include <sstream>

namespace chessassist {

namespace {

bool toInt64(const std::string& s, int64_t& v) {
    if (s.empty()) return false;
    size_t i = 0;
    bool negative = false;
    if (s[0] == '-' || s[0] == '+') {
        negative = s[0] == '-';
        i = 1;
    }
    if (i >= s.size() || s.size() - i > 18) return false;
    int64_t r = 0;
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        r = r * 10 + (s[i] - '0');
    }
    v = negative ? -r : r;
    return true;
}

bool toInt(const std::string& s, int& v) {
    int64_t w;
    if (!toInt64(s, w) || w < -2147483647LL || w > 2147483647LL) return false;
    v = static_cast<int>(w);
    return true;
}

bool isInfoKeyword(const std::string& t) {
    static const char* keys[] = {"depth", "seldepth", "multipv", "score", "nodes", "nps", "time", "hashfull",
                                 "tbhits", "pv", "currmove", "currmovenumber", "string", "wdl", "cpuload",
                                 "refutation", "currline", "sbhits"};
    for (const char* k : keys)
        if (t == k) return true;
    return false;
}

}  // namespace

bool parseUciInfo(const std::string& line, UciInfo& out) {
    out = UciInfo();
    std::istringstream in(line);
    std::string token;
    if (!(in >> token) || token != "info") return false;
    std::vector<std::string> tokens;
    while (in >> token) tokens.push_back(token);
    for (size_t i = 0; i < tokens.size(); ++i) {
        const std::string& t = tokens[i];
        auto next = [&](std::string& v) {
            if (i + 1 >= tokens.size()) return false;
            v = tokens[++i];
            return true;
        };
        std::string v;
        if (t == "depth" && next(v)) toInt(v, out.depth);
        else if (t == "seldepth" && next(v)) toInt(v, out.selDepth);
        else if (t == "multipv" && next(v)) toInt(v, out.multiPv);
        else if (t == "nodes" && next(v)) toInt64(v, out.nodes);
        else if (t == "nps" && next(v)) toInt64(v, out.nps);
        else if (t == "time" && next(v)) toInt64(v, out.timeMs);
        else if (t == "hashfull" && next(v)) toInt(v, out.hashFull);
        else if (t == "tbhits" && next(v)) toInt64(v, out.tbHits);
        else if (t == "currmove" && next(v)) out.currMove = v;
        else if (t == "wdl" && i + 3 < tokens.size()) {
            out.hasWdl = toInt(tokens[i + 1], out.wdl[0]) && toInt(tokens[i + 2], out.wdl[1]) &&
                         toInt(tokens[i + 3], out.wdl[2]);
            i += 3;
        } else if (t == "score" && i + 2 < tokens.size()) {
            const std::string& kind = tokens[i + 1];
            int value;
            if ((kind == "cp" || kind == "mate") && toInt(tokens[i + 2], value)) {
                out.score.valid = true;
                out.score.isMate = kind == "mate";
                out.score.value = value;
            }
            i += 2;
            while (i + 1 < tokens.size() && (tokens[i + 1] == "lowerbound" || tokens[i + 1] == "upperbound")) {
                if (tokens[i + 1] == "lowerbound") out.score.lowerBound = true;
                else out.score.upperBound = true;
                ++i;
            }
        } else if (t == "pv") {
            while (i + 1 < tokens.size() && !isInfoKeyword(tokens[i + 1])) out.pv.push_back(tokens[++i]);
        } else if (t == "string") {
            std::string rest;
            for (size_t j = i + 1; j < tokens.size(); ++j) rest += (j > i + 1 ? " " : "") + tokens[j];
            out.string = rest;
            break;
        }
    }
    return true;
}

bool parseUciBestMove(const std::string& line, std::string& bestMove, std::string& ponder) {
    std::istringstream in(line);
    std::string token;
    if (!(in >> token) || token != "bestmove") return false;
    bestMove.clear();
    ponder.clear();
    in >> bestMove;
    if (in >> token && token == "ponder") in >> ponder;
    return !bestMove.empty();
}

bool parseUciOption(const std::string& line, UciOption& out) {
    out = UciOption();
    std::istringstream in(line);
    std::string token;
    if (!(in >> token) || token != "option") return false;
    std::vector<std::string> tokens;
    while (in >> token) tokens.push_back(token);
    std::string* current = nullptr;
    std::string varBuffer;
    bool inVar = false;
    auto flushVar = [&] {
        if (inVar) out.vars.push_back(varBuffer);
        varBuffer.clear();
        inVar = false;
    };
    for (size_t i = 0; i < tokens.size(); ++i) {
        const std::string& t = tokens[i];
        if (t == "name" || t == "type" || t == "default" || t == "min" || t == "max" || t == "var") {
            flushVar();
            if (t == "name") current = &out.name;
            else if (t == "type") current = &out.type;
            else if (t == "default") current = &out.defaultValue;
            else if (t == "var") {
                inVar = true;
                current = &varBuffer;
            } else {
                current = nullptr;
                if (i + 1 < tokens.size()) {
                    int64_t v;
                    if (toInt64(tokens[i + 1], v)) {
                        if (t == "min") {
                            out.min = v;
                            out.hasMin = true;
                        } else {
                            out.max = v;
                            out.hasMax = true;
                        }
                    }
                    ++i;
                }
            }
            continue;
        }
        if (current != nullptr) {
            if (!current->empty()) *current += ' ';
            *current += t;
        }
    }
    flushVar();
    if (out.defaultValue == "<empty>") out.defaultValue.clear();
    return !out.name.empty() && !out.type.empty();
}

UciScore scoreForWhite(const UciScore& s, bool whiteToMove) {
    UciScore r = s;
    if (!whiteToMove) {
        r.value = -s.value;
        r.lowerBound = s.upperBound;
        r.upperBound = s.lowerBound;
    }
    return r;
}

}  // namespace chessassist
