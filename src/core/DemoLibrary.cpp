#include "DemoLibrary.h"
#include "Artwork.h"
#include "Paths.h"
#include <QBuffer>
#include <QDir>
#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QtEndian>
#include <cmath>

namespace DemoLibrary {
namespace {

constexpr double Pi = 3.14159265358979323846;

enum class Style { Horizon, CityGrid, Grooves, Stripes, Glass };

struct Spec {
    const char *title;
    const char *artist;
    int year;
    Style style;
    double colors[3][3];
    double root;                        // Hz
    double tempo;                       // BPM
    QVector<QVector<int>> progression;  // chords as semitone offsets from root
    QStringList tracks;
};

const QVector<Spec> &specs() {
    static const QVector<Spec> s = {
        {"Low Tide Hours", "Halcyon Tapes", 2019, Style::Horizon,
         {{0.98, 0.62, 0.38}, {0.80, 0.30, 0.38}, {0.20, 0.12, 0.28}},
         220, 84, {{0, 4, 7, 11}, {9, 12, 16, 19}, {5, 9, 12, 16}, {7, 11, 14, 17}},
         {"Salt Air", "Harbour Lights", "The Long Shallows"}},
        {"Paper Cities", "Marlow & The Quiet Rooms", 2021, Style::CityGrid,
         {{0.86, 0.88, 0.90}, {0.36, 0.48, 0.62}, {0.13, 0.17, 0.24}},
         196, 96, {{0, 3, 7, 10}, {5, 8, 12, 15}, {10, 14, 17, 21}, {3, 7, 10, 14}},
         {"Blueprint", "Elevator Song", "Rooftops at Six"}},
        {"Night Orchard", "Orchard Line", 2016, Style::Grooves,
         {{0.10, 0.20, 0.16}, {0.82, 0.66, 0.34}, {0.05, 0.08, 0.07}},
         174.6, 72, {{0, 7, 12, 16}, {5, 12, 16, 21}, {-3, 4, 9, 12}, {7, 11, 14, 19}},
         {"Lanterns", "Under the Pear Trees", "Moth Waltz"}},
        {"Signal & Noise", "Tessellate", 2023, Style::Stripes,
         {{0.96, 0.45, 0.16}, {0.10, 0.10, 0.11}, {0.95, 0.92, 0.86}},
         233, 112, {{0, 3, 7}, {8, 12, 15}, {3, 7, 10}, {10, 14, 17}},
         {"Carrier Wave", "Static Bloom", "Hand Signals"}},
        {"Glass Garden", "Vera Lune", 2020, Style::Glass,
         {{0.93, 0.80, 0.86}, {0.62, 0.78, 0.86}, {0.78, 0.88, 0.72}},
         261.6, 90, {{0, 4, 7, 14}, {-3, 4, 9, 12}, {5, 9, 12, 16}, {7, 11, 14, 17}},
         {"Conservatory", "Fern Light", "Rain on the Roof"}},
    };
    return s;
}

QColor rgb(const double c[3], double alpha = 1) { return QColor::fromRgbF(float(c[0]), float(c[1]), float(c[2]), float(alpha)); }

}

QString albumTitle(int album) { return QString::fromUtf8(specs().value(album).title); }

QVector<float> synthesize(int album, int variation, double seconds) {
    const Spec &spec = specs()[album];
    const double rate = SampleRate;
    const int n = int(seconds * rate);
    QVector<float> out(n, 0.f);
    const double beat = 60.0 / spec.tempo;
    const double barLength = beat * 4;
    const auto &prog = spec.progression;
    const int shift = variation % prog.size();
    const double octaveLift = variation == 2 ? 2.0 : 1.0;
    auto freq = [&](int semis) { return spec.root * std::pow(2.0, semis / 12.0); };

    // Pad: soft chords with a slow attack.
    for (int i = 0; i < n; ++i) {
        const double t = i / rate;
        const int bar = int(t / barLength);
        const auto &chord = prog[(bar + shift) % prog.size()];
        const double inBar = t - bar * barLength;
        const double env = std::min(1.0, inBar / 0.6) * (0.75 + 0.25 * std::cos(Pi * inBar / barLength));
        double v = 0;
        for (int k = 0; k < chord.size(); ++k) {
            const double f = freq(chord[k] - 12);
            v += std::sin(2 * Pi * f * t + k) * 0.5 + std::sin(2 * Pi * f * 2.003 * t) * 0.12;
        }
        out[i] = float(v * env * 0.06);
    }

    // Arpeggio: plucked notes on eighths.
    static const int pattern[8] = {0, 2, 1, 3, 2, 1, 3, 2};
    const double step = beat / 2;
    int noteIndex = 0;
    for (double start = 0; start < seconds - 0.05; start += step, ++noteIndex) {
        const int bar = int(start / barLength);
        const auto &chord = prog[(bar + shift) % prog.size()];
        const int s = chord[pattern[noteIndex % 8] % chord.size()];
        const double f = freq(s) * octaveLift;
        const int first = int(start * rate);
        const int length = int(std::min(1.4, seconds - start) * rate);
        const double accent = noteIndex % 4 == 0 ? 1.0 : 0.7;
        for (int j = 0; j < length && first + j < n; ++j) {
            const double tt = j / rate;
            const double env = std::exp(-tt * 4.2) * std::min(1.0, tt / 0.004);
            const double v = (std::sin(2 * Pi * f * tt) + 0.3 * std::sin(4 * Pi * f * tt) + 0.1 * std::sin(6 * Pi * f * tt)) * env;
            out[first + j] += float(v * 0.11 * accent);
        }
    }

    // Soft kick on beats 1 and 3 for a gentle pulse.
    for (double k = 0; k < seconds; k += beat * 2) {
        const int first = int(k * rate);
        for (int j = 0; j < int(0.25 * rate) && first + j < n; ++j) {
            const double tt = j / rate;
            const double f = 55 + 70 * std::exp(-tt * 30);
            out[first + j] += float(std::sin(2 * Pi * f * tt) * std::exp(-tt * 12) * 0.16);
        }
    }

    // Fade in and out, then normalise.
    const int fade = int(1.5 * rate);
    for (int i = 0; i < std::min(fade, n); ++i) {
        const float g = float(i) / fade;
        out[i] *= g;
        out[n - 1 - i] *= g;
    }
    float peak = 0;
    for (float v : out) peak = std::max(peak, std::abs(v));
    if (peak > 0) for (float &v : out) v *= 0.85f / peak;
    return out;
}

bool writeWav(const QVector<float> &samples, int sampleRate, const QString &path) {
    QByteArray data;
    auto u32 = [&](quint32 v) { char b[4]; qToLittleEndian(v, b); data.append(b, 4); };
    auto u16 = [&](quint16 v) { char b[2]; qToLittleEndian(v, b); data.append(b, 2); };
    const quint32 byteCount = quint32(samples.size() * 2);
    data.append("RIFF"); u32(36 + byteCount);
    data.append("WAVEfmt "); u32(16); u16(1); u16(1); u32(quint32(sampleRate)); u32(quint32(sampleRate * 2)); u16(2); u16(16);
    data.append("data"); u32(byteCount);
    for (float s : samples) u16(quint16(qint16(std::lround(std::clamp(s, -1.f, 1.f) * 32000))));
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    return f.commit();
}

QImage drawCover(int album, int pixels) {
    const Spec &spec = specs()[album];
    const double s = pixels;
    QImage image(pixels, pixels, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::black);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const QColor c[3] = {rgb(spec.colors[0]), rgb(spec.colors[1]), rgb(spec.colors[2])};
    QColor text = Qt::white;
    auto withAlpha = [](QColor col, double a) { col.setAlphaF(float(a)); return col; };

    switch (spec.style) {
    case Style::Horizon: {
        QLinearGradient sky(0, s, 0, 0);
        sky.setColorAt(0, c[2]); sky.setColorAt(0.5, c[1]); sky.setColorAt(1, c[0]);
        p.fillRect(QRectF(0, 0, s, s), sky);
        const QRectF sun(s * 0.28, s * 0.20, s * 0.44, s * 0.44);
        QLinearGradient glow(0, sun.bottom(), 0, sun.top());
        glow.setColorAt(0, QColor::fromRgbF(1, 0.88f, 0.62f)); glow.setColorAt(1, c[0]);
        p.setBrush(glow); p.drawEllipse(sun);
        p.fillRect(QRectF(0, s * 0.58, s, s * 0.42), withAlpha(c[2], 0.92));
        for (int i = 0; i < 9; ++i) {
            const double y = s - (s * 0.40 - i * s * 0.035) - s * 0.008;
            const double w = s * (0.36 - i * 0.03);
            p.setBrush(QColor::fromRgbF(1, 0.78f, 0.55f, float(0.35 - i * 0.035)));
            p.drawRoundedRect(QRectF(s / 2 - w / 2, y, w, s * 0.008), 4, 4);
        }
        break;
    }
    case Style::CityGrid: {
        p.fillRect(QRectF(0, 0, s, s), c[2]);
        quint64 seed = 7;
        auto rnd = [&]() { seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; return double(seed >> 33) / double(1ULL << 31); };
        const double unit = s / 1400.0;
        for (int col = 0; col < 11; ++col) {
            const double w = s / 11;
            const double h = s * (0.25 + rnd() * 0.5);
            const double x = col * w;
            const double ground = s - s * 0.12;
            p.fillRect(QRectF(x + 3 * unit, ground - h, w - 6 * unit, h), withAlpha(c[1], 0.55 + rnd() * 0.4));
            for (int r = 0; r < int(h / (34 * unit)); ++r)
                for (int k = 0; k < 3; ++k)
                    if (rnd() > 0.55)
                        p.fillRect(QRectF(x + 12 * unit + k * (w - 24 * unit) / 3, ground - (18 + r * 34 + 14) * unit, 10 * unit, 14 * unit), withAlpha(c[0], 0.7));
        }
        p.fillRect(QRectF(0, s - s * 0.12, s, 4 * unit), c[0]);
        break;
    }
    case Style::Grooves: {
        p.fillRect(QRectF(0, 0, s, s), c[2]);
        const QPointF centre(s / 2, s / 2 - s * 0.04);
        const QColor darker = QColor::fromRgbF(c[0].redF() * 0.75f, c[0].greenF() * 0.75f, c[0].blueF() * 0.75f);
        for (int i = 0; i < 34; ++i) {
            const double r = s * 0.44 - i * s * 0.0105;
            p.setBrush(i % 2 == 0 ? c[0] : darker);
            p.drawEllipse(centre, r, r);
        }
        p.setBrush(c[1]); p.drawEllipse(centre, s * 0.13, s * 0.13);
        p.setBrush(c[2]); p.drawEllipse(centre, s / 140, s / 140);
        text = c[1];
        break;
    }
    case Style::Stripes: {
        p.fillRect(QRectF(0, 0, s, s), c[2]);
        p.save();
        p.translate(s / 2, s / 2);
        p.rotate(45);
        for (int i = -12; i <= 12; ++i) p.fillRect(QRectF(i * s * 0.075, -s, s * 0.034, s * 2), i % 3 == 0 ? c[0] : c[1]);
        p.restore();
        p.fillRect(QRectF(0, s * 0.8, s, s * 0.2), c[1]);
        break;
    }
    case Style::Glass: {
        p.fillRect(QRectF(0, 0, s, s), QColor::fromRgbF(0.97f, 0.96f, 0.94f));
        const struct { double x, y, r; int c; } circles[] = {{0.32, 0.6, 0.30, 0}, {0.62, 0.62, 0.26, 1}, {0.48, 0.38, 0.28, 2}, {0.72, 0.36, 0.16, 0}, {0.24, 0.32, 0.12, 1}};
        for (const auto &k : circles) {
            p.setBrush(withAlpha(c[k.c], 0.62));
            p.drawEllipse(QPointF(s * k.x, s * (1 - k.y)), s * k.r, s * k.r);
        }
        text = QColor::fromRgbF(0.22f, 0.2f, 0.24f);
        break;
    }
    }

    // Title and artist at the bottom left, DEMO at the top right.
    QFont titleFont(QStringLiteral("Georgia"));
    titleFont.setStyleHint(QFont::Serif);
    titleFont.setPixelSize(int(s * 0.072));
    p.setFont(titleFont);
    p.setPen(text);
    p.drawText(QRectF(s * 0.07, s * 0.85, s * 0.86, s * 0.1), Qt::AlignLeft | Qt::AlignTop | Qt::TextSingleLine, QString::fromUtf8(spec.title));
    QFont artistFont(QStringLiteral("Segoe UI"));
    artistFont.setStyleHint(QFont::SansSerif);
    artistFont.setPixelSize(int(s * 0.026));
    artistFont.setWeight(QFont::Medium);
    artistFont.setLetterSpacing(QFont::AbsoluteSpacing, s * 0.004);
    p.setFont(artistFont);
    p.setPen(withAlpha(text, 0.85));
    p.drawText(QRectF(s * 0.072, s * 0.80, s * 0.86, s * 0.055), Qt::AlignLeft | Qt::AlignBottom, QString::fromUtf8(spec.artist).toUpper());
    QFont demoFont(QStringLiteral("Segoe UI"));
    demoFont.setStyleHint(QFont::SansSerif);
    demoFont.setPixelSize(int(s * 0.018));
    demoFont.setBold(true);
    demoFont.setLetterSpacing(QFont::AbsoluteSpacing, s * 0.004);
    p.setFont(demoFont);
    p.setPen(withAlpha(text, 0.7));
    p.drawText(QRectF(s * 0.80, s * 0.03, s * 0.16, s * 0.03), Qt::AlignRight | Qt::AlignBottom, "DEMO");
    p.end();
    return image;
}

std::optional<QVector<Generated>> generate(const QString &dir, QString *error) {
    QVector<Generated> out;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (int ai = 0; ai < specs().size(); ++ai) {
        const Spec &spec = specs()[ai];
        Generated g;
        Album &album = g.album;
        album.id = QUuid::createUuid();
        const QString title = QString::fromUtf8(spec.title), artist = QString::fromUtf8(spec.artist);
        const QString folder = dir + "/" + title;
        if (!QDir().mkpath(folder)) { if (error) *error = "Couldn’t create " + folder; return std::nullopt; }
        const QDateTime added = now.addDays(-ai);
        for (int ti = 0; ti < spec.tracks.size(); ++ti) {
            const QString name = spec.tracks[ti];
            const QString path = folder + "/" + QString("%1 %2.wav").arg(ti + 1, 2, 10, QChar('0')).arg(name);
            const double seconds = 26.0 + ((ai * 3 + ti) % 4) * 3;
            if (!writeWav(synthesize(ai, ti, seconds), SampleRate, path)) {
                if (error) *error = "Couldn’t write " + path;
                return std::nullopt;
            }
            Track t;
            t.id = QUuid::createUuid();
            t.path = path;
            t.title = name; t.artist = artist; t.albumTitle = title; t.albumArtist = artist;
            t.trackNumber = ti + 1; t.discNumber = 1; t.duration = seconds;
            t.year = spec.year; t.genre = QStringLiteral("Demo");
            t.dateAdded = added;
            t.isDemo = true;
            t.fingerprint = "demo|" + title + "|" + name;
            g.tracks.append(t);
            album.trackIDs.append(t.id);
        }
        album.groupKey = "demo:" + Text::normalizedKey(title);
        album.title = title; album.artist = artist;
        album.year = spec.year; album.genre = QStringLiteral("Demo");
        album.artworkVersion = 1;
        album.dateAdded = added;
        album.isDemo = true;
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        if (drawCover(ai).save(&buffer, "PNG")) {
            if (auto saved = ArtworkStore::save(png, album.id)) {
                album.artworkFile = saved->fileName;
                album.artworkPixelWidth = saved->width; album.artworkPixelHeight = saved->height;
                album.tintHex = saved->tintHex;
            }
        }
        out.append(g);
    }
    return out;
}

}
