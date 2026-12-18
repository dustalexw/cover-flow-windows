#pragma once
#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>

// ArtworkTagWriter.swift + CArtworkTags: embeds artwork and writes text tags into audio
// files. Every edit is made on a same-folder copy that replaces the original only after
// the new values were read back and checked.
namespace TagWriter {

struct Report {
    int updated = 0;
    int unchanged = 0;               // files that already had the values (tag edits)
    QStringList failures;            // "file name: reason"
    QString action = QStringLiteral("Artwork embedded in");
    QString summary() const;
};

struct Artwork {
    QByteArray data;
    QString mimeType;                // image/jpeg or image/png
    int width = 0, height = 0;
};
// JPEG/PNG bytes are kept; anything else (or > 8192 px / 12 MB) becomes a JPEG.
std::optional<Artwork> prepare(const QByteArray &imageData, QString *error = nullptr);

// Extensions TagLib can write (same list as the Mac app).
bool supportsFile(const QString &path);
// True when this TagLib build can write pictures (TagLib 2's complex properties).
bool canEmbedArtwork();

// Replaces the front cover in every file; other picture types are kept.
Report embed(const Artwork &art, const QStringList &paths);
// keys are TagLib property names (TITLE, ARTIST, ALBUM, ALBUMARTIST, DATE, GENRE,
// TRACKNUMBER, DISCNUMBER); "" removes. Values a file already has are left alone.
struct Change { QString path; QHash<QString, QString> fields; };
Report writeTags(const QVector<Change> &changes);

// Single-file primitives (exposed for tests). Return false with *error on failure.
bool embedFile(const QString &path, const Artwork &art, QString *error);
// *changed says whether the file was rewritten.
bool writeTagsFile(const QString &path, const QHash<QString, QString> &fields, bool *changed, QString *error);

// Embedded back cover (1), media/disc (2) and leaflet page (3) pictures.
struct Picture { int kind = 0; QByteArray data; };
QVector<Picture> readExtras(const QString &path);
}
