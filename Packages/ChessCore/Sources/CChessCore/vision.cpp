#include "vision.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace chessassist {
namespace vision {

namespace {

bool solveLinear(std::array<std::array<double, 9>, 8>& m, std::array<double, 8>& x) {
    for (int col = 0; col < 8; ++col) {
        int pivot = col;
        for (int r = col + 1; r < 8; ++r)
            if (std::fabs(m[r][col]) > std::fabs(m[pivot][col])) pivot = r;
        if (std::fabs(m[pivot][col]) < 1e-12) return false;
        std::swap(m[col], m[pivot]);
        for (int r = 0; r < 8; ++r) {
            if (r == col) continue;
            double f = m[r][col] / m[col][col];
            for (int c = col; c < 9; ++c) m[r][c] -= f * m[col][c];
        }
    }
    for (int i = 0; i < 8; ++i) x[i] = m[i][8] / m[i][i];
    return true;
}

double bilinear(const GrayImage& img, double x, double y, bool& inside) {
    if (x < 0 || y < 0 || x > img.width - 1 || y > img.height - 1) {
        inside = false;
        x = std::max(0.0, std::min(x, img.width - 1.0));
        y = std::max(0.0, std::min(y, img.height - 1.0));
    }
    int x0 = static_cast<int>(x), y0 = static_cast<int>(y);
    int x1 = std::min(x0 + 1, img.width - 1), y1 = std::min(y0 + 1, img.height - 1);
    double fx = x - x0, fy = y - y0;
    double a = img.at(x0, y0) * (1 - fx) + img.at(x1, y0) * fx;
    double b = img.at(x0, y1) * (1 - fx) + img.at(x1, y1) * fx;
    return a * (1 - fy) + b * fy;
}

double boxMean(const GrayImage& img, int x0, int y0, int x1, int y1) {
    x0 = std::max(0, x0);
    y0 = std::max(0, y0);
    x1 = std::min(img.width, x1);
    y1 = std::min(img.height, y1);
    if (x1 <= x0 || y1 <= y0) return 0;
    double sum = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) sum += img.at(x, y);
    return sum / ((x1 - x0) * (y1 - y0));
}

double cross(Point o, Point a, Point b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }

}  // namespace

bool homographyFromPoints(const Quad& from, const Quad& to, Homography& h) {
    std::array<std::array<double, 9>, 8> m{};
    for (int i = 0; i < 4; ++i) {
        double x = from[i].x, y = from[i].y, u = to[i].x, v = to[i].y;
        m[2 * i] = {x, y, 1, 0, 0, 0, -x * u, -y * u, u};
        m[2 * i + 1] = {0, 0, 0, x, y, 1, -x * v, -y * v, v};
    }
    std::array<double, 8> sol{};
    if (!solveLinear(m, sol)) return false;
    for (int i = 0; i < 8; ++i) h[i] = sol[i];
    h[8] = 1.0;
    return true;
}

Point applyHomography(const Homography& h, Point p) {
    double w = h[6] * p.x + h[7] * p.y + h[8];
    if (std::fabs(w) < 1e-12) w = 1e-12;
    return Point{(h[0] * p.x + h[1] * p.y + h[2]) / w, (h[3] * p.x + h[4] * p.y + h[5]) / w};
}

bool invertHomography(const Homography& h, Homography& r) {
    double a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7], i = h[8];
    double det = a * (e * i - f * hh) - b * (d * i - f * g) + c * (d * hh - e * g);
    if (std::fabs(det) < 1e-12) return false;
    r = {(e * i - f * hh) / det, (c * hh - b * i) / det, (b * f - c * e) / det,
         (f * g - d * i) / det,  (a * i - c * g) / det,  (c * d - a * f) / det,
         (d * hh - e * g) / det, (b * g - a * hh) / det, (a * e - b * d) / det};
    return true;
}

bool isPlausibleBoardQuad(const Quad& q, int w, int hgt) {
    double margin = 0.05 * std::max(w, hgt);
    for (const Point& p : q)
        if (p.x < -margin || p.y < -margin || p.x > w + margin || p.y > hgt + margin || !std::isfinite(p.x) ||
            !std::isfinite(p.y))
            return false;
    // Convex with consistent winding.
    double sign = 0;
    for (int i = 0; i < 4; ++i) {
        double c = cross(q[i], q[(i + 1) % 4], q[(i + 2) % 4]);
        if (std::fabs(c) < 1e-6) return false;
        if (sign == 0) sign = c;
        else if ((c > 0) != (sign > 0)) return false;
    }
    double area = 0;
    for (int i = 0; i < 4; ++i) area += q[i].x * q[(i + 1) % 4].y - q[(i + 1) % 4].x * q[i].y;
    area = std::fabs(area) / 2;
    if (area < 0.02 * w * hgt) return false;
    // No side shorter than a quarter of the longest one (rejects degenerate slivers).
    double shortest = 1e18, longest = 0;
    for (int i = 0; i < 4; ++i) {
        double len = std::hypot(q[(i + 1) % 4].x - q[i].x, q[(i + 1) % 4].y - q[i].y);
        shortest = std::min(shortest, len);
        longest = std::max(longest, len);
    }
    return shortest * 4 >= longest;
}

bool warpBoard(const GrayImage& image, const Quad& corners, int size, GrayImage& out) {
    if (!image.valid() || size < 16) return false;
    Quad canonical = {Point{0, 0}, Point{static_cast<double>(size), 0}, Point{static_cast<double>(size),
                      static_cast<double>(size)}, Point{0, static_cast<double>(size)}};
    Homography h;
    if (!homographyFromPoints(canonical, corners, h)) return false;
    out = GrayImage(size, size);
    long outside = 0;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            Point p = applyHomography(h, Point{x + 0.5, y + 0.5});
            bool inside = true;
            double v = bilinear(image, p.x - 0.5, p.y - 0.5, inside);
            if (!inside) ++outside;
            out.at(x, y) = static_cast<uint8_t>(std::lround(std::max(0.0, std::min(255.0, v))));
        }
    }
    return outside < static_cast<long>(size) * size / 10;
}

std::array<SquareDescriptor, 64> describeSquares(const GrayImage& img, double margin) {
    std::array<SquareDescriptor, 64> result{};
    double s = img.width / 8.0;
    for (int row = 0; row < 8; ++row) {
        for (int col = 0; col < 8; ++col) {
            SquareDescriptor& d = result[squareAt(row, col)];
            double x0 = col * s + margin * s, y0 = row * s + margin * s;
            double span = s * (1 - 2 * margin);
            double sum = 0, sumSq = 0;
            for (int j = 0; j < 8; ++j) {
                for (int i = 0; i < 8; ++i) {
                    int bx0 = static_cast<int>(x0 + span * i / 8), bx1 = static_cast<int>(x0 + span * (i + 1) / 8);
                    int by0 = static_cast<int>(y0 + span * j / 8), by1 = static_cast<int>(y0 + span * (j + 1) / 8);
                    if (bx1 <= bx0) bx1 = bx0 + 1;
                    if (by1 <= by0) by1 = by0 + 1;
                    double v = boxMean(img, bx0, by0, bx1, by1);
                    d.patch[j * 8 + i] = static_cast<float>(v);
                    sum += v;
                    sumSq += v * v;
                }
            }
            d.mean = static_cast<float>(sum / 64);
            d.stddev = static_cast<float>(std::sqrt(std::max(0.0, sumSq / 64 - (sum / 64) * (sum / 64))));
        }
    }
    return result;
}

std::array<float, 64> changeScores(const std::array<SquareDescriptor, 64>& ref,
                                   const std::array<SquareDescriptor, 64>& cur) {
    // Robust global gain/offset: fit, drop the 25 % worst squares, fit again.
    std::array<bool, 64> use;
    use.fill(true);
    double gain = 1, offset = 0;
    for (int pass = 0; pass < 2; ++pass) {
        double sx = 0, sy = 0, sxx = 0, sxy = 0, n = 0;
        for (int sq = 0; sq < 64; ++sq) {
            if (!use[sq]) continue;
            for (int k = 0; k < 64; ++k) {
                double x = ref[sq].patch[k], y = cur[sq].patch[k];
                sx += x; sy += y; sxx += x * x; sxy += x * y; n += 1;
            }
        }
        double denom = n * sxx - sx * sx;
        if (n > 0 && std::fabs(denom) > 1e-9) {
            gain = (n * sxy - sx * sy) / denom;
            offset = (sy - gain * sx) / n;
        }
        if (gain < 0.3 || gain > 3.0) { gain = 1; offset = 0; }
        if (pass == 0) {
            std::array<std::pair<double, int>, 64> residual;
            for (int sq = 0; sq < 64; ++sq) {
                double r = 0;
                for (int k = 0; k < 64; ++k) r += std::fabs(cur[sq].patch[k] - (gain * ref[sq].patch[k] + offset));
                residual[sq] = {r, sq};
            }
            std::sort(residual.begin(), residual.end());
            for (int i = 48; i < 64; ++i) use[residual[i].second] = false;
        }
    }
    std::array<float, 64> scores{};
    for (int sq = 0; sq < 64; ++sq) {
        double r = 0;
        for (int k = 0; k < 64; ++k) r += std::fabs(cur[sq].patch[k] - (gain * ref[sq].patch[k] + offset));
        r /= 64;
        scores[sq] = static_cast<float>(std::min(1.0, r / 25.0));  // 25 grey levels = 1.0 (uncalibrated on real boards)
    }
    return scores;
}

double meanAbsoluteDifference(const GrayImage& a, const GrayImage& b) {
    if (a.width != b.width || a.height != b.height || !a.valid()) return 255.0;
    double sum = 0;
    for (size_t i = 0; i < a.pixels.size(); ++i) sum += std::abs(static_cast<int>(a.pixels[i]) - b.pixels[i]);
    return sum / a.pixels.size();
}

double gridAlignment(const GrayImage& img) {
    if (!img.valid() || img.width < 32) return 0;
    double s = img.width / 8.0;
    auto colEnergy = [&](double xc) {
        int x = static_cast<int>(std::lround(xc));
        double best = 0;
        for (int dx = -1; dx <= 1; ++dx) {
            int xx = std::max(1, std::min(img.width - 1, x + dx));
            double e = 0;
            for (int y = 0; y < img.height; ++y) e += std::abs(img.at(xx, y) - img.at(xx - 1, y));
            best = std::max(best, e);
        }
        return best;
    };
    auto rowEnergy = [&](double yc) {
        int y = static_cast<int>(std::lround(yc));
        double best = 0;
        for (int dy = -1; dy <= 1; ++dy) {
            int yy = std::max(1, std::min(img.height - 1, y + dy));
            double e = 0;
            for (int x = 0; x < img.width; ++x) e += std::abs(img.at(x, yy) - img.at(x, yy - 1));
            best = std::max(best, e);
        }
        return best;
    };
    double on = 0, off = 0;
    for (int k = 1; k < 8; ++k) {
        on += colEnergy(k * s) + rowEnergy(k * s);
        off += colEnergy(k * s - s / 2) + rowEnergy(k * s - s / 2);
    }
    return on / (off + 1.0);
}

// ---------------------------------------------------------------- digital boards

namespace {

struct Segment {
    int pos;    // x for vertical segments, y for horizontal ones
    int start;  // along the segment
    int end;
};

// Long straight edges where neighbouring pixels differ by more than `threshold`,
// allowing gaps of up to `maxGap` pixels.
std::vector<Segment> edgeSegments(const GrayImage& img, bool vertical, int minLength, int threshold, int maxGap) {
    std::vector<Segment> out;
    int lines = vertical ? img.width - 1 : img.height - 1;
    int length = vertical ? img.height : img.width;
    for (int p = 0; p < lines; ++p) {
        int runStart = -1, lastEdge = -1;
        for (int t = 0; t <= length; ++t) {
            bool edge = false;
            if (t < length) {
                int a = vertical ? img.at(p, t) : img.at(t, p);
                int b = vertical ? img.at(p + 1, t) : img.at(t, p + 1);
                edge = std::abs(a - b) > threshold;
            }
            if (edge) {
                if (runStart < 0) runStart = t;
                lastEdge = t;
            } else if (runStart >= 0 && t - lastEdge > maxGap) {
                if (lastEdge - runStart + 1 >= minLength) out.push_back(Segment{p + 1, runStart, lastEdge + 1});
                runStart = -1;
            }
        }
    }
    return out;
}

double checkerContrast(const GrayImage& img, int x0, int y0, int size) {
    if (x0 < 0 || y0 < 0 || x0 + size > img.width || y0 + size > img.height || size < 16) return 0;
    double s = size / 8.0;
    double lightSum = 0, darkSum = 0, lightSq = 0, darkSq = 0;
    int n = 0;
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            // Sample near the four corners of each square, where pieces rarely reach.
            double v = 0;
            int inset = std::max(1, static_cast<int>(s * 0.08)), box = std::max(1, static_cast<int>(s * 0.1));
            int sx = x0 + static_cast<int>(c * s), sy = y0 + static_cast<int>(r * s), se = static_cast<int>(s);
            v += boxMean(img, sx + inset, sy + inset, sx + inset + box, sy + inset + box);
            v += boxMean(img, sx + se - inset - box, sy + inset, sx + se - inset, sy + inset + box);
            v += boxMean(img, sx + inset, sy + se - inset - box, sx + inset + box, sy + se - inset);
            v += boxMean(img, sx + se - inset - box, sy + se - inset - box, sx + se - inset, sy + se - inset);
            v /= 4;
            if ((r + c) % 2 == 0) { lightSum += v; lightSq += v * v; }
            else { darkSum += v; darkSq += v * v; }
            ++n;
        }
    }
    double lm = lightSum / 32, dm = darkSum / 32;
    double lv = std::sqrt(std::max(0.0, lightSq / 32 - lm * lm)), dv = std::sqrt(std::max(0.0, darkSq / 32 - dm * dm));
    double contrast = std::fabs(lm - dm);
    // Penalise inconsistent squares (UI clutter, wrong grid).
    return contrast / (1.0 + 0.5 * (lv + dv));
}

}  // namespace

BoardLocation locateDigitalBoard(const GrayImage& img, int minBoardSize) {
    BoardLocation best;
    if (!img.valid()) return best;
    std::vector<Segment> verticals = edgeSegments(img, true, minBoardSize * 3 / 4, 12, 4);
    if (verticals.empty()) return best;
    std::map<int, std::vector<const Segment*>> byX;
    for (const Segment& s : verticals) byX[s.pos].push_back(&s);

    auto hasSegment = [&](int x, int y0, int y1, int tol) {
        for (int dx = -2; dx <= 2; ++dx) {
            auto it = byX.find(x + dx);
            if (it == byX.end()) continue;
            for (const Segment* s : it->second)
                if (std::abs(s->start - y0) <= tol && std::abs(s->end - y1) <= tol) return true;
        }
        return false;
    };

    for (const Segment& ref : verticals) {
        int height = ref.end - ref.start;
        double sq = height / 8.0;
        if (sq * 8 < minBoardSize) continue;
        int tol = std::max(3, static_cast<int>(sq / 4));
        // Find the run of equally spaced lines through this segment.
        int left = 0, right = 0;
        while (left < 8 && hasSegment(static_cast<int>(std::lround(ref.pos - (left + 1) * sq)), ref.start, ref.end, tol)) ++left;
        while (right < 8 && hasSegment(static_cast<int>(std::lround(ref.pos + (right + 1) * sq)), ref.start, ref.end, tol)) ++right;
        int lines = left + right + 1;
        if (lines < 7) continue;
        int first = static_cast<int>(std::lround(ref.pos - left * sq));
        // 7 internal lines (+ up to 2 borders): try the possible left edges.
        for (int shift = -1; shift <= 1; ++shift) {
            int x0 = static_cast<int>(std::lround(first + shift * sq));
            int size = static_cast<int>(std::lround(sq * 8));
            double c = checkerContrast(img, x0, ref.start, size);
            if (c > best.contrast) {
                best.found = true;
                best.x = x0;
                best.y = ref.start;
                best.size = size;
                best.contrast = c;
            }
        }
    }
    if (best.contrast < 10.0) best.found = false;
    return best;
}

Quad quadFromLocation(const BoardLocation& l) {
    double x0 = l.x, y0 = l.y, x1 = l.x + l.size, y1 = l.y + l.size;
    return Quad{Point{x0, y0}, Point{x1, y0}, Point{x1, y1}, Point{x0, y1}};
}

TemplateClassifier::Patch TemplateClassifier::extract(const GrayImage& img, int row, int col) {
    Patch p{};
    double s = img.width / 8.0;
    double inset = s * 0.06;
    double x0 = col * s + inset, y0 = row * s + inset, span = s - 2 * inset;
    for (int j = 0; j < kPatch; ++j) {
        for (int i = 0; i < kPatch; ++i) {
            int bx0 = static_cast<int>(x0 + span * i / kPatch), bx1 = static_cast<int>(x0 + span * (i + 1) / kPatch);
            int by0 = static_cast<int>(y0 + span * j / kPatch), by1 = static_cast<int>(y0 + span * (j + 1) / kPatch);
            if (bx1 <= bx0) bx1 = bx0 + 1;
            if (by1 <= by0) by1 = by0 + 1;
            p[j * kPatch + i] = static_cast<float>(boxMean(img, bx0, by0, bx1, by1));
        }
    }
    return p;
}

bool TemplateClassifier::calibrate(const GrayImage& img, const std::string& placement, std::string& error) {
    templates_.clear();
    calibrated_ = false;
    if (!img.valid() || img.width != img.height || img.width < 64) {
        error = "calibration image must be a rectified square board of at least 64 px";
        return false;
    }
    if (placement.size() != 64) {
        error = "placement must have 64 squares";
        return false;
    }
    std::map<std::pair<char, bool>, std::pair<Patch, int>> sums;
    for (int row = 0; row < 8; ++row) {
        for (int col = 0; col < 8; ++col) {
            int sq = squareAt(row, col);
            bool light = (sq % 8 + sq / 8) % 2 == 1;
            Patch p = extract(img, row, col);
            auto& entry = sums[{placement[sq], light}];
            for (int k = 0; k < kPatch * kPatch; ++k) entry.first[k] += p[k];
            entry.second++;
        }
    }
    auto emptyLight = sums.find({'.', true});
    auto emptyDark = sums.find({'.', false});
    if (emptyLight == sums.end() || emptyDark == sums.end()) {
        error = "calibration position needs empty light and dark squares";
        return false;
    }
    std::map<std::pair<char, bool>, Patch> averaged;
    for (auto& e : sums) {
        Patch p;
        for (int k = 0; k < kPatch * kPatch; ++k) p[k] = e.second.first[k] / e.second.second;
        averaged[e.first] = p;
    }
    for (char label : std::string(".PNBRQKpnbrqk")) {
        for (bool light : {true, false}) {
            auto it = averaged.find({label, light});
            if (it != averaged.end()) {
                templates_.push_back(Template{label, light, it->second, false});
                continue;
            }
            auto other = averaged.find({label, !light});
            if (other == averaged.end()) continue;  // piece absent from calibration
            // Move the piece's pixels onto the other square colour. The piece mask is every
            // pixel that differs from the empty square (low threshold, so a white fill on a
            // light square still counts), closed by one pixel so thin anti-aliased outlines
            // have no gaps, plus everything those pixels enclose.
            const Patch& srcBg = averaged[{'.', !light}];
            const Patch& dstBg = averaged[{'.', light}];
            std::array<bool, kPatch * kPatch> raw{}, edge{}, outside{};
            for (int k = 0; k < kPatch * kPatch; ++k) raw[k] = std::fabs(other->second[k] - srcBg[k]) > 8.0f;
            for (int y = 0; y < kPatch; ++y)
                for (int x = 0; x < kPatch; ++x) {
                    bool any = false;
                    for (int dy = -1; dy <= 1 && !any; ++dy)
                        for (int dx = -1; dx <= 1 && !any; ++dx) {
                            int xx = x + dx, yy = y + dy;
                            any = xx >= 0 && yy >= 0 && xx < kPatch && yy < kPatch && raw[yy * kPatch + xx];
                        }
                    edge[y * kPatch + x] = any;
                }
            std::vector<int> stack;
            for (int k = 0; k < kPatch; ++k)
                for (int idx : {k, (kPatch - 1) * kPatch + k, k * kPatch, k * kPatch + kPatch - 1})
                    if (!edge[idx] && !outside[idx]) {
                        outside[idx] = true;
                        stack.push_back(idx);
                    }
            while (!stack.empty()) {
                int idx = stack.back();
                stack.pop_back();
                int x = idx % kPatch, y = idx / kPatch;
                const int nx[4] = {x - 1, x + 1, x, x}, ny[4] = {y, y, y - 1, y + 1};
                for (int d = 0; d < 4; ++d) {
                    if (nx[d] < 0 || ny[d] < 0 || nx[d] >= kPatch || ny[d] >= kPatch) continue;
                    int n = ny[d] * kPatch + nx[d];
                    if (!edge[n] && !outside[n]) {
                        outside[n] = true;
                        stack.push_back(n);
                    }
                }
            }
            Patch synth;
            // Pixels in the dilated ring that were background take the new background.
            for (int k = 0; k < kPatch * kPatch; ++k) synth[k] = (outside[k] || (edge[k] && !raw[k])) ? dstBg[k] : other->second[k];
            templates_.push_back(Template{label, light, synth, true});
        }
    }
    calibrated_ = true;
    return true;
}

void TemplateClassifier::learn(const GrayImage& img, const std::string& placement) {
    if (!calibrated_ || placement.size() != 64 || !img.valid()) return;
    for (int row = 0; row < 8; ++row) {
        for (int col = 0; col < 8; ++col) {
            int sq = squareAt(row, col);
            char label = placement[sq];
            bool light = (sq % 8 + sq / 8) % 2 == 1;
            for (Template& t : templates_) {
                if (t.label != label || t.lightSquare != light) continue;
                Patch p = extract(img, row, col);
                // A synthesised template is replaced by the first real observation, then
                // real observations are averaged with a slow running mean.
                float w = t.synthesised ? 1.0f : 0.1f;
                for (int k = 0; k < kPatch * kPatch; ++k) t.patch[k] = (1 - w) * t.patch[k] + w * p[k];
                t.synthesised = false;
            }
        }
    }
}

TemplateClassifier::Result TemplateClassifier::classify(const GrayImage& img) const {
    Result r;
    r.labels.fill('?');
    r.confidence.fill(0.0f);
    if (!calibrated_ || !img.valid()) return r;
    for (int row = 0; row < 8; ++row) {
        for (int col = 0; col < 8; ++col) {
            int sq = squareAt(row, col);
            bool light = (sq % 8 + sq / 8) % 2 == 1;
            Patch p = extract(img, row, col);
            double best = 1e18, second = 1e18;
            char bestLabel = '?';
            std::map<char, double> perLabel;
            for (const Template& t : templates_) {
                if (t.lightSquare != light) continue;
                double d = 0;
                for (int k = 0; k < kPatch * kPatch; ++k) d += std::fabs(p[k] - t.patch[k]);
                d /= kPatch * kPatch;
                auto it = perLabel.find(t.label);
                if (it == perLabel.end() || d < it->second) perLabel[t.label] = d;
            }
            for (auto& e : perLabel) {
                if (e.second < best) {
                    second = best;
                    best = e.second;
                    bestLabel = e.first;
                } else if (e.second < second) {
                    second = e.second;
                }
            }
            r.labels[sq] = bestLabel;
            r.confidence[sq] = second >= 1e17 ? 0.0f : static_cast<float>(std::min(1.0, (second - best) / (second + 1.0)));
        }
    }
    return r;
}

bool TemplateClassifier::whiteAtBottom(const GrayImage& img) {
    auto foreground = [&](int row) {
        double s = img.width / 8.0, sum = 0;
        int n = 0;
        for (int col = 0; col < 8; ++col) {
            int x0 = static_cast<int>(col * s), y0 = static_cast<int>(row * s), se = static_cast<int>(s);
            int b = std::max(1, se / 10);
            double bg = (boxMean(img, x0, y0, x0 + b, y0 + b) + boxMean(img, x0 + se - b, y0, x0 + se, y0 + b)) / 2;
            for (int y = y0 + se / 5; y < y0 + se * 4 / 5; ++y)
                for (int x = x0 + se / 5; x < x0 + se * 4 / 5; ++x)
                    if (std::fabs(img.at(x, y) - bg) > 25) {
                        sum += img.at(x, y);
                        ++n;
                    }
        }
        return n > 0 ? sum / n : 0.0;
    };
    double top = (foreground(0) + foreground(1)) / 2, bottom = (foreground(6) + foreground(7)) / 2;
    return bottom >= top;
}

std::string placementFromFen(const std::string& fen) {
    std::string placement(64, '.');
    int rank = 7, file = 0;
    for (char c : fen) {
        if (c == ' ') break;
        if (c == '/') {
            --rank;
            file = 0;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
        } else if (rank >= 0 && file < 8) {
            placement[rank * 8 + file] = c;
            ++file;
        }
    }
    return placement;
}

}  // namespace vision
}  // namespace chessassist
