// Digital board recognition on PGM files, for the evaluation script.
// Usage: recognize_cli [--learn] <calibration.pgm> <image.pgm[:placement64]> ...
// With --learn, after each image is classified the classifier learns from the given
// placement (as the live synchroniser does once a move is confirmed).
// The calibration image shows the standard start position with White at the bottom.
// Prints per image: "<path> found <0|1> x y size ms placement64 minConfidence".
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "position.h"
#include "vision.h"

using namespace chessassist;
using namespace chessassist::vision;

static bool readPgm(const std::string& path, GrayImage& out) {
    std::ifstream f(path, std::ios::binary);
    std::string magic;
    int w, h, maxv;
    if (!(f >> magic >> w >> h >> maxv) || magic != "P5" || maxv != 255) return false;
    f.get();
    out = GrayImage(w, h);
    f.read(reinterpret_cast<char*>(out.pixels.data()), static_cast<std::streamsize>(out.pixels.size()));
    return static_cast<bool>(f);
}

static bool rectify(const GrayImage& img, BoardLocation& loc, GrayImage& rect) {
    loc = locateDigitalBoard(img, 120);
    return loc.found && warpBoard(img, quadFromLocation(loc), 256, rect);
}

int main(int argc, char** argv) {
    int first = 1;
    bool learn = argc > 1 && std::string(argv[1]) == "--learn";
    if (learn) first = 2;
    if (argc < first + 2) return 2;
    GrayImage calib, rect;
    BoardLocation loc;
    if (!readPgm(argv[first], calib) || !rectify(calib, loc, rect)) {
        std::printf("calibration failed\n");
        return 1;
    }
    TemplateClassifier tc;
    std::string error;
    if (!tc.calibrate(rect, std::string(startPosition().board, 64), error)) {
        std::printf("calibration failed: %s\n", error.c_str());
        return 1;
    }
    for (int i = first + 1; i < argc; ++i) {
        std::string arg = argv[i], path = arg, truth;
        size_t colon = arg.rfind(':');
        if (colon != std::string::npos && arg.size() - colon - 1 == 64) {
            path = arg.substr(0, colon);
            truth = arg.substr(colon + 1);
        }
        GrayImage img;
        if (!readPgm(path, img)) {
            std::printf("%s unreadable\n", path.c_str());
            continue;
        }
        auto t0 = std::chrono::steady_clock::now();
        GrayImage r;
        bool found = rectify(img, loc, r);
        std::string placement(64, '?');
        float minConf = 0;
        if (found) {
            TemplateClassifier::Result res = tc.classify(r);
            minConf = 1;
            for (int sq = 0; sq < 64; ++sq) {
                placement[sq] = res.labels[sq];
                if (res.confidence[sq] < minConf) minConf = res.confidence[sq];
            }
        }
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%s found %d %d %d %d %.2f %s %.3f\n", path.c_str(), found ? 1 : 0, loc.x, loc.y, loc.size, ms, placement.c_str(), minConf);
        if (learn && found && truth.size() == 64) tc.learn(r, truth);
    }
    return 0;
}
