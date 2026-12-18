#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>

// ExtraArtworkReader.swift: back covers, disc (CD/vinyl label) art and booklet pages
// found beside the audio (and in Scans/Artwork/Covers… subfolders, or the album folder
// above a per-disc "CD2" folder), then pictures embedded in the file's tags.
namespace ExtraArtwork {
struct Found { QString kind; std::optional<int> disc; QByteArray data; };
struct Classified { QString kind; std::optional<int> disc; };

QStringList words(const QString &name);
// What a folder image's name says it is ("Album - Back.jpg", "CD2 Label.png",
// "Booklet 03.jpg"), if anything. The keyword has to end the name.
std::optional<Classified> classify(const QString &fileName);
std::optional<int> discFolderNumber(const QString &folderName);
QVector<Found> folderImages(const QString &audioPath, int trackDisc = 1);
QVector<Found> embeddedImages(const QString &audioPath, int trackDisc = 1);
// Folder images win over embedded ones for the same kind and disc.
QVector<Found> read(const QString &audioPath, int trackDisc = 1);
}
