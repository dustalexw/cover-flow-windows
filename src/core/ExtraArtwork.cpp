#include "ExtraArtwork.h"
#include "Paths.h"
#include "TagWriter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <algorithm>

namespace ExtraArtwork {
namespace {
const QStringList imageExtensions = {"jpg", "jpeg", "png", "heic", "webp", "tif", "tiff"};
constexpr qint64 MaxFileSize = 40 * 1024 * 1024;
constexpr int MaxBookletPages = 40;
const QSet<QString> backWords = {"back", "backcover", "rear", "inlay", "tray", "traycard", "backinlay", "reverse"};
const QSet<QString> discWords = {"cd", "cdart", "disc", "disk", "discart", "vinyl", "media", "label", "lp", "medium"};
const QSet<QString> bookletWords = {"booklet", "insert", "leaflet", "liner", "linernotes"};
const QSet<QString> pageWords = {"notes", "page", "pages", "pg", "p"};
const QSet<QString> bookletFolders = {"booklet", "booklets", "insert", "inserts", "liner notes", "linernotes"};
const QSet<QString> trailingWords = {"art", "artwork", "image", "scan", "label", "side", "a", "b", "c", "d", "hq", "hires", "large"};
const QSet<QString> artworkFolders = {"scans", "scan", "artwork", "artworks", "art", "covers", "cover", "images", "pictures", "extras",
                                      "booklet", "booklets", "insert", "inserts", "liner notes", "linernotes"};
bool isNumber(const QString &s) { bool ok = false; s.toInt(&ok); return ok; }
}

QStringList words(const QString &name) {
    QStringList out;
    QString current;
    bool digit = false;
    for (const QChar ch : name.toLower()) {
        const bool wordChar = ch.isLetterOrNumber();
        if (!wordChar || (!current.isEmpty() && ch.isDigit() != digit)) {
            if (!current.isEmpty()) out << current;
            current.clear();
        }
        if (wordChar) { current += ch; digit = ch.isDigit(); }
    }
    if (!current.isEmpty()) out << current;
    return out;
}

std::optional<Classified> classify(const QString &fileName) {
    const QFileInfo info(fileName);
    if (!imageExtensions.contains(info.suffix().toLower())) return std::nullopt;
    const QStringList tokens = words(info.completeBaseName());
    if (tokens.isEmpty() || tokens.contains("front") || tokens.contains("folder")) return std::nullopt;
    for (int index = tokens.size() - 1; index >= 0; --index) {
        const QString &token = tokens[index];
        const bool isBack = backWords.contains(token), isDisc = discWords.contains(token);
        const QStringList rest = tokens.mid(index + 1);
        if (bookletWords.contains(token)) {
            for (const QString &r : rest) if (!isNumber(r) && !pageWords.contains(r) && !trailingWords.contains(r)) return std::nullopt;
            std::optional<int> page;
            for (const QString &r : rest) if (isNumber(r)) { page = std::clamp(r.toInt(), 1, MaxBookletPages); break; }
            return Classified{"booklet", page};
        }
        if (!isBack && !isDisc) continue;
        for (const QString &r : rest)
            if (!isNumber(r) && !trailingWords.contains(r) && !(r == "cover" && isBack)) return std::nullopt;
        if (isBack) return Classified{"back", std::nullopt};
        int start = index;
        while (start > 0 && (discWords.contains(tokens[start - 1]) || (isNumber(tokens[start - 1]) && start > 1 && discWords.contains(tokens[start - 2]))))
            --start;
        std::optional<int> number;
        for (int i = start; i < tokens.size(); ++i) if (isNumber(tokens[i])) { number = std::clamp(tokens[i].toInt(), 1, 99); break; }
        return Classified{"disc", number};
    }
    return std::nullopt;
}

std::optional<int> discFolderNumber(const QString &name) {
    const QStringList t = words(name);
    if (t.size() != 2 || !QStringList{"cd", "disc", "disk"}.contains(t[0])) return std::nullopt;
    bool ok = false;
    const int n = t[1].toInt(&ok);
    return ok && n > 0 ? std::optional<int>(n) : std::nullopt;
}

QVector<Found> folderImages(const QString &audioPath, int trackDisc) {
    const QDir folder = QFileInfo(audioPath).dir();
    auto entries = [](const QDir &dir, QDir::Filters f) {
        QStringList list = dir.entryList(f | QDir::NoDotAndDotDot);
        list.erase(std::remove_if(list.begin(), list.end(), [](const QString &n) { return n.startsWith('.'); }), list.end());
        std::sort(list.begin(), list.end(), [](const QString &a, const QString &b) { return Text::naturalCompare(a, b) < 0; });
        return list;
    };
    auto subfolders = [&](const QDir &dir) {
        QVector<QDir> out;
        for (const QString &n : entries(dir, QDir::Dirs)) if (artworkFolders.contains(n.toLower())) out.append(QDir(dir.filePath(n)));
        return out;
    };
    QVector<QDir> places{folder};
    places += subfolders(folder);
    if (discFolderNumber(folder.dirName())) {
        QDir parent = folder; parent.cdUp();
        places.append(parent);
        places += subfolders(parent);
    }
    QVector<Found> found;
    auto has = [&](const QString &kind, std::optional<int> disc) {
        return std::any_of(found.begin(), found.end(), [&](const Found &f) { return f.kind == kind && f.disc == disc; });
    };
    for (const QDir &place : places) {
        const bool bookletFolder = place.absolutePath() != folder.absolutePath() && bookletFolders.contains(place.dirName().toLower());
        for (const QString &name : entries(place, QDir::Files)) {
            std::optional<Classified> match = classify(name);
            if (!match && bookletFolder && imageExtensions.contains(QFileInfo(name).suffix().toLower())) match = Classified{"booklet", std::nullopt};
            if (!match) continue;
            std::optional<int> disc;
            if (match->kind == "disc") disc = match->disc.value_or(trackDisc);
            else if (match->kind == "booklet") {
                QSet<int> used;
                for (const Found &f : found) if (f.kind == "booklet" && f.disc) used.insert(*f.disc);
                if (used.size() >= MaxBookletPages) continue;
                if (match->disc && !used.contains(*match->disc)) disc = match->disc;
                else for (int p = 1; p <= MaxBookletPages; ++p) if (!used.contains(p)) { disc = p; break; }
            }
            if (has(match->kind, disc)) continue;
            QFile f(place.filePath(name));
            if (f.size() <= 0 || f.size() > MaxFileSize || !f.open(QIODevice::ReadOnly)) continue;
            found.append({match->kind, disc, f.readAll()});
        }
    }
    return found;
}

QVector<Found> embeddedImages(const QString &audioPath, int trackDisc) {
    QVector<Found> found;
    int nextDisc = trackDisc, nextPage = 1;
    for (const TagWriter::Picture &p : TagWriter::readExtras(audioPath)) {
        if (p.kind == 1) {
            if (std::none_of(found.begin(), found.end(), [](const Found &f) { return f.kind == "back"; })) found.append({"back", std::nullopt, p.data});
        } else if (p.kind == 2) found.append({"disc", nextDisc++, p.data});
        else if (p.kind == 3) found.append({"booklet", nextPage++, p.data});
    }
    return found;
}

QVector<Found> read(const QString &audioPath, int trackDisc) {
    QVector<Found> result = folderImages(audioPath, trackDisc);
    for (const Found &item : embeddedImages(audioPath, trackDisc))
        if (std::none_of(result.begin(), result.end(), [&](const Found &f) { return f.kind == item.kind && f.disc == item.disc; }))
            result.append(item);
    return result;
}
}
