// Vision and live-synchronisation tests on synthetic images.
// Digital boards: flat two-colour boards with procedurally drawn piece shapes inside a
// cluttered "screenshot". Physical boards: a textured board with shaded round pieces,
// projected into a camera frame with perspective, a lighting gradient and noise.
// These tests check the algorithms; they say nothing about accuracy on real photos.
#include <cmath>
#include <cstring>
#include <random>

#include "game.h"
#include "live.h"
#include "test_util.h"
#include "vision.h"

using namespace chessassist;
using namespace chessassist::vision;

namespace {

std::mt19937 g_rng(12345);

void fillRect(GrayImage& img, int x0, int y0, int x1, int y1, uint8_t v) {
    for (int y = std::max(0, y0); y < std::min(img.height, y1); ++y)
        for (int x = std::max(0, x0); x < std::min(img.width, x1); ++x) img.at(x, y) = v;
}

// Draws a piece shape centred in the cell (cx, cy) of size s. Each kind has its own silhouette.
void drawPiece(GrayImage& img, int cx, int cy, int s, char piece) {
    bool white = piece >= 'A' && piece <= 'Z';
    uint8_t fill = white ? 245 : 40, edge = white ? 30 : 200;
    char kind = static_cast<char>(piece | 0x20);
    auto inside = [&](double u, double v) {  // u, v in -1..1
        switch (kind) {
            case 'p': return u * u + (v - 0.2) * (v - 0.2) < 0.18;
            case 'n': return (u > -0.5 && u < 0.5 && v > -0.1 && v < 0.7) || (u > -0.5 && u < 0.1 && v > -0.7 && v <= -0.1);
            case 'b': return std::fabs(u) < 0.6 - 0.6 * (v + 0.7) / 1.4 + 0.15 && v > -0.75 && v < 0.7;
            case 'r': return (std::fabs(u) < 0.5 && v > -0.4 && v < 0.7) || (std::fabs(u) < 0.6 && v > -0.75 && v < -0.4 && std::fmod(u + 0.6, 0.4) < 0.25);
            case 'q': return u * u + v * v < 0.45 && (std::atan2(v, u) + 3.2 > 0 && std::fmod(std::atan2(v, u) + 3.2, 0.8) < 0.5 || u * u + v * v < 0.2);
            case 'k': return (std::fabs(u) < 0.15 && std::fabs(v) < 0.75) || (std::fabs(v + 0.35) < 0.13 && std::fabs(u) < 0.5) || (std::fabs(u) < 0.55 && v > 0.2 && v < 0.7);
            default: return false;
        }
    };
    for (int y = cy - s / 2; y < cy + s / 2; ++y) {
        for (int x = cx - s / 2; x < cx + s / 2; ++x) {
            double u = (x - cx + 0.5) / (s * 0.42), v = (y - cy + 0.5) / (s * 0.42);
            if (!inside(u, v)) continue;
            bool border = !inside(u + 0.09, v) || !inside(u - 0.09, v) || !inside(u, v + 0.09) || !inside(u, v - 0.09);
            if (x >= 0 && y >= 0 && x < img.width && y < img.height) img.at(x, y) = border ? edge : fill;
        }
    }
}

// Digital board with White at the bottom (or top when flipped).
void drawDigitalBoard(GrayImage& img, int x0, int y0, int sq, const std::string& placement, uint8_t light, uint8_t dark,
                      bool flipped = false, bool coordinates = true) {
    for (int row = 0; row < 8; ++row) {
        for (int col = 0; col < 8; ++col) {
            int square = flipped ? (row * 8 + (7 - col)) : squareAt(row, col);
            bool isLight = (square % 8 + square / 8) % 2 == 1;
            int px = x0 + col * sq, py = y0 + row * sq;
            fillRect(img, px, py, px + sq, py + sq, isLight ? light : dark);
            if (coordinates && (col == 0 || row == 7)) fillRect(img, px + 2, py + 2, px + 6, py + 8, isLight ? dark : light);
            if (placement[square] != '.') drawPiece(img, px + sq / 2, py + sq / 2, sq, placement[square]);
        }
    }
}

GrayImage screenshot(const std::string& placement, uint8_t light, uint8_t dark, int boardX, int boardY, int sq,
                     bool flipped = false) {
    GrayImage img(600, 1000);
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x) img.at(x, y) = static_cast<uint8_t>(30 + y / 40);
    fillRect(img, 0, 0, 600, 90, 60);  // header bar
    std::uniform_int_distribution<int> pos(0, 560), val(80, 220);
    for (int i = 0; i < 40; ++i) {  // "text" and buttons outside the board
        int x = pos(g_rng), y = 100 + (i % 2 ? 0 : 700) + pos(g_rng) / 6;
        fillRect(img, x, y, x + 8 + i % 30, y + 10, static_cast<uint8_t>(val(g_rng)));
    }
    fillRect(img, 20, 870, 580, 930, 90);
    drawDigitalBoard(img, boardX, boardY, sq, placement, light, dark, flipped);
    std::normal_distribution<double> noise(0, 3);
    for (auto& p : img.pixels) p = static_cast<uint8_t>(std::max(0.0, std::min(255.0, p + noise(g_rng))));
    return img;
}

std::string placementOf(const Game& g) { return std::string(g.position().board, 64); }

// ------------------------------------------------------------- physical board rendering

const int kBoardPx = 480;

GrayImage renderTopDown(const std::string& placement, double brightness = 1.0) {
    GrayImage img(kBoardPx, kBoardPx);
    int s = kBoardPx / 8;
    std::mt19937 tex(99);  // same texture every frame
    std::normal_distribution<double> grain(0, 6);
    for (int y = 0; y < kBoardPx; ++y) {
        for (int x = 0; x < kBoardPx; ++x) {
            int row = y / s, col = x / s, sq = squareAt(row, col);
            bool light = (sq % 8 + sq / 8) % 2 == 1;
            double base = light ? 200 : 110;
            base += 8 * std::sin(x * 0.07 + row) + grain(tex);  // wood grain
            img.at(x, y) = static_cast<uint8_t>(std::max(0.0, std::min(255.0, base)));
        }
    }
    for (int sq = 0; sq < 64; ++sq) {
        char p = placement[sq];
        if (p == '.') continue;
        bool white = p >= 'A' && p <= 'Z';
        int row = 7 - sq / 8, col = sq % 8;
        int cx = col * s + s / 2, cy = row * s + s / 2;
        double radius = s * ((p | 0x20) == 'p' ? 0.28 : 0.36);
        for (int y = cy - s / 2; y < cy + s / 2; ++y) {
            for (int x = cx - s / 2; x < cx + s / 2; ++x) {
                double d = std::hypot(x - cx, y - cy);
                if (d > radius) continue;
                double shade = 1.0 - 0.35 * d / radius;
                img.at(x, y) = static_cast<uint8_t>((white ? 235 : 55) * shade);
            }
        }
    }
    if (brightness != 1.0)
        for (auto& px : img.pixels) px = static_cast<uint8_t>(std::max(0.0, std::min(255.0, px * brightness + 8)));
    return img;
}

const Quad kCameraCorners = {Point{150, 80}, Point{510, 95}, Point{600, 440}, Point{50, 420}};

// Projects the top-down board into a 640x480 camera frame; optional dark "hand" blob.
GrayImage camera(const GrayImage& topDown, unsigned seed, bool hand = false, double shiftX = 0) {
    GrayImage frame(640, 480);
    Quad board = {Point{0, 0}, Point{double(kBoardPx), 0}, Point{double(kBoardPx), double(kBoardPx)}, Point{0, double(kBoardPx)}};
    Quad corners = kCameraCorners;
    for (auto& c : corners) c.x += shiftX;
    Homography toBoard;
    homographyFromPoints(corners, board, toBoard);
    std::mt19937 rng(seed);
    std::normal_distribution<double> noise(0, 2.5);
    for (int y = 0; y < frame.height; ++y) {
        for (int x = 0; x < frame.width; ++x) {
            Point p = applyHomography(toBoard, Point{x + 0.5, y + 0.5});
            double v = 70;  // table
            if (p.x >= 0 && p.y >= 0 && p.x < kBoardPx && p.y < kBoardPx) v = topDown.at(int(p.x), int(p.y));
            v *= 0.85 + 0.3 * x / 640.0;  // lighting gradient
            v += noise(rng);
            if (hand && std::hypot(x - 330, y - 260) < 90) v = 90 + 20 * std::sin(x * 0.2);
            frame.at(x, y) = static_cast<uint8_t>(std::max(0.0, std::min(255.0, v)));
        }
    }
    return frame;
}

}  // namespace

static void testGeometry() {
    Quad from = {Point{0, 0}, Point{100, 0}, Point{100, 100}, Point{0, 100}};
    Homography h, inv;
    CHECK(homographyFromPoints(from, kCameraCorners, h));
    for (int i = 0; i < 4; ++i) {
        Point p = applyHomography(h, from[i]);
        CHECK_NEAR(p.x, kCameraCorners[i].x, 1e-6);
        CHECK_NEAR(p.y, kCameraCorners[i].y, 1e-6);
    }
    CHECK(invertHomography(h, inv));
    Point back = applyHomography(inv, applyHomography(h, Point{37, 61}));
    CHECK_NEAR(back.x, 37, 1e-6);
    CHECK_NEAR(back.y, 61, 1e-6);
    Quad degenerate = {Point{0, 0}, Point{1, 1}, Point{2, 2}, Point{3, 3}};
    CHECK(!homographyFromPoints(from, degenerate, h));
    CHECK(isPlausibleBoardQuad(kCameraCorners, 640, 480));
    CHECK(!isPlausibleBoardQuad(degenerate, 640, 480));
    Quad bowtie = {Point{100, 100}, Point{400, 400}, Point{400, 100}, Point{100, 400}};
    CHECK(!isPlausibleBoardQuad(bowtie, 640, 480));
    Quad tiny = {Point{10, 10}, Point{20, 10}, Point{20, 20}, Point{10, 20}};
    CHECK(!isPlausibleBoardQuad(tiny, 640, 480));
    CHECK_EQ_STR(placementFromFen(kStartFen).substr(0, 8), "RNBQKBNR");
}

static void testDigitalBoards() {
    Game start;
    std::string startPlacement = placementOf(start);
    struct Theme { uint8_t light, dark; int x, y, sq; };
    const Theme themes[] = {{238, 118, 37, 211, 64}, {222, 140, 12, 300, 72}, {180, 90, 100, 150, 50}};
    Game mid;
    std::string e;
    for (const char* m : {"e2e4", "c7c5", "g1f3", "d7d6", "d2d4", "c5d4", "f3d4", "g8f6", "b1c3", "a7a6", "c1e3", "e7e5", "d4b3", "c8e6", "f2f3", "f8e7", "d1d2", "e8g8", "e1c1", "b8d7"})
        CHECK(mid.playUci(m, e));
    for (const Theme& t : themes) {
        GrayImage shot = screenshot(startPlacement, t.light, t.dark, t.x, t.y, t.sq);
        BoardLocation loc = locateDigitalBoard(shot, 200);
        CHECK(loc.found);
        CHECK(std::abs(loc.x - t.x) <= 2 && std::abs(loc.y - t.y) <= 2 && std::abs(loc.size - 8 * t.sq) <= 3);
        if (!loc.found || std::abs(loc.x - t.x) > 2) {
            std::printf("   theme %d: found %d at %d,%d size %d (expected %d,%d size %d)\n", t.light, loc.found, loc.x,
                        loc.y, loc.size, t.x, t.y, 8 * t.sq);
            continue;
        }
        GrayImage rect;
        CHECK(warpBoard(shot, quadFromLocation(loc), 256, rect));
        CHECK(TemplateClassifier::whiteAtBottom(rect));
        TemplateClassifier tc;
        CHECK(tc.calibrate(rect, startPlacement, e));

        // Classify a middlegame position with the same theme (pieces moved, castled, captures).
        GrayImage shot2 = screenshot(placementOf(mid), t.light, t.dark, t.x, t.y, t.sq);
        GrayImage rect2;
        CHECK(warpBoard(shot2, quadFromLocation(loc), 256, rect2));
        TemplateClassifier::Result r = tc.classify(rect2);
        int wrong = 0;
        float minConfidence = 1;
        for (int sq = 0; sq < 64; ++sq) {
            if (r.labels[sq] != mid.position().board[sq]) {
                ++wrong;
                std::printf("   square %d: got %c expected %c (confidence %.2f)\n", sq, r.labels[sq], mid.position().board[sq], r.confidence[sq]);
            }
            minConfidence = std::min(minConfidence, r.confidence[sq]);
        }
        CHECK(wrong == 0);
        if (wrong) std::printf("   theme %d: %d squares wrong\n", t.light, wrong);
        std::printf("   theme %d/%d: board at %d,%d size %d; 64/%d squares correct, min confidence %.2f\n", t.light,
                    t.dark, loc.x, loc.y, loc.size, 64 - wrong, minConfidence);
    }
    // Flipped board: Black at the bottom.
    GrayImage flipped = screenshot(startPlacement, 238, 118, 37, 211, 64, true);
    BoardLocation loc = locateDigitalBoard(flipped, 200);
    GrayImage rect;
    CHECK(loc.found && warpBoard(flipped, quadFromLocation(loc), 256, rect));
    CHECK(!TemplateClassifier::whiteAtBottom(rect));
    // No board in a plain picture.
    GrayImage blank(400, 400, 128);
    CHECK(!locateDigitalBoard(blank, 100).found);
}

static void testDigitalSync() {
    Game start;
    GrayImage shot = screenshot(placementOf(start), 238, 118, 37, 211, 64);
    BoardLocation loc = locateDigitalBoard(shot, 200);
    GrayImage rect;
    warpBoard(shot, quadFromLocation(loc), 256, rect);
    TemplateClassifier tc;
    std::string e;
    tc.calibrate(rect, placementOf(start), e);

    LiveSynchronizer sync(start);
    auto observe = [&](const Game& g) {
        GrayImage s = screenshot(placementOf(g), 238, 118, 37, 211, 64);
        GrayImage r;
        warpBoard(s, quadFromLocation(loc), 256, r);
        TemplateClassifier::Result c = tc.classify(r);
        FrameObservation f;
        f.stable = true;
        f.hasLabels = true;
        f.labels = c.labels;
        f.confidence = c.confidence;
        return f;
    };
    auto feed = [&](const FrameObservation& f, int frames) {
        SyncEvent last;
        for (int i = 0; i < frames; ++i) {
            SyncEvent ev = sync.process(f);
            if (ev.type != SyncEventType::WaitingForStability && ev.type != SyncEventType::None) last = ev;
        }
        return last;
    };
    Game target;
    target.playUci("e2e4", e);
    SyncEvent ev = feed(observe(target), 3);
    CHECK(ev.type == SyncEventType::MoveApplied && ev.uci == "e2e4");
    CHECK(sync.game().plyCount() == 1 && sync.generation() == 1);
    // Two moves seen at once (a missed frame) are accepted when the path is unique.
    target.playUci("e7e5", e);
    target.playUci("g1f3", e);
    ev = feed(observe(target), 3);
    CHECK(ev.type == SyncEventType::MoveApplied && sync.game().plyCount() == 3);
    // Takeback.
    Game back;
    back.playUci("e2e4", e);
    back.playUci("e7e5", e);
    ev = feed(observe(back), 3);
    CHECK(ev.type == SyncEventType::TakebackApplied && sync.game().plyCount() == 2);
    // A frame that matches nothing is not applied.
    Game odd;
    odd.setup("4k3/8/8/8/8/8/8/4K3 w - - 0 1", e);
    ev = feed(observe(odd), 30);
    CHECK(ev.type == SyncEventType::UnexplainedChange);
    CHECK(sync.game().plyCount() == 2);
}

static void testPhysicalBoard() {
    Game game;
    std::string e;
    // Corners as a user would place them, a little off the true ones.
    Quad corners = kCameraCorners;
    corners[0].x += 2; corners[1].y -= 2; corners[2].x -= 1; corners[3].y += 2;

    auto rectify = [&](const GrayImage& frame) {
        GrayImage r;
        warpBoard(frame, corners, 256, r);
        return r;
    };
    GrayImage refFrame = camera(renderTopDown(placementOf(game)), 1);
    GrayImage refRect = rectify(refFrame);
    double baseAlignment = gridAlignment(refRect);
    std::array<SquareDescriptor, 64> reference = describeSquares(refRect);
    std::array<SquareDescriptor, 64> previousReference = reference;

    LiveSynchronizer sync(game);
    GrayImage lastRect = refRect;
    unsigned seed = 2;

    // Builds an observation the way the app's frame processor does.
    auto observe = [&](const GrayImage& frame) {
        GrayImage r = rectify(frame);
        FrameObservation f;
        f.stable = meanAbsoluteDifference(r, lastRect) < 4.0;
        f.aligned = gridAlignment(r) > 0.6 * baseAlignment;
        auto d = describeSquares(r);
        f.hasChangeScores = true;
        f.change = changeScores(reference, d);
        int changed = 0;
        for (float c : f.change) changed += c > 0.3f;
        f.obstructed = changed > 6;
        if (sync.game().plyCount() > 0) {
            f.hasPreviousChange = true;
            f.changeVsPrevious = changeScores(previousReference, d);
        }
        lastRect = r;
        return std::make_pair(f, r);
    };
    auto playOnBoard = [&](const std::string& placement, int frames, double brightness = 1.0) {
        SyncEvent last;
        for (int i = 0; i < frames; ++i) {
            auto obs = observe(camera(renderTopDown(placement, brightness), seed++));
            SyncEvent ev = sync.process(obs.first);
            if (ev.type != SyncEventType::WaitingForStability && ev.type != SyncEventType::None) last = ev;
            if (sync.needsNewReference()) {
                previousReference = reference;
                reference = describeSquares(obs.second);
                sync.referenceTaken();
            }
        }
        return last;
    };
    auto target = [&](std::initializer_list<const char*> moves) {
        Game g = sync.game();
        for (const char* m : moves) g.playUci(m, e);
        return placementOf(g);
    };

    // Nothing happens on a static board.
    CHECK(playOnBoard(placementOf(game), 5).type == SyncEventType::None);
    // A hand over the board: obstructed, no move.
    for (int i = 0; i < 4; ++i) {
        auto obs = observe(camera(renderTopDown(placementOf(game)), seed++, true));
        SyncEvent ev = sync.process(obs.first);
        CHECK(ev.type == SyncEventType::Obstructed || ev.type == SyncEventType::WaitingForStability);
    }
    CHECK(sync.game().plyCount() == 0);
    // Normal moves, a capture, castling and en passant.
    const char* sequence[] = {"e2e4", "d7d5", "e4d5", "g8f6", "g1f3", "f6d5", "f1e2", "c7c5", "e1g1", "c5c4", "b2b4"};
    for (const char* m : sequence) {
        playOnBoard(target({m}), 1);  // the move appears (frame differs: unstable)
        SyncEvent ev = playOnBoard(target({m}), 4);
        CHECK(ev.type == SyncEventType::MoveApplied);
        CHECK_EQ_STR(ev.uci, m);
    }
    SyncEvent ep;
    playOnBoard(target({"c4b3"}), 1);
    ep = playOnBoard(target({"c4b3"}), 4);
    CHECK(ep.type == SyncEventType::MoveApplied && ep.uci == "c4b3");  // en passant (3 squares)
    // Lighting change only: no move.
    CHECK(playOnBoard(placementOf(sync.game()), 6, 0.85).type == SyncEventType::None);
    // Takeback of the en passant capture.
    std::string before = std::string(sync.game().positions()[sync.game().plyCount() - 1].board, 64);
    playOnBoard(before, 1);
    SyncEvent tb = playOnBoard(before, 4);
    CHECK(tb.type == SyncEventType::TakebackApplied);
    CHECK(sync.game().plyCount() == 11);
    // Camera moved: misaligned.
    auto shifted = observe(camera(renderTopDown(placementOf(sync.game())), seed++, false, 25));
    CHECK(!shifted.first.aligned);
    CHECK(sync.process(shifted.first).type == SyncEventType::MisalignedBoard);
    std::printf("   physical: %d plies tracked, grid alignment %.2f\n", sync.game().plyCount(), baseAlignment);
}

static void testChangeScoreMoves() {
    // Direct tests of move inference from change maps.
    auto run = [](const char* fen, std::initializer_list<int> squares, SyncEventType expect, const char* uci) {
        Game g;
        std::string e;
        g.setup(fen, e);
        LiveSynchronizer sync(g);
        FrameObservation f;
        f.stable = true;
        f.hasChangeScores = true;
        f.change.fill(0.02f);
        for (int sq : squares) f.change[sq] = 0.8f;
        SyncEvent ev;
        for (int i = 0; i < 3; ++i) ev = sync.process(f);
        CHECK(ev.type == expect);
        if (uci) CHECK_EQ_STR(ev.uci, uci);
    };
    // Castling queenside: e1, c1, a1, d1.
    run("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", {4, 2, 0, 3}, SyncEventType::MoveApplied, "e1c1");
    // Promotion: square pair only -> default queen, flagged.
    run("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1", {49, 57}, SyncEventType::PromotionAssumed, "b7b8q");
    // Rook could go to d1 from a1 or h1? With both squares changing it's unique.
    run("4k3/8/8/8/8/8/8/R3K2R w - - 0 1", {0, 3}, SyncEventType::MoveApplied, "a1d1");
    // One square only: unexplained (piece knocked or adjusted) - not reported immediately.
    run("4k3/8/8/8/8/8/8/R3K2R w - - 0 1", {20}, SyncEventType::WaitingForStability, nullptr);
}

static void testTemplateLearning() {
    Game start;
    std::string startPlacement = placementOf(start);
    GrayImage shot = screenshot(startPlacement, 238, 118, 37, 211, 64);
    BoardLocation loc = locateDigitalBoard(shot, 200);
    GrayImage rect;
    CHECK(loc.found && warpBoard(shot, quadFromLocation(loc), 256, rect));
    TemplateClassifier tc;
    std::string e;
    CHECK(tc.calibrate(rect, startPlacement, e));
    auto rectified = [&](const std::string& placement) {
        GrayImage s = screenshot(placement, 238, 118, 37, 211, 64);
        GrayImage r;
        warpBoard(s, quadFromLocation(loc), 256, r);
        return r;
    };
    // The white queen starts on a light square, so its dark-square template is synthesised.
    std::string onD2 = startPlacement;
    onD2[3] = '.';
    onD2[11] = 'Q';  // d2, dark
    std::string onB4 = startPlacement;
    onB4[3] = '.';
    onB4[11] = '.';
    onB4[25] = 'Q';  // b4, dark
    GrayImage d2 = rectified(onD2), b4 = rectified(onB4);
    TemplateClassifier::Result before = tc.classify(b4);
    // Invalid placements are ignored.
    tc.learn(d2, "too short");
    TemplateClassifier::Result unchanged = tc.classify(b4);
    CHECK(unchanged.confidence == before.confidence && unchanged.labels == before.labels);
    // A confirmed board replaces the synthesised template with the observed one.
    tc.learn(d2, onD2);
    TemplateClassifier::Result after = tc.classify(b4);
    int wrong = 0;
    for (int sq = 0; sq < 64; ++sq) wrong += after.labels[sq] != onB4[sq];
    CHECK(wrong == 0);
    CHECK(after.labels[25] == 'Q');
    CHECK(after.confidence[25] >= before.confidence[25]);
    std::printf("   learning: queen on dark square confidence %.2f -> %.2f, %d squares wrong after\n",
                before.confidence[25], after.confidence[25], wrong);
}

int main() {
    testGeometry();
    testChangeScoreMoves();
    testDigitalBoards();
    testDigitalSync();
    testTemplateLearning();
    testPhysicalBoard();
    return finishTests();
}
