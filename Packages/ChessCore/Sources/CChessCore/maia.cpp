// Maia / lc0 classical network support. The encoding, batch-norm folding, SE unit and
// policy mapping follow Leela Chess Zero v0.32.1 (GPLv3): src/neural/encoder.cc,
// src/neural/network_legacy.cc, src/neural/backends/blas/{network_blas,se_unit}.cc.
#include "maia.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <unordered_map>

#include "lc0_policy_tables.h"

namespace chessassist {

namespace {

// ---------------------------------------------------------------- file reading

bool inflateAll(const std::vector<uint8_t>& in, std::vector<uint8_t>& out, std::string& error) {
    if (in.size() < 2 || in[0] != 0x1f || in[1] != 0x8b) {
        out = in;  // not gzip: assume raw protobuf
        return true;
    }
    z_stream zs;
    std::memset(&zs, 0, sizeof zs);
    if (inflateInit2(&zs, 15 + 32) != Z_OK) {
        error = "zlib init failed";
        return false;
    }
    zs.next_in = const_cast<Bytef*>(in.data());
    zs.avail_in = static_cast<uInt>(in.size());
    out.clear();
    uint8_t chunk[65536];
    int rc = Z_OK;
    while (rc != Z_STREAM_END) {
        zs.next_out = chunk;
        zs.avail_out = sizeof chunk;
        rc = inflate(&zs, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END) {
            inflateEnd(&zs);
            error = "gzip data is corrupt";
            return false;
        }
        out.insert(out.end(), chunk, chunk + (sizeof chunk - zs.avail_out));
        if (out.size() > (256u << 20)) {
            inflateEnd(&zs);
            error = "network file is larger than 256 MB";
            return false;
        }
    }
    inflateEnd(&zs);
    return true;
}

// Minimal protobuf wire-format reader.
struct Field {
    int number = 0;
    int wireType = 0;
    uint64_t varint = 0;
    const uint8_t* data = nullptr;
    size_t size = 0;
};

class ProtoReader {
public:
    ProtoReader(const uint8_t* data, size_t size) : p_(data), end_(data + size) {}

    bool next(Field& f) {
        if (p_ >= end_) return false;
        uint64_t key;
        if (!readVarint(key)) return fail();
        f.number = static_cast<int>(key >> 3);
        f.wireType = static_cast<int>(key & 7);
        switch (f.wireType) {
            case 0:
                return readVarint(f.varint) || fail();
            case 1:
                if (end_ - p_ < 8) return fail();
                f.data = p_;
                f.size = 8;
                p_ += 8;
                return true;
            case 2: {
                uint64_t len;
                if (!readVarint(len) || len > static_cast<uint64_t>(end_ - p_)) return fail();
                f.data = p_;
                f.size = static_cast<size_t>(len);
                p_ += len;
                return true;
            }
            case 5:
                if (end_ - p_ < 4) return fail();
                f.data = p_;
                f.size = 4;
                p_ += 4;
                return true;
            default:
                return fail();
        }
    }

    bool failed() const { return failed_; }

private:
    bool readVarint(uint64_t& v) {
        v = 0;
        for (int shift = 0; shift < 64 && p_ < end_; shift += 7) {
            uint8_t b = *p_++;
            v |= static_cast<uint64_t>(b & 0x7f) << shift;
            if ((b & 0x80) == 0) return true;
        }
        return false;
    }
    bool fail() {
        failed_ = true;
        p_ = end_;
        return false;
    }

    const uint8_t* p_;
    const uint8_t* end_;
    bool failed_ = false;
};

float readFloat(const Field& f) {
    float v;
    std::memcpy(&v, f.data, 4);  // little-endian on all supported targets
    return v;
}

// Weights.Layer: min_val=1, max_val=2, params=3 (LINEAR16).
bool decodeLayer(const Field& layerField, std::vector<float>& out) {
    ProtoReader r(layerField.data, layerField.size);
    Field f;
    float minVal = 0, maxVal = 0;
    const uint8_t* params = nullptr;
    size_t paramBytes = 0;
    while (r.next(f)) {
        if (f.number == 1 && f.wireType == 5) minVal = readFloat(f);
        if (f.number == 2 && f.wireType == 5) maxVal = readFloat(f);
        if (f.number == 3 && f.wireType == 2) {
            params = f.data;
            paramBytes = f.size;
        }
    }
    if (r.failed() || paramBytes % 2 != 0) return false;
    out.resize(paramBytes / 2);
    float range = maxVal - minVal;
    for (size_t i = 0; i < out.size(); ++i) {
        uint16_t raw = static_cast<uint16_t>(params[2 * i] | (params[2 * i + 1] << 8));
        out[i] = raw / static_cast<float>(0xffff) * range + minVal;
    }
    return true;
}

struct RawConvBlock {
    std::vector<float> weights, biases, means, stddivs, gammas, betas;
};

bool decodeConvBlock(const Field& blockField, RawConvBlock& b) {
    ProtoReader r(blockField.data, blockField.size);
    Field f;
    while (r.next(f)) {
        if (f.wireType != 2) continue;
        std::vector<float>* target = nullptr;
        switch (f.number) {
            case 1: target = &b.weights; break;
            case 2: target = &b.biases; break;
            case 3: target = &b.means; break;
            case 4: target = &b.stddivs; break;
            case 5: target = &b.gammas; break;
            case 6: target = &b.betas; break;
            default: break;
        }
        if (target != nullptr && !decodeLayer(f, *target)) return false;
    }
    return !r.failed();
}

// Same folding as lc0 LegacyWeights::ConvBlock (epsilon 1e-5, stddivs hold variances).
bool foldConv(RawConvBlock raw, int kernel, ConvLayer& out, std::string& error, const char* name) {
    if (raw.weights.empty()) {
        error = std::string("missing layer ") + name;
        return false;
    }
    size_t outputs = !raw.means.empty() ? raw.means.size() : raw.biases.size();
    if (outputs == 0 || raw.weights.size() % (outputs * kernel * kernel) != 0) {
        error = std::string("inconsistent shape in ") + name;
        return false;
    }
    if (raw.betas.empty()) {
        raw.betas.assign(raw.means.size(), 0.0f);
        raw.gammas.assign(raw.means.size(), 1.0f);
    }
    if (raw.biases.empty()) raw.biases.assign(outputs, 0.0f);
    if (!raw.means.empty()) {
        if (raw.stddivs.size() != outputs || raw.gammas.size() != outputs || raw.betas.size() != outputs) {
            error = std::string("batch norm size mismatch in ") + name;
            return false;
        }
        size_t inputs = raw.weights.size() / outputs;
        for (size_t o = 0; o < outputs; ++o) {
            float gamma = raw.gammas[o] / std::sqrt(raw.stddivs[o] + 1e-5f);
            float mean = raw.means[o] - raw.biases[o];
            for (size_t c = 0; c < inputs; ++c) raw.weights[o * inputs + c] *= gamma;
            raw.biases[o] = -gamma * mean + raw.betas[o];
        }
    }
    out.outputs = static_cast<int>(outputs);
    out.kernel = kernel;
    out.inputs = static_cast<int>(raw.weights.size() / (outputs * kernel * kernel));
    out.weights = std::move(raw.weights);
    out.biases = std::move(raw.biases);
    return true;
}

bool makeDense(std::vector<float> w, std::vector<float> b, DenseLayer& out, std::string& error, const char* name) {
    if (b.empty() || w.size() % b.size() != 0) {
        error = std::string("inconsistent dense layer ") + name;
        return false;
    }
    out.outputs = static_cast<int>(b.size());
    out.inputs = static_cast<int>(w.size() / b.size());
    out.weights = std::move(w);
    out.biases = std::move(b);
    return true;
}

// ---------------------------------------------------------------- math

void convolve(const ConvLayer& layer, const float* in, float* out) {
    const int k = layer.kernel;
    for (int o = 0; o < layer.outputs; ++o) {
        float acc[64];
        for (int s = 0; s < 64; ++s) acc[s] = layer.biases[o];
        for (int i = 0; i < layer.inputs; ++i) {
            const float* src = in + i * 64;
            const float* w = &layer.weights[(static_cast<size_t>(o) * layer.inputs + i) * k * k];
            if (k == 1) {
                const float wv = w[0];
                for (int s = 0; s < 64; ++s) acc[s] += wv * src[s];
                continue;
            }
            for (int ky = 0; ky < 3; ++ky) {
                const int dy = ky - 1;
                const int y0 = dy < 0 ? 1 : 0, y1 = dy > 0 ? 7 : 8;
                for (int kx = 0; kx < 3; ++kx) {
                    const int dx = kx - 1;
                    const int x0 = dx < 0 ? 1 : 0, x1 = dx > 0 ? 7 : 8;
                    const float wv = w[ky * 3 + kx];
                    if (wv == 0.0f) continue;
                    for (int y = y0; y < y1; ++y) {
                        float* a = acc + y * 8;
                        const float* srow = src + (y + dy) * 8 + dx;
                        for (int x = x0; x < x1; ++x) a[x] += wv * srow[x];
                    }
                }
            }
        }
        std::memcpy(out + o * 64, acc, sizeof acc);
    }
}

void relu(float* v, size_t n) {
    for (size_t i = 0; i < n; ++i) v[i] = v[i] > 0.0f ? v[i] : 0.0f;
}

void dense(const DenseLayer& layer, const float* in, float* out, bool applyRelu) {
    for (int o = 0; o < layer.outputs; ++o) {
        const float* w = &layer.weights[static_cast<size_t>(o) * layer.inputs];
        float acc = layer.biases[o];
        for (int i = 0; i < layer.inputs; ++i) acc += w[i] * in[i];
        out[o] = (applyRelu && acc < 0.0f) ? 0.0f : acc;
    }
}

// ---------------------------------------------------------------- encoding helpers

uint64_t bitAt(int sq) { return 1ULL << sq; }

// En passant marker as lc0 keeps it: after a move it is set only when an enemy pawn
// could capture; a FEN-given square is taken as is.
bool lc0EnPassant(const Position& pos, bool isRoot) {
    if (pos.epSquare < 0) return false;
    if (isRoot) return true;
    // The pushed pawn sits next to the ep square, on the side of the player who moved.
    int pushed = pos.sideToMove == Color::White ? pos.epSquare - 8 : pos.epSquare + 8;
    char capturer = pos.sideToMove == Color::White ? 'P' : 'p';
    int file = pushed % 8;
    if (file > 0 && pos.board[pushed - 1] == capturer) return true;
    if (file < 7 && pos.board[pushed + 1] == capturer) return true;
    return false;
}

struct BoardKey {
    char board[64];
    Color side;
    bool ck, cq, bk, bq;
    bool ep;
    int epFile;
    bool operator==(const BoardKey& o) const {
        return std::memcmp(board, o.board, 64) == 0 && side == o.side && ck == o.ck && cq == o.cq && bk == o.bk &&
               bq == o.bq && ep == o.ep && (!ep || epFile == o.epFile);
    }
};

BoardKey keyFor(const Position& p, bool isRoot) {
    BoardKey k;
    std::memcpy(k.board, p.board, 64);
    k.side = p.sideToMove;
    k.ck = p.castleWhiteKing;
    k.cq = p.castleWhiteQueen;
    k.bk = p.castleBlackKing;
    k.bq = p.castleBlackQueen;
    k.ep = lc0EnPassant(p, isRoot);
    k.epFile = k.ep ? p.epSquare % 8 : -1;
    return k;
}

// lc0 PositionHistory::ComputeLastMoveRepetitions applied to every prefix.
std::vector<int> repetitionsFor(const std::vector<Position>& h) {
    std::vector<int> reps(h.size(), 0);
    std::vector<BoardKey> keys;
    keys.reserve(h.size());
    for (size_t i = 0; i < h.size(); ++i) keys.push_back(keyFor(h[i], i == 0));
    for (size_t n = 1; n <= h.size(); ++n) {
        size_t last = n - 1;
        if (h[last].halfmoveClock < 4) continue;
        for (long idx = static_cast<long>(n) - 5; idx >= 0; idx -= 2) {
            if (keys[idx] == keys[last]) {
                reps[last] = 1 + reps[idx];
                break;
            }
            if (h[idx].halfmoveClock < 2) break;
        }
    }
    return reps;
}

bool isStandardStart(const Position& p) {
    static const Position start = startPosition();
    return std::memcmp(p.board, start.board, 64) == 0 && p.sideToMove == Color::White && p.castleWhiteKing &&
           p.castleWhiteQueen && p.castleBlackKing && p.castleBlackQueen && p.epSquare < 0;
}

const std::unordered_map<std::string, int>& policyIndexByMove() {
    static const std::unordered_map<std::string, int> table = [] {
        std::unordered_map<std::string, int> t;
        for (int i = 0; i < lc0::kPolicySize; ++i) t.emplace(lc0::kMoveStrs[i], i);
        return t;
    }();
    return table;
}

}  // namespace

// ---------------------------------------------------------------- MaiaNetwork

bool MaiaNetwork::loadFile(const std::string& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return load(bytes, error);
}

bool MaiaNetwork::load(const std::vector<uint8_t>& fileBytes, std::string& error) {
    *this = MaiaNetwork();
    std::vector<uint8_t> proto;
    if (!inflateAll(fileBytes, proto, error)) return false;

    ProtoReader net(proto.data(), proto.size());
    Field f;
    Field weights;
    bool haveWeights = false;
    uint64_t encoding = 0, input = 1, output = 1, network = 1, policy = 1, value = 1, activation = 0;
    while (net.next(f)) {
        if (f.number == 4 && f.wireType == 2) {
            ProtoReader fmt(f.data, f.size);
            Field g;
            while (fmt.next(g)) {
                if (g.number == 1 && g.wireType == 0) encoding = g.varint;
                if (g.number == 2 && g.wireType == 2) {
                    ProtoReader nf(g.data, g.size);
                    Field h;
                    while (nf.next(h)) {
                        if (h.wireType != 0) continue;
                        if (h.number == 1) input = h.varint;
                        if (h.number == 2) output = h.varint;
                        if (h.number == 3) network = h.varint;
                        if (h.number == 4) policy = h.varint;
                        if (h.number == 5) value = h.varint;
                        if (h.number == 7) activation = h.varint;
                    }
                }
            }
        }
        if (f.number == 10 && f.wireType == 2) {
            weights = f;
            haveWeights = true;
        }
    }
    if (net.failed() || !haveWeights) {
        error = "not an lc0 network file";
        return false;
    }
    if (encoding != 1) {
        error = "unsupported weight encoding (expected LINEAR16)";
        return false;
    }
    if (input != 1 || (network != 2 && network != 4) || policy != 2 || value != 2 || output != 2 || activation != 0) {
        error = "unsupported network format (expected the Maia layout: classical 112-plane input, SE tower, "
                "convolutional policy, WDL value, ReLU)";
        return false;
    }

    RawConvBlock rawInput, rawPolicy1, rawPolicy, rawValue;
    std::vector<float> ip1w, ip1b, ip2w, ip2b;
    std::vector<Field> residualFields;
    ProtoReader w(weights.data, weights.size);
    while (w.next(f)) {
        if (f.wireType != 2) continue;
        bool ok = true;
        switch (f.number) {
            case 1: ok = decodeConvBlock(f, rawInput); break;
            case 2: residualFields.push_back(f); break;
            case 3: ok = decodeConvBlock(f, rawPolicy); break;
            case 11: ok = decodeConvBlock(f, rawPolicy1); break;
            case 6: ok = decodeConvBlock(f, rawValue); break;
            case 7: ok = decodeLayer(f, ip1w); break;
            case 8: ok = decodeLayer(f, ip1b); break;
            case 9: ok = decodeLayer(f, ip2w); break;
            case 10: ok = decodeLayer(f, ip2b); break;
            default: break;
        }
        if (!ok) {
            error = "corrupt layer in weights";
            return false;
        }
    }
    if (w.failed()) {
        error = "corrupt weights message";
        return false;
    }

    if (!foldConv(rawInput, 3, input_, error, "input")) return false;
    if (input_.inputs != kInputPlanes) {
        error = "input layer does not take 112 planes";
        return false;
    }
    channels_ = input_.outputs;

    for (const Field& rf : residualFields) {
        ResidualBlock block;
        RawConvBlock c1, c2;
        std::vector<float> w1, b1, w2, b2;
        ProtoReader rr(rf.data, rf.size);
        Field g;
        while (rr.next(g)) {
            if (g.wireType != 2) continue;
            if (g.number == 1 && !decodeConvBlock(g, c1)) return (error = "corrupt residual conv1", false);
            if (g.number == 2 && !decodeConvBlock(g, c2)) return (error = "corrupt residual conv2", false);
            if (g.number == 3) {
                block.hasSe = true;
                ProtoReader se(g.data, g.size);
                Field h;
                while (se.next(h)) {
                    if (h.wireType != 2) continue;
                    if (h.number == 1) decodeLayer(h, w1);
                    if (h.number == 2) decodeLayer(h, b1);
                    if (h.number == 3) decodeLayer(h, w2);
                    if (h.number == 4) decodeLayer(h, b2);
                }
            }
        }
        if (!foldConv(c1, 3, block.conv1, error, "residual conv1")) return false;
        if (!foldConv(c2, 3, block.conv2, error, "residual conv2")) return false;
        if (block.hasSe) {
            if (!makeDense(w1, b1, block.se1, error, "se1") || !makeDense(w2, b2, block.se2, error, "se2")) return false;
            if (block.se1.inputs != channels_ || block.se2.outputs != 2 * channels_ ||
                block.se2.inputs != block.se1.outputs) {
                error = "squeeze-excitation shape mismatch";
                return false;
            }
        }
        if (block.conv1.inputs != channels_ || block.conv1.outputs != channels_ || block.conv2.inputs != channels_ ||
            block.conv2.outputs != channels_) {
            error = "residual block shape mismatch";
            return false;
        }
        tower_.push_back(std::move(block));
    }

    if (!foldConv(rawPolicy1, 3, policy1_, error, "policy1")) return false;
    if (!foldConv(rawPolicy, 3, policy2_, error, "policy")) return false;
    if (!foldConv(rawValue, 1, value_, error, "value")) return false;
    if (!makeDense(ip1w, ip1b, value1_, error, "ip1_val") || !makeDense(ip2w, ip2b, value2_, error, "ip2_val"))
        return false;
    if (policy1_.inputs != channels_ || policy2_.inputs != policy1_.outputs ||
        policy2_.outputs < lc0::kConvPolicyPlanes || value_.inputs != channels_ ||
        value1_.inputs != value_.outputs * 64 || value2_.inputs != value1_.outputs || value2_.outputs != 3) {
        error = "head shape mismatch";
        channels_ = 0;
        return false;
    }
    return true;
}

void MaiaNetwork::forward(const float* planes, float* policyLogits, float* wdl) const {
    const size_t c = static_cast<size_t>(channels_);
    std::vector<float> x(c * 64), t1(c * 64), t2(c * 64);
    convolve(input_, planes, x.data());
    relu(x.data(), x.size());

    std::vector<float> pooled(c), se1, se2;
    for (const ResidualBlock& b : tower_) {
        convolve(b.conv1, x.data(), t1.data());
        relu(t1.data(), t1.size());
        convolve(b.conv2, t1.data(), t2.data());  // includes conv2 bias
        if (b.hasSe) {
            for (size_t ch = 0; ch < c; ++ch) {
                float sum = 0.0f;
                for (int s = 0; s < 64; ++s) sum += t2[ch * 64 + s];
                pooled[ch] = sum / 64.0f;
            }
            se1.resize(b.se1.outputs);
            se2.resize(b.se2.outputs);
            dense(b.se1, pooled.data(), se1.data(), true);
            dense(b.se2, se1.data(), se2.data(), false);
            for (size_t ch = 0; ch < c; ++ch) {
                float gamma = 1.0f / (1.0f + std::exp(-se2[ch]));
                float beta = se2[c + ch];
                for (int s = 0; s < 64; ++s) {
                    float v = gamma * t2[ch * 64 + s] + x[ch * 64 + s] + beta;
                    x[ch * 64 + s] = v > 0.0f ? v : 0.0f;
                }
            }
        } else {
            for (size_t i = 0; i < x.size(); ++i) {
                float v = t2[i] + x[i];
                x[i] = v > 0.0f ? v : 0.0f;
            }
        }
    }

    // Policy head.
    std::vector<float> p1(static_cast<size_t>(policy1_.outputs) * 64), p2(static_cast<size_t>(policy2_.outputs) * 64);
    convolve(policy1_, x.data(), p1.data());
    relu(p1.data(), p1.size());
    convolve(policy2_, p1.data(), p2.data());
    for (int i = 0; i < kPolicySize; ++i) policyLogits[i] = 0.0f;
    for (int i = 0; i < lc0::kConvPolicyPlanes * 64; ++i) {
        int j = lc0::kConvPolicyMap[i];
        if (j >= 0) policyLogits[j] = p2[i];
    }

    // Value head.
    std::vector<float> v(static_cast<size_t>(value_.outputs) * 64), h(value1_.outputs);
    convolve(value_, x.data(), v.data());
    relu(v.data(), v.size());
    dense(value1_, v.data(), h.data(), true);
    float logits[3];
    dense(value2_, h.data(), logits, false);
    float m = std::max(logits[0], std::max(logits[1], logits[2]));
    float sum = 0.0f;
    for (int i = 0; i < 3; ++i) sum += (wdl[i] = std::exp(logits[i] - m));
    for (int i = 0; i < 3; ++i) wdl[i] /= sum;
}

// ---------------------------------------------------------------- encoding

void encodeClassicalPlanes(const std::vector<Position>& history, float* planes) {
    std::fill(planes, planes + MaiaNetwork::kInputPlanes * 64, 0.0f);
    if (history.empty()) return;
    const Position& current = history.back();
    const Color us = current.sideToMove;
    const bool black = us == Color::Black;
    auto frame = [&](int sq) { return black ? (sq ^ 56) : sq; };
    auto fill = [&](int plane, float value) { std::fill(planes + plane * 64, planes + plane * 64 + 64, value); };

    const std::vector<int> reps = repetitionsFor(history);
    const int n = static_cast<int>(history.size());
    int idx = n - 1;
    for (int i = 0; i < 8; ++i, --idx) {
        const int use = idx < 0 ? 0 : idx;
        const Position& p = history[use];
        if (idx < 0 && isStandardStart(history[0])) break;  // HistoryFill fen_only
        const int base = i * 13;
        uint64_t masks[12] = {0};
        for (int sq = 0; sq < 64; ++sq) {
            char piece = p.board[sq];
            if (piece == '.') continue;
            bool white = piece >= 'A' && piece <= 'Z';
            bool ours = white == (us == Color::White);
            int kind = 0;
            switch (piece | 0x20) {
                case 'p': kind = 0; break;
                case 'n': kind = 1; break;
                case 'b': kind = 2; break;
                case 'r': kind = 3; break;
                case 'q': kind = 4; break;
                default: kind = 5; break;
            }
            masks[(ours ? 0 : 6) + kind] |= bitAt(frame(sq));
        }
        if (idx < 0 && lc0EnPassant(p, use == 0)) {
            // Filled copy of a FEN position with an en passant square: put the pawn that
            // just double-pushed back on its starting square, as lc0 does.
            bool pusherWhite = p.sideToMove == Color::Black;
            int pushed = pusherWhite ? p.epSquare + 8 : p.epSquare - 8;
            int origin = pusherWhite ? p.epSquare - 8 : p.epSquare + 8;
            int plane = (pusherWhite == (us == Color::White)) ? 0 : 6;
            masks[plane] &= ~bitAt(frame(pushed));
            masks[plane] |= bitAt(frame(origin));
        }
        for (int k = 0; k < 12; ++k) {
            for (int s = 0; s < 64; ++s) {
                if (masks[k] & bitAt(s)) planes[(base + k) * 64 + s] = 1.0f;
            }
        }
        if (reps[use] >= 1) fill(base + 12, 1.0f);
    }

    const int aux = 104;
    bool weQ = black ? current.castleBlackQueen : current.castleWhiteQueen;
    bool weK = black ? current.castleBlackKing : current.castleWhiteKing;
    bool theyQ = black ? current.castleWhiteQueen : current.castleBlackQueen;
    bool theyK = black ? current.castleWhiteKing : current.castleBlackKing;
    if (weQ) fill(aux + 0, 1.0f);
    if (weK) fill(aux + 1, 1.0f);
    if (theyQ) fill(aux + 2, 1.0f);
    if (theyK) fill(aux + 3, 1.0f);
    if (black) fill(aux + 4, 1.0f);
    fill(aux + 5, static_cast<float>(current.halfmoveClock));
    fill(aux + 7, 1.0f);
}

int policyIndexForMove(const Position& pos, const Move& move) {
    const bool black = pos.sideToMove == Color::Black;
    auto frame = [&](int sq) { return black ? (sq ^ 56) : sq; };
    int from = frame(move.from);
    int to = frame(move.to);
    if (move.isCastle) {
        // lc0 encodes castling as the king moving onto its own rook.
        to = (move.to % 8 == 6) ? 7 : 0;
        from = 4;
    }
    std::string key = squareName(from) + squareName(to);
    if (move.promotion == 'q' || move.promotion == 'r' || move.promotion == 'b') key += move.promotion;
    const auto& table = policyIndexByMove();
    auto it = table.find(key);
    return it == table.end() ? -1 : it->second;
}

bool evaluatePolicy(const MaiaNetwork& net, const std::vector<Position>& history, PolicyResult& out,
                    std::string& error) {
    out = PolicyResult();
    if (!net.loaded()) {
        error = "network not loaded";
        return false;
    }
    if (history.empty()) {
        error = "no position";
        return false;
    }
    const Position& pos = history.back();
    std::vector<Move> legal = legalMoves(pos);
    if (legal.empty()) {
        error = "no legal moves in this position";
        return false;
    }
    std::vector<float> planes(MaiaNetwork::kInputPlanes * 64);
    encodeClassicalPlanes(history, planes.data());
    std::vector<float> logits(MaiaNetwork::kPolicySize);
    net.forward(planes.data(), logits.data(), out.wdl);

    float maxLogit = -1e30f;
    for (const Move& m : legal) {
        int index = policyIndexForMove(pos, m);
        if (index < 0) {
            error = "move without a policy index: " + moveToUci(m);
            return false;
        }
        PolicyMove pm;
        pm.move = m;
        pm.uci = moveToUci(m);
        pm.logit = logits[index];
        maxLogit = std::max(maxLogit, pm.logit);
        out.moves.push_back(pm);
    }
    double sum = 0.0;
    for (PolicyMove& pm : out.moves) sum += std::exp(static_cast<double>(pm.logit - maxLogit));
    for (PolicyMove& pm : out.moves) {
        pm.probability = static_cast<float>(std::exp(static_cast<double>(pm.logit - maxLogit)) / sum);
    }
    std::stable_sort(out.moves.begin(), out.moves.end(),
                     [](const PolicyMove& a, const PolicyMove& b) { return a.probability > b.probability; });
    return true;
}

}  // namespace chessassist
