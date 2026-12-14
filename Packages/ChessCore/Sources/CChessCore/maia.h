// Maia (lc0-format) neural network: loading, input encoding, inference, policy decoding.
// Supports exactly the format the published Maia 1100-1900 weights use:
// LINEAR16 weights, INPUT_CLASSICAL_112_PLANE, SE residual tower, convolutional
// policy head, WDL value head, ReLU. Anything else is rejected with an error.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "position.h"

namespace chessassist {

struct ConvLayer {
    int inputs = 0;
    int outputs = 0;
    int kernel = 0;              // 1 or 3
    std::vector<float> weights;  // [outputs][inputs][kernel][kernel], batch norm folded in
    std::vector<float> biases;   // [outputs]
};

struct DenseLayer {
    int inputs = 0;
    int outputs = 0;
    std::vector<float> weights;  // [outputs][inputs]
    std::vector<float> biases;   // [outputs]
};

struct ResidualBlock {
    ConvLayer conv1;
    ConvLayer conv2;
    bool hasSe = false;
    DenseLayer se1;  // channels -> se channels, ReLU
    DenseLayer se2;  // se channels -> 2 * channels (gamma, beta)
};

class MaiaNetwork {
public:
    static constexpr int kInputPlanes = 112;
    static constexpr int kPolicySize = 1858;

    // Accepts the .pb.gz file contents (gzip or raw protobuf).
    bool load(const std::vector<uint8_t>& fileBytes, std::string& error);
    bool loadFile(const std::string& path, std::string& error);

    bool loaded() const { return channels_ > 0; }
    int channels() const { return channels_; }
    int blocks() const { return static_cast<int>(tower_.size()); }

    // planes: 112 * 64 floats. policy: 1858 raw logits. wdl: win/draw/loss for the side to move.
    void forward(const float* planes, float* policyLogits, float* wdl) const;

private:
    int channels_ = 0;
    ConvLayer input_;
    std::vector<ResidualBlock> tower_;
    ConvLayer policy1_;
    ConvLayer policy2_;
    ConvLayer value_;
    DenseLayer value1_;
    DenseLayer value2_;
};

// lc0 INPUT_CLASSICAL_112_PLANE encoding of the last position in `history`
// (history[0] is the game's start position). Matches lc0's default
// HistoryFill=fen_only behaviour. planes must hold 112 * 64 floats.
void encodeClassicalPlanes(const std::vector<Position>& history, float* planes);

// Policy index (0..1857) for a legal move in pos, or -1.
int policyIndexForMove(const Position& pos, const Move& move);

struct PolicyMove {
    Move move;
    std::string uci;
    float logit = 0.0f;
    float probability = 0.0f;  // softmax over legal moves at temperature 1
};

struct PolicyResult {
    std::vector<PolicyMove> moves;  // sorted by probability, highest first
    float wdl[3] = {0, 0, 0};
};

// Runs steps 1-7 of the human-move pipeline: validate, generate legal moves, encode,
// infer, mask illegal moves, normalise. Fails on a position with no legal moves.
bool evaluatePolicy(const MaiaNetwork& net, const std::vector<Position>& history, PolicyResult& out,
                    std::string& error);

}  // namespace chessassist
