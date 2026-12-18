#pragma once
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <QVector>
#include <functional>
#include <optional>

// MediaOrganizer.swift: "Keep media organized" brings imported files into the media
// folder as Artist/Album/[Disc-]NN Title.ext, by copying or moving them.
namespace MediaOrganizer {

enum class Mode { Copy, Move };
inline QString modeName(Mode m) { return m == Mode::Copy ? QStringLiteral("copy") : QStringLiteral("move"); }
inline Mode modeFromName(const QString &s) { return s == QLatin1String("move") ? Mode::Move : Mode::Copy; }
inline QString pastTense(Mode m) { return m == Mode::Copy ? QStringLiteral("Copied") : QStringLiteral("Moved"); }

struct Item {
    QUuid trackID;
    QString source;
    QString artist, album, title;
    std::optional<int> discNumber, trackNumber;
    bool multiDisc = false;   // "2-03 Title" when the album spans discs
};

struct Outcome {
    QHash<QUuid, QString> moved;   // new location of every file brought in
    int copiedInstead = 0;         // moves that fell back to a copy
    QStringList failures;
};

constexpr int MaxComponentLength = 120;

// The default media folder: Music/Cover Flow.
QString defaultFolder();

// One path component that is safe on Windows (and macOS): no \ / : * ? " < > |,
// no control characters, no leading dots, no trailing dots or spaces, not a reserved
// device name (CON, NUL, COM1…), trimmed and at most MaxComponentLength long.
QString sanitize(const QString &raw, const QString &fallback);
// "Artist/Album/1-02 Title.flac", relative to the media folder.
QString relativePath(const Item &item);
bool isInside(const QString &file, const QString &folder);
// A destination that collides neither with an existing file nor with one planned earlier
// in the batch ("Title 2.mp3", …). Compared case-insensitively, as NTFS and APFS do.
QString destination(const Item &item, const QString &folder, QSet<QString> &taken,
                    const std::function<bool(const QString &)> &exists = {});
// The .lrc sidecar next to an audio file (any letter case), if there is one.
QString lyricsSidecar(const QString &audio);

// Copies or moves each file (and its lyrics sidecar) into folder. Files already inside
// it stay where they are. Synchronous; run it off the UI thread. progress gets
// (done, total, file name) before each file.
Outcome perform(const QVector<Item> &items, const QString &folder, Mode mode,
                const std::function<void(int, int, QString)> &progress = {});

}
