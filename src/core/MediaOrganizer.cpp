#include "MediaOrganizer.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QRegularExpression>

namespace MediaOrganizer {

QString defaultFolder() {
    QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (music.isEmpty()) music = QDir::homePath() + "/Music";
    return QDir::cleanPath(music + "/Cover Flow");
}

QString sanitize(const QString &raw, const QString &fallback) {
    QString s;
    const QString composed = raw.normalized(QString::NormalizationForm_C);
    s.reserve(composed.size());
    for (const QChar c : composed) {
        if (c.category() == QChar::Other_Control) { s += ' '; continue; }
        switch (c.unicode()) {
        case '/': case '\\': case ':': case '*': case '?': case '"': case '<': case '>': case '|':
            s += '_'; break;
        default: s += c;
        }
    }
    s = s.simplified();
    while (s.startsWith('.')) s.remove(0, 1);
    s = s.trimmed();
    if (s.size() > MaxComponentLength) {
        int cut = MaxComponentLength;
        if (s.at(cut - 1).isHighSurrogate()) --cut;
        s = s.left(cut).trimmed();
    }
    while (s.endsWith('.') || s.endsWith(' ')) s.chop(1);
    static const QRegularExpression reserved(QStringLiteral("^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(\\..*)?$"),
                                             QRegularExpression::CaseInsensitiveOption);
    if (reserved.match(s).hasMatch()) s = "_" + s;
    return s.isEmpty() ? fallback : s;
}

QString relativePath(const Item &item) {
    const QString artist = sanitize(item.artist, "Unknown Artist");
    const QString album = sanitize(item.album, "Unknown Album");
    QString name;
    if (item.trackNumber) {
        const QString number = QString("%1").arg(*item.trackNumber, 2, 10, QChar('0'));
        name = (item.multiDisc ? QString::number(item.discNumber.value_or(1)) + "-" : QString()) + number + " ";
    }
    const QString title = sanitize(item.title, "Untitled");
    QString base = (name + title).left(MaxComponentLength);
    while (base.endsWith('.') || base.endsWith(' ')) base.chop(1);
    const QString ext = QFileInfo(item.source).suffix().toLower();
    return artist + "/" + album + "/" + (ext.isEmpty() ? base : base + "." + ext);
}

static QString canonical(const QString &path) {
    const QFileInfo info(path);
    const QString c = info.canonicalFilePath();
    return QDir::cleanPath(c.isEmpty() ? info.absoluteFilePath() : c);
}

bool isInside(const QString &file, const QString &folder) {
    const QString f = canonical(file);
    QString root = canonical(folder);
    if (!root.endsWith('/')) root += '/';
    return f.startsWith(root, Qt::CaseInsensitive);
}

QString destination(const Item &item, const QString &folder, QSet<QString> &taken,
                    const std::function<bool(const QString &)> &exists) {
    auto present = exists ? exists : [](const QString &p) { return QFileInfo::exists(p); };
    const QString first = QDir::cleanPath(folder + "/" + relativePath(item));
    const QFileInfo info(first);
    const QString dir = info.path();
    const QString ext = info.suffix();
    const QString stem = ext.isEmpty() ? info.fileName() : info.fileName().left(info.fileName().size() - ext.size() - 1);
    QString candidate = first;
    for (int n = 2; taken.contains(candidate.toLower()) || present(candidate); ++n) {
        const QString name = stem + " " + QString::number(n);
        candidate = dir + "/" + (ext.isEmpty() ? name : name + "." + ext);
    }
    taken.insert(candidate.toLower());
    return candidate;
}

static QString withoutSuffix(const QString &path) {
    const QFileInfo info(path);
    return info.suffix().isEmpty() ? path : path.left(path.size() - info.suffix().size() - 1);
}

QString lyricsSidecar(const QString &audio) {
    // Read the folder rather than test the path, so the name comes back as it is on disk
    // (NTFS would also say "one.lrc" exists when the file is "ONE.LRC").
    const QFileInfo info(audio);
    const QString wanted = QFileInfo(withoutSuffix(audio) + ".lrc").fileName();
    QStringList names = QDir(info.path()).entryList(QDir::Files);
    names.sort();
    QString match;
    for (const QString &n : names) {
        if (n == wanted) return info.path() + "/" + n;
        if (match.isEmpty() && n.compare(wanted, Qt::CaseInsensitive) == 0) match = info.path() + "/" + n;
    }
    return match;
}

// True when the file ended up copied (including a move that fell back to a copy),
// false when it moved, nothing (with error set) when it failed.
static std::optional<bool> transfer(const QString &source, const QString &target, Mode mode, QString *error) {
    if (mode == Mode::Move) {
        if (QFile::rename(source, target)) return false;
        // Couldn't rename (another drive, read-only drive, locked file…): clear any
        // partial result, then copy.
        if (QFile::exists(source) && QFile::exists(target)) QFile::remove(target);
        if (!QFile::exists(source)) { *error = "the file disappeared"; return std::nullopt; }
    }
    QFile in(source);
    if (!in.copy(target)) {
        *error = in.errorString();
        QFile::remove(target);
        return std::nullopt;
    }
    // A move to another drive: remove the original once the copy is in place.
    if (mode == Mode::Move && QFile::remove(source)) return false;
    return true;
}

Outcome perform(const QVector<Item> &items, const QString &folder, Mode mode,
                const std::function<void(int, int, QString)> &progress) {
    Outcome outcome;
    if (!QDir().mkpath(folder)) {
        for (const Item &i : items) outcome.failures << QFileInfo(i.source).fileName() + " (the media folder isn’t available)";
        return outcome;
    }
    QSet<QString> taken;
    for (int index = 0; index < items.size(); ++index) {
        const Item &item = items[index];
        const QString name = QFileInfo(item.source).fileName();
        if (progress) progress(index, items.size(), name);
        if (isInside(item.source, folder)) continue;
        if (!QFileInfo::exists(item.source)) { outcome.failures << name + " (file not found)"; continue; }
        const QString target = destination(item, folder, taken);
        if (!QDir().mkpath(QFileInfo(target).path())) { outcome.failures << name + " (couldn’t create its folder)"; continue; }
        QString error;
        const QString lyrics = lyricsSidecar(item.source);   // look before a move takes the audio away
        const std::optional<bool> usedCopy = transfer(item.source, target, mode, &error);
        if (!usedCopy) { outcome.failures << name + " (" + error + ")"; continue; }
        if (*usedCopy && mode == Mode::Move) ++outcome.copiedInstead;
        if (!lyrics.isEmpty()) {
            const QString lyricsTarget = withoutSuffix(target) + ".lrc";
            QString ignored;
            if (!QFileInfo::exists(lyricsTarget)) transfer(lyrics, lyricsTarget, *usedCopy ? Mode::Copy : mode, &ignored);
        }
        outcome.moved.insert(item.trackID, target);
    }
    if (progress) progress(items.size(), items.size(), QString());
    return outcome;
}

}
