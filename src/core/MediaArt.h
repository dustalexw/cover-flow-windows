#pragma once
#include <QColor>
#include <QImage>
#include <QString>

// Drawn media for Cover Flow (CoverFlip.swift / AnalogMedia.swift): CD discs, vinyl
// records with a label cut from the cover, and cassette shells with a paper label.
namespace MediaArt {
// A CD: the disc art cropped to a circle with the clear hub and spindle hole, or a
// plain silver disc with a rainbow sheen when `art` is null.
QImage compactDisc(const QImage &art, int size);
// A 12" record: micro-grooves with quiet bands between tracks (`trackFractions` are
// where each track after the first starts, 0…1 across the playing surface), a fixed
// highlight drawn separately by the caller, and a label from `labelArt` (or the cover).
QImage vinylRecord(const QImage &labelArt, const QColor &vinyl, const QVector<double> &trackFractions, int size);
// The highlight for a record (stays still while the record turns).
QImage vinylSheen(int size);
// Cassette shell (smoked/white/black) with five screws, weld seams, a paper label from
// the cover with the title, and a clear window (transparent) for the reels.
QImage cassetteShell(const QImage &cover, const QString &title, const QString &artist, const QString &shell, int width);
// A wound tape pack seen through the window, with a spoked hub; `fill` 0…1.
QImage tapeReel(double fill, int size);
// EightTrackCartridge: the black shell with grip ribs, the album on its label, the four
// programs (`program` lit, 0 for none) and the open end with tape, pad and pinch roller.
// Laid flat, `width` wide and 0.77 of that tall.
QImage eightTrack(const QImage &cover, const QString &title, const QString &artist, int program, int width);
// Printed back cover with the track list for albums without a scanned back.
QImage printedBack(const QColor &base, const QString &title, const QString &artist, const QStringList &tracks, int size);
}
