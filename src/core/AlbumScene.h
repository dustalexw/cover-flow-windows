#pragma once
#include "Palette.h"
#include <QImage>
#include <QRect>
#include <QSize>
#include <QString>
#include <optional>

// AlbumSceneStore.swift: the still scene behind an album's panel. The cover is kept on
// the right and its broad colours and texture are grown outwards by image quilting
// (patches matched to their neighbours, joined along minimum-error cuts), calmer far
// from the cover. render() then lays it under the panel colours so every ink stays
// readable (4.5:1) on every pixel.
namespace AlbumScene {
constexpr int Width = 2160, Height = 1320;
quint64 stableHash(const QString &s);   // djb2, as String.stableHash
// Where the preserved cover sits in a scene of `size` for an image of these dimensions.
QRect coverRect(int imageWidth, int imageHeight, QSize size = {Width, Height});
QImage generate(const QImage &cover, quint64 seed, QSize size = {Width, Height},
                std::optional<QRect> coverFrame = std::nullopt, double extensionTexture = 1);
QImage render(const QImage &scene, const Palette::AlbumPalette &colors, double strength, double emphasis = 1);
}
