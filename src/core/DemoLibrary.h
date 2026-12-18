#pragma once
#include "Model.h"
#include <QImage>
#include <QString>
#include <QVector>

// DemoLibrary.swift: five clearly labelled demo albums with original synthesized music
// and procedurally drawn covers, made on this PC so there are no licensing questions.
namespace DemoLibrary {

struct Generated {
    Album album;
    QVector<Track> tracks;
};

constexpr int SampleRate = 22050;
constexpr int AlbumCount = 5;

// Writes WAV files under dir/<album title>/ and the covers into the artwork store.
// Returns nothing when a file can't be written.
std::optional<QVector<Generated>> generate(const QString &dir, QString *error = nullptr);

// Exposed for tests.
QVector<float> synthesize(int album, int variation, double seconds);
bool writeWav(const QVector<float> &samples, int sampleRate, const QString &path);
QImage drawCover(int album, int pixels = 1400);
QString albumTitle(int album);

}
