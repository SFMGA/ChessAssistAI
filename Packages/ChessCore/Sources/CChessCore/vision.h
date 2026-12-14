// Board vision core: geometry, warping, change detection and digital-board recognition.
// Pure C++ on 8-bit grayscale buffers so it runs on any frame source (camera Y plane,
// ReplayKit sample buffers, imported images) and can be tested without a device.
//
// Coordinates: image x to the right, y down. Board corners are given in the order
// a8, h8, h1, a1 for the chosen orientation (top-left, top-right, bottom-right,
// bottom-left when White is at the bottom of the picture).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace chessassist {
namespace vision {

struct GrayImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;  // row-major, width * height

    GrayImage() = default;
    GrayImage(int w, int h, uint8_t fill = 0) : width(w), height(h), pixels(static_cast<size_t>(w) * h, fill) {}
    uint8_t at(int x, int y) const { return pixels[static_cast<size_t>(y) * width + x]; }
    uint8_t& at(int x, int y) { return pixels[static_cast<size_t>(y) * width + x]; }
    bool valid() const { return width > 0 && height > 0 && pixels.size() == static_cast<size_t>(width) * height; }
};

struct Point {
    double x = 0, y = 0;
};

using Quad = std::array<Point, 4>;  // a8, h8, h1, a1
using Homography = std::array<double, 9>;

// Homography mapping the four `from` points onto the four `to` points. False when degenerate.
bool homographyFromPoints(const Quad& from, const Quad& to, Homography& h);
Point applyHomography(const Homography& h, Point p);
bool invertHomography(const Homography& h, Homography& inverse);
bool isPlausibleBoardQuad(const Quad& q, int imageWidth, int imageHeight);

// Rectified top-down board of size x size pixels; row 0 is rank 8, column 0 is file a.
bool warpBoard(const GrayImage& image, const Quad& corners, int size, GrayImage& out);

// Square index (0 = a1 ... 63 = h8) shown at row r (0 = top) and column c of a rectified board.
inline int squareAt(int row, int col) { return (7 - row) * 8 + col; }

struct SquareDescriptor {
    std::array<float, 64> patch{};  // 8x8 normalised samples of the square's central area
    float mean = 0;
    float stddev = 0;
};

// Descriptors for all 64 squares of a rectified board (index = square).
std::array<SquareDescriptor, 64> describeSquares(const GrayImage& rectified, double margin = 0.18);

// Per-square change between two rectified boards, 0 (same) .. 1 (very different), after
// compensating a global brightness/contrast change (lighting drift, auto exposure).
std::array<float, 64> changeScores(const std::array<SquareDescriptor, 64>& reference,
                                   const std::array<SquareDescriptor, 64>& current);

// Mean absolute pixel difference between two images of the same size (0..255).
double meanAbsoluteDifference(const GrayImage& a, const GrayImage& b);

// How well the rectified image lines up with an 8x8 grid: ratio of gradient energy on the
// expected square borders to the energy between them. Drops when the camera moved.
double gridAlignment(const GrayImage& rectified);

// ---------------------------------------------------------------- digital boards

struct BoardLocation {
    bool found = false;
    int x = 0, y = 0, size = 0;  // axis-aligned square region in the image
    double contrast = 0;         // light/dark square contrast that confirmed the grid
};

// Finds an axis-aligned 8x8 checkerboard (screenshots, screen recordings).
BoardLocation locateDigitalBoard(const GrayImage& image, int minBoardSize = 64);
Quad quadFromLocation(const BoardLocation& loc);

// 13 labels: '.' empty, PNBRQK white, pnbrqk black.
class TemplateClassifier {
public:
    // Learns appearance from a rectified board showing a known placement (64 chars, index
    // = square). Pieces missing on one square colour are synthesised from the other colour.
    bool calibrate(const GrayImage& rectified, const std::string& placement, std::string& error);
    bool calibrated() const { return calibrated_; }

    struct Result {
        std::array<char, 64> labels{};
        std::array<float, 64> confidence{};  // 0..1, margin between best and second-best label
    };
    Result classify(const GrayImage& rectified) const;

    // Refines templates from a board whose placement is confirmed (e.g. after a move was
    // accepted by the synchroniser). Synthesised templates are replaced by real ones.
    void learn(const GrayImage& rectified, const std::string& placement);

    // True when White's pieces were at the bottom of the calibration image.
    static bool whiteAtBottom(const GrayImage& rectifiedStartPosition);

private:
    static constexpr int kPatch = 24;
    using Patch = std::array<float, kPatch * kPatch>;
    static Patch extract(const GrayImage& rectified, int row, int col);
    struct Template {
        char label;
        bool lightSquare;
        Patch patch;
        bool synthesised;
    };
    std::vector<Template> templates_;
    bool calibrated_ = false;
};

// Placement string (64 chars, index = square) for a position given as FEN placement.
std::string placementFromFen(const std::string& fen);

}  // namespace vision
}  // namespace chessassist
