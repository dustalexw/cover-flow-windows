#include "AlbumScene.h"
#include <QtConcurrent>
#include <cstring>
#include <limits>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <unordered_set>
#include <vector>

namespace AlbumScene {
namespace {
template <typename T> T clampv(T v, T lo, T hi) { return std::min(std::max(v, lo), hi); }

// ScenePixels: RGBA8, row-major, opaque.
struct Pixels {
    int width = 0, height = 0;
    std::vector<uint8_t> bytes;
    Pixels() = default;
    Pixels(int w, int h) : width(w), height(h), bytes(size_t(w) * h * 4, 0) {
        for (size_t i = 3; i < bytes.size(); i += 4) bytes[i] = 255;
    }
    static Pixels from(const QImage &image, int w, int h) {
        Pixels p(w, h);
        QImage scaled = image.convertToFormat(QImage::Format_RGBA8888)
                            .scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_RGBA8888);
        for (int y = 0; y < h; ++y) std::memcpy(p.bytes.data() + size_t(y) * w * 4, scaled.constScanLine(y), size_t(w) * 4);
        for (size_t i = 3; i < p.bytes.size(); i += 4) p.bytes[i] = 255;
        return p;
    }
    QImage image() const {
        QImage out(width, height, QImage::Format_RGBA8888);
        for (int y = 0; y < height; ++y) std::memcpy(out.scanLine(y), bytes.data() + size_t(y) * width * 4, size_t(width) * 4);
        return out;
    }
};

// SceneField: the cover's broad colours carried past its edges, blurred more the farther
// they go (a mip pyramid sampled trilinearly), so edges never streak.
Pixels extendField(const Pixels &low, int width, int height, int anchorX, int anchorY) {
    constexpr int MaxLevel = 6;
    const int sw = low.width, sh = low.height;
    struct Level { int w, h; std::vector<float> data; };
    std::vector<Level> levels;
    Level base{width, height, std::vector<float>(size_t(width) * height * 3)};
    for (int y = 0; y < height; ++y) {
        const int sy = clampv(y - anchorY, 0, sh - 1);
        for (int x = 0; x < width; ++x) {
            const size_t si = (size_t(sy) * sw + clampv(x - anchorX, 0, sw - 1)) * 4, oi = (size_t(y) * width + x) * 3;
            for (int c = 0; c < 3; ++c) base.data[oi + c] = float(low.bytes[si + c]);
        }
    }
    levels.push_back(std::move(base));
    while (int(levels.size()) <= MaxLevel) {
        const Level &prev = levels.back();
        const int pw = prev.w, ph = prev.h;
        if (pw <= 1 && ph <= 1) break;
        const int w = std::max(1, (pw + 1) / 2), h = std::max(1, (ph + 1) / 2);
        Level next{w, h, std::vector<float>(size_t(w) * h * 3)};
        for (int y = 0; y < h; ++y) {
            const int y0 = std::min(ph - 1, y * 2), y1 = std::min(ph - 1, y * 2 + 1);
            for (int x = 0; x < w; ++x) {
                const int x0 = std::min(pw - 1, x * 2), x1 = std::min(pw - 1, x * 2 + 1);
                for (int c = 0; c < 3; ++c)
                    next.data[(size_t(y) * w + x) * 3 + c] = (prev.data[(size_t(y0) * pw + x0) * 3 + c] + prev.data[(size_t(y0) * pw + x1) * 3 + c]
                        + prev.data[(size_t(y1) * pw + x0) * 3 + c] + prev.data[(size_t(y1) * pw + x1) * 3 + c]) * 0.25f;
            }
        }
        levels.push_back(std::move(next));
    }
    auto sample = [&](int k, int x, int y, float out[3]) {
        const Level &l = levels[size_t(k)];
        const double u = clampv((x + 0.5) * l.w / width - 0.5, 0.0, double(l.w - 1));
        const double v = clampv((y + 0.5) * l.h / height - 0.5, 0.0, double(l.h - 1));
        const int x0 = int(u), y0 = int(v), x1 = std::min(l.w - 1, x0 + 1), y1 = std::min(l.h - 1, y0 + 1);
        const float fx = float(u - x0), fy = float(v - y0);
        for (int c = 0; c < 3; ++c) {
            auto at = [&](int px, int py) { return l.data[(size_t(py) * l.w + px) * 3 + c]; };
            const float top = at(x0, y0) * (1 - fx) + at(x1, y0) * fx;
            const float bottom = at(x0, y1) * (1 - fx) + at(x1, y1) * fx;
            out[c] = top * (1 - fy) + bottom * fy;
        }
    };
    const double topLevel = double(levels.size() - 1);
    Pixels field(width, height);
    std::vector<int> rows(height);
    std::iota(rows.begin(), rows.end(), 0);
    QtConcurrent::blockingMap(rows, [&](int y) {
        for (int x = 0; x < width; ++x) {
            const int dx = std::max({anchorX - x, x - (anchorX + sw - 1), 0});
            const int dy = std::max({anchorY - y, y - (anchorY + sh - 1), 0});
            const double distance = std::sqrt(double(dx * dx + dy * dy));
            const double level = clampv(std::log2(std::max(1.0, distance * 0.35)), 0.0, topLevel);
            const int k = int(level);
            const float t = float(level - k);
            float color[3], upper[3];
            sample(k, x, y, color);
            if (t > 0 && k + 1 < int(levels.size())) {
                sample(k + 1, x, y, upper);
                for (int c = 0; c < 3; ++c) color[c] = color[c] * (1 - t) + upper[c] * t;
            }
            const size_t oi = (size_t(y) * width + x) * 4;
            for (int c = 0; c < 3; ++c) field.bytes[oi + c] = uint8_t(clampv(std::round(color[c]), 0.f, 255.f));
            field.bytes[oi + 3] = 255;
        }
    });
    return field;
}

// SceneQuilting: a low-error path through each overlap instead of averaging patches.
std::vector<int> minimumCut(std::vector<double> costs, int length, int depth) {
    std::vector<int> parents(costs.size(), 0);
    for (int row = 1; row < length; ++row)
        for (int column = 0; column < depth; ++column) {
            const int previous = (row - 1) * depth;
            int best = column;
            for (int c = std::max(0, column - 1); c <= std::min(depth - 1, column + 1); ++c)
                if (costs[size_t(previous + c)] < costs[size_t(previous + best)]) best = c;
            costs[size_t(row * depth + column)] += costs[size_t(previous + best)];
            parents[size_t(row * depth + column)] = best;
        }
    std::vector<int> cut(size_t(length), 0);
    const int last = (length - 1) * depth;
    int best = 0;
    for (int c = 1; c < depth; ++c) if (costs[size_t(last + c)] < costs[size_t(last + best)]) best = c;
    cut[size_t(length - 1)] = best;
    for (int row = length - 1; row >= 1; --row) cut[size_t(row - 1)] = parents[size_t(row * depth + cut[size_t(row)])];
    return cut;
}

std::vector<double> quiltWeights(const Pixels &output, const Pixels &source, const std::vector<bool> &known,
                                 int targetX, int targetY, int patch, int overlap) {
    std::vector<double> weights(size_t(patch) * patch, 1.0);
    // All four directions, because generation grows away from the cover.
    for (int edge = 0; edge < 4; ++edge) {
        auto point = [&](int along, int inward, int &px, int &py) {
            switch (edge) {
            case 0: px = inward; py = along; break;
            case 1: px = patch - 1 - inward; py = along; break;
            case 2: px = along; py = inward; break;
            default: px = along; py = patch - 1 - inward;
            }
        };
        int existing = 0;
        for (int along = 0; along < patch; ++along) {
            int px, py; point(along, 0, px, py);
            if (known[size_t(targetY + py) * output.width + targetX + px]) ++existing;
        }
        if (existing < patch / 2) continue;
        std::vector<double> costs(size_t(patch) * overlap, 0.0);
        for (int along = 0; along < patch; ++along)
            for (int inward = 0; inward < overlap; ++inward) {
                int px, py; point(along, inward, px, py);
                const size_t oi = size_t(targetY + py) * output.width + targetX + px;
                if (!known[oi]) continue;
                const size_t si = (size_t(py) * source.width + px) * 4;
                for (int c = 0; c < 3; ++c) {
                    const double d = double(output.bytes[oi * 4 + c]) - double(source.bytes[si + c]);
                    costs[size_t(along) * overlap + inward] += d * d;
                }
            }
        const std::vector<int> cut = minimumCut(costs, patch, overlap);
        for (int along = 0; along < patch; ++along)
            for (int inward = 0; inward < overlap; ++inward) {
                int px, py; point(along, inward, px, py);
                // Feather just three pixels on either side of the cut.
                const double alpha = clampv(double(inward - cut[size_t(along)]) / 6 + 0.5, 0.0, 1.0);
                double &w = weights[size_t(py) * patch + px];
                w = std::min(w, alpha);
            }
    }
    return weights;
}

double luminance(double r, double g, double b) {
    auto lin = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b);
}
}

quint64 stableHash(const QString &s) {
    quint64 h = 5381;
    for (const char b : s.toUtf8()) h = h * 33 + quint64(uint8_t(b));
    return h;
}

QRect coverRect(int imageWidth, int imageHeight, QSize size) {
    const int width = size.width(), height = size.height();
    const double sourceLimit = std::min({768.0, width * 0.36, height * 0.6});
    const double scale = std::min(1.0, sourceLimit / std::max(imageWidth, imageHeight));
    const int sw = std::max(32, int(imageWidth * scale)), sh = std::max(32, int(imageHeight * scale));
    const int anchorX = std::min(width - sw - 12, int(width * 0.77) - sw / 2);
    return QRect(anchorX, (height - sh) / 2, sw, sh);
}

QImage generate(const QImage &image, quint64 seed, QSize size, std::optional<QRect> coverFrame, double extensionTexture) {
    if (image.isNull() || size.width() < 128 || size.height() < 128 || size.width() > Width || size.height() > Height) return {};
    const int width = size.width(), height = size.height();
    const QRect layout = coverFrame ? *coverFrame : coverRect(image.width(), image.height(), size);
    if (layout.width() < 32 || layout.height() < 32 || !QRect(QPoint(0, 0), size).contains(layout)) return {};
    const int sw = layout.width(), sh = layout.height();
    const Pixels source = Pixels::from(image, sw, sh);
    const int patch = std::min(128, std::max(16, std::min(sw, sh) / 3)), overlap = std::max(4, patch / 3);
    const int step = patch - overlap;
    const int anchorX = layout.x(), anchorY = layout.y();
    std::vector<bool> known(size_t(width) * height, false), locked(known);
    // Broad cover colours apart from fine texture, so pasted patches don't become blocks.
    const QImage sourceImage = source.image();
    const Pixels small = Pixels::from(sourceImage, std::min(48, sw), std::min(48, sh));
    const Pixels low = Pixels::from(small.image(), sw, sh);
    const Pixels field = extendField(low, width, height, anchorX, anchorY);
    // Texture is strongest beside the cover and calmer far behind the track list.
    auto textureAmount = [&](int x, int y) {
        const int dx = std::max({anchorX - x, x - (anchorX + sw - 1), 0});
        const int dy = std::max({anchorY - y, y - (anchorY + sh - 1), 0});
        const double t = clampv(std::sqrt(double(dx * dx + dy * dy)) / (width * 0.6), 0.0, 1.0);
        return 0.75 * clampv(extensionTexture, 0.0, 1.0) * (1 - 0.45 * t * t * (3 - 2 * t));
    };
    Pixels output = field;
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x) {
            const size_t target = size_t(anchorY + y) * width + anchorX + x;
            std::memcpy(&output.bytes[target * 4], &source.bytes[(size_t(y) * sw + x) * 4], 4);
            known[target] = true; locked[target] = true;
        }
    struct Patch { int x, y; double variation; };
    std::vector<Patch> candidates;
    const int stride = std::max(6, patch / 4);
    for (int sy = 0; sy <= sh - patch; sy += stride)
        for (int sx = 0; sx <= sw - patch; sx += stride) {
            // Favour quiet cover regions rather than cloning central subjects.
            double gradient = 0;
            for (int y = 0; y < patch - 4; y += 4)
                for (int x = 0; x < patch - 4; x += 4)
                    for (int c = 0; c < 3; ++c) {
                        const double p = source.bytes[(size_t(sy + y) * sw + sx + x) * 4 + c];
                        const double q = source.bytes[(size_t(sy + y + 4) * sw + sx + x + 4) * 4 + c];
                        gradient += (p - q) * (p - q);
                    }
            candidates.push_back({sx, sy, gradient / double(patch * patch)});
        }
    if (candidates.empty()) {
        const Pixels tiny = Pixels::from(sourceImage, 8, 8);
        return Pixels::from(tiny.image(), width, height).image();
    }
    // Strong edges repeat fragments of the subject: keep the quieter exemplars.
    std::sort(candidates.begin(), candidates.end(), [](const Patch &a, const Patch &b) {
        if (a.variation != b.variation) return a.variation < b.variation;
        if (a.y != b.y) return a.y < b.y;
        return a.x < b.x;
    });
    candidates.resize(std::max<size_t>(1, size_t(double(candidates.size()) * 0.65)));
    std::vector<int> uses(candidates.size(), 0);
    quint64 random = seed;
    auto next = [&](int upper) {
        random = random * 6364136223846793005ull + 1442695040888963407ull;
        return int((random >> 32) % quint64(upper));
    };
    // Patches touching the preserved cover first, then outwards.
    struct Placement { int x, y, distance; };
    std::vector<Placement> placements;
    std::unordered_set<int> seen;
    for (int px = width - patch; px >= -step; px -= step)
        for (int py = 0; py < height; py += step) {
            const int tx = std::max(0, px), ty = std::min(py, height - patch);
            if (!seen.insert(ty * width + tx).second) continue;
            const int dx = std::max({anchorX - (tx + patch), tx - (anchorX + sw), 0});
            const int dy = std::max({anchorY - (ty + patch), ty - (anchorY + sh), 0});
            placements.push_back({tx, ty, dx + dy});
        }
    std::sort(placements.begin(), placements.end(), [](const Placement &a, const Placement &b) {
        if (a.distance != b.distance) return a.distance < b.distance;
        if (a.x != b.x) return a.x > b.x;
        return a.y < b.y;
    });
    const int sampleStep = std::max(4, patch / 12);
    Pixels proposed(patch, patch);
    for (const Placement &placement : placements) {
        const int tx = placement.x, ty = placement.y;
        if (tx >= anchorX && ty >= anchorY && tx + patch <= anchorX + sw && ty + patch <= anchorY + sh) continue;
        int bestIndex = next(int(candidates.size()));
        double bestError = std::numeric_limits<double>::infinity();
        for (int attempt = 0; attempt < 120; ++attempt) {
            const int ci = next(int(candidates.size()));
            const Patch &candidate = candidates[size_t(ci)];
            double error = 0;
            int samples = 0;
            for (int y = 0; y < patch; y += sampleStep)
                for (int x = 0; x < patch; x += sampleStep) {
                    const size_t index = size_t(ty + y) * width + tx + x;
                    if (!known[index]) continue;
                    const double amount = textureAmount(tx + x, ty + y);
                    const size_t base = (size_t(candidate.y + y) * sw + candidate.x + x) * 4;
                    for (int c = 0; c < 3; ++c) {
                        const double existing = double(output.bytes[index * 4 + c]) - double(field.bytes[index * 4 + c]);
                        const double texture = (double(source.bytes[base + c]) - double(low.bytes[base + c])) * amount;
                        const double d = existing - texture;
                        error += d * d;
                    }
                    ++samples;
                }
            error = error / std::max(1, samples) + candidate.variation * (tx < width * 2 / 3 ? 1.4 : 0.3);
            error += uses[size_t(ci)] * 24.0;
            if (error < bestError) { bestIndex = ci; bestError = error; }
        }
        const Patch &best = candidates[size_t(bestIndex)];
        ++uses[size_t(bestIndex)];
        for (int y = 0; y < patch; ++y)
            for (int x = 0; x < patch; ++x) {
                const size_t oi = (size_t(ty + y) * width + tx + x) * 4;
                const size_t si = (size_t(best.y + y) * sw + best.x + x) * 4;
                const size_t pi = (size_t(y) * patch + x) * 4;
                const double amount = textureAmount(tx + x, ty + y);
                for (int c = 0; c < 3; ++c) {
                    const double texture = double(source.bytes[si + c]) - double(low.bytes[si + c]);
                    proposed.bytes[pi + c] = uint8_t(clampv(std::round(double(field.bytes[oi + c]) + texture * amount), 0.0, 255.0));
                }
            }
        const std::vector<double> weights = quiltWeights(output, proposed, known, tx, ty, patch, overlap);
        for (int y = 0; y < patch; ++y)
            for (int x = 0; x < patch; ++x) {
                const size_t index = size_t(ty + y) * width + tx + x;
                if (locked[index]) continue;
                const size_t si = (size_t(y) * patch + x) * 4;
                const double amount = known[index] ? weights[size_t(y) * patch + x] : 1.0;
                for (int c = 0; c < 3; ++c)
                    output.bytes[index * 4 + c] = uint8_t(std::round(output.bytes[index * 4 + c] * (1 - amount) + proposed.bytes[si + c] * amount));
                output.bytes[index * 4 + 3] = 255;
                known[index] = true;
            }
    }
    return output.image();
}

QImage render(const QImage &sceneImage, const Palette::AlbumPalette &colors, double strength, double emphasis) {
    if (sceneImage.isNull()) return {};
    QImage raster = sceneImage.convertToFormat(QImage::Format_RGBA8888);
    const double inks[3] = {Palette::luminance(colors.foreground), Palette::luminance(colors.secondary), Palette::luminance(colors.accent)};
    auto safe = [&](double r, double g, double b) {
        const double l = luminance(r, g, b);
        for (double ink : inks) if ((std::max(ink, l) + 0.05) / (std::min(ink, l) + 0.05) < 4.5) return false;
        return true;
    };
    const double br = colors.background.redF(), bg = colors.background.greenF(), bb = colors.background.blueF();
    const double s = clampv(strength, 0.0, 1.0);
    const int width = raster.width(), height = raster.height();
    uchar *bits = raster.bits();             // detach once, before the rows run in parallel
    const qsizetype stride = raster.bytesPerLine();
    std::vector<int> rows(height);
    std::iota(rows.begin(), rows.end(), 0);
    QtConcurrent::blockingMap(rows, [&](int y) {
        uint8_t *line = bits + y * stride;
        const double headerFade = clampv((double(y) / height - 0.12) / 0.2, 0.0, 1.0);
        const double header = 0.65 + 0.35 * headerFade * headerFade * (3 - 2 * headerFade);
        for (int x = 0; x < width; ++x) {
            uint8_t *px = line + x * 4;
            const double sr = px[0] / 255.0, sg = px[1] / 255.0, sb = px[2] / 255.0;
            const double side = clampv((double(x) / width - 0.52) / 0.3, 0.0, 1.0);
            const double amount = std::min(1.0, s * emphasis * (0.18 + 0.44 * side * side * (3 - 2 * side)) * header);
            auto mixed = [&](double a, double out[3]) {
                out[0] = std::round((br + (sr - br) * a) * 255) / 255;
                out[1] = std::round((bg + (sg - bg) * a) * 255) / 255;
                out[2] = std::round((bb + (sb - bb) * a) * 255) / 255;
            };
            double result[3];
            mixed(amount, result);
            if (!safe(result[0], result[1], result[2])) {
                double lo = 0, hi = amount;
                for (int i = 0; i < 10; ++i) {
                    const double mid = (lo + hi) / 2;
                    mixed(mid, result);
                    if (safe(result[0], result[1], result[2])) lo = mid; else hi = mid;
                }
                mixed(lo, result);
            }
            for (int c = 0; c < 3; ++c) px[c] = uint8_t(clampv(std::round(result[c] * 255), 0.0, 255.0));
            px[3] = 255;
        }
    });
    return raster;
}
}
