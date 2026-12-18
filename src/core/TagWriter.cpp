#include "TagWriter.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QUuid>

#include <fileref.h>
#include <tfile.h>
#include <tpropertymap.h>
#include <taglib.h>
#include <mpegfile.h>
#include <id3v2tag.h>
#include <wavfile.h>
#include <aifffile.h>
#if TAGLIB_MAJOR_VERSION >= 2
#include <tvariant.h>
#endif

#include <exception>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <cstdio>
#endif

namespace TagWriter {

namespace {

TagLib::FileName fileName(const QString &path) {
#ifdef Q_OS_WIN
    return reinterpret_cast<const wchar_t *>(path.utf16());
#else
    static thread_local QByteArray encoded;
    encoded = QFile::encodeName(path);
    return encoded.constData();
#endif
}

TagLib::String tl(const QString &s) { return TagLib::String(s.toUtf8().constData(), TagLib::String::UTF8); }

TagLib::String nativeString(const TagLib::ByteVector &bytes) {
    // AIFF text chunks are usually UTF-8 or Mac Roman; Latin-1 is the closest fallback.
    const QByteArray raw(bytes.data(), int(bytes.size()));
    QString s = QString::fromUtf8(raw);
    if (s.contains(QChar::ReplacementCharacter)) s = QString::fromLatin1(raw);
    while (s.endsWith(QChar(0))) s.chop(1);
    return tl(s);
}

void carryAIFFText(TagLib::RIFF::AIFF::File *file) {
    // AIFF may keep NAME/AUTH/ANNO outside ID3. Adding ID3 can make players prefer it,
    // so mirror those values without changing the chunks.
    for (long long offset = 12; offset + 8 <= file->length();) {
        file->seek(offset);
        const auto header = file->readBlock(8);
        if (header.size() != 8) break;
        const auto size = header.toUInt(4, true);
        if (offset + 8 + size > file->length()) break;
        const auto name = header.mid(0, 4);
        if (size <= 1024 * 1024 && (name == "NAME" || name == "AUTH" || name == "ANNO" || name == "(c) ")) {
            const auto value = nativeString(file->readBlock(size));
            auto *tag = file->tag();
            if (name == "NAME" && tag->title().isEmpty()) tag->setTitle(value);
            if (name == "AUTH" && tag->artist().isEmpty()) tag->setArtist(value);
            if (name == "ANNO" && tag->comment().isEmpty()) tag->setComment(value);
            if (name == "(c) " && !tag->properties().contains("COPYRIGHT")) {
                auto props = tag->properties(); props["COPYRIGHT"] = value; tag->setProperties(props);
            }
        }
        offset += 8 + size + (size & 1);
    }
}

// Edits go into ID3v2; seed it from an existing ID3v1/RIFF text tag first.
void seedID3v2(TagLib::File *file, const TagLib::PropertyMap &properties) {
    if (auto *mp3 = dynamic_cast<TagLib::MPEG::File *>(file)) {
        auto *tag = mp3->ID3v2Tag(true);
        if (tag->isEmpty()) tag->setProperties(properties);
    }
    if (auto *wav = dynamic_cast<TagLib::RIFF::WAV::File *>(file)) {
        auto *tag = wav->ID3v2Tag();
        if (tag && tag->isEmpty()) tag->setProperties(properties);
    }
}

bool saveFile(TagLib::FileRef &ref) {
    if (auto *mp3 = dynamic_cast<TagLib::MPEG::File *>(ref.file())) {
#if TAGLIB_MAJOR_VERSION >= 2
        return mp3->save(TagLib::MPEG::File::AllTags, TagLib::File::StripNone, TagLib::ID3v2::v4, TagLib::File::DoNotDuplicate);
#else
        return mp3->save(TagLib::MPEG::File::AllTags, false, 4, false);
#endif
    }
    return ref.save();
}

int leadingNumber(const TagLib::String &value) {
    const std::string text = value.stripWhiteSpace().to8Bit(true);
    int number = 0; bool any = false;
    for (char c : text) {
        if (c < '0' || c > '9') break;
        number = number * 10 + (c - '0'); any = true;
        if (number > 100000) break;
    }
    return any ? number : -1;
}

bool sameValue(const TagLib::String &key, const TagLib::StringList &current, const TagLib::String &value) {
    if (current.isEmpty()) return false;
    const auto first = current.front();
    if (key == "TRACKNUMBER" || key == "DISCNUMBER") return leadingNumber(first) >= 0 && leadingNumber(first) == leadingNumber(value);
    if (key == "DATE" && value.size() == 4) return first.stripWhiteSpace().substr(0, 4) == value;
    return current.size() == 1 && first == value;
}

// Copies `path` beside itself, lets `edit` change the copy, then swaps it in.
// `edit` returns nullopt on failure, false when nothing changed, true to replace.
template <typename Edit>
bool writeCopy(const QString &path, QString *error, bool *changed, Edit edit) {
    auto fail = [&](const QString &m) { if (error) *error = m; return false; };
    if (changed) *changed = false;
    const QFileInfo before(path);
    if (!before.exists()) return fail(QStringLiteral("The audio file is missing."));
    if (!before.isFile() || before.isSymLink()) return fail(QStringLiteral("The audio file is not a regular file."));
    if (!before.isWritable()) return fail(QStringLiteral("The audio file is locked or read-only."));
    QString ext = before.suffix().toLower();
    if (ext == "wave") ext = "wav";
    if (ext == "weba") ext = "webm";
    const QString temp = before.absoluteDir().filePath(".coverflow-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + "." + ext);
    struct Cleanup { QString p; ~Cleanup() { QFile::remove(p); } } cleanup{temp};
    if (!QFile::copy(path, temp)) return fail(QStringLiteral("Couldn’t make a working copy beside the file (is the folder writable?)."));
    QFile(temp).setPermissions(QFile(temp).permissions() | QFileDevice::WriteOwner);
    QString message;
    const std::optional<bool> result = edit(temp, &message);
    if (!result) return fail(message);
    if (!*result) return true;
    const QFileInfo after(path);
    if (after.size() != before.size() || after.lastModified() != before.lastModified())
        return fail(QStringLiteral("The file changed during the update. Try again."));
#ifdef Q_OS_WIN
    // ReplaceFileW keeps the original's attributes, ACLs and creation time.
    const std::wstring target = QDir::toNativeSeparators(path).toStdWString();
    const std::wstring source = QDir::toNativeSeparators(temp).toStdWString();
    if (!ReplaceFileW(target.c_str(), source.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) {
        const DWORD code = GetLastError();
        if (code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION || code == ERROR_UNABLE_TO_REMOVE_REPLACED)
            return fail(QStringLiteral("Another program is using the file. Close it and try again."));
        return fail(QStringLiteral("Couldn’t replace the file (Windows error %1).").arg(code));
    }
#else
    if (std::rename(QFile::encodeName(temp).constData(), QFile::encodeName(path).constData()) != 0)
        return fail(QStringLiteral("Couldn’t replace the file."));
#endif
    if (changed) *changed = true;
    return true;
}

const QStringList &extensions() {
    static const QStringList list = {"mp3", "m4a", "m4b", "mp4", "flac", "wav", "wave", "aif", "aiff", "aifc", "opus", "ogg", "oga",
                                     "spx", "ape", "wv", "mpc", "wma", "asf", "tta", "dsf", "dff", "mka", "webm", "weba"};
    return list;
}

} // namespace

QString Report::summary() const {
    if (updated == 0 && failures.isEmpty() && unchanged > 0) return QStringLiteral("The audio files already had these details.");
    QString s = QString("%1 %2 audio file%3.").arg(action).arg(updated).arg(updated == 1 ? "" : "s");
    if (!failures.isEmpty())
        s += failures.size() == 1 ? QStringLiteral(" 1 file couldn’t be updated.") : QString(" %1 files couldn’t be updated.").arg(failures.size());
    return s;
}

bool supportsFile(const QString &path) { return extensions().contains(QFileInfo(path).suffix().toLower()); }

bool canEmbedArtwork() { return TAGLIB_MAJOR_VERSION >= 2; }

std::optional<Artwork> prepare(const QByteArray &imageData, QString *error) {
    QBuffer buffer;
    buffer.setData(imageData);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setAutoTransform(false);
    const QByteArray format = reader.format().toLower();
    const QSize size = reader.size();
    const bool rotated = reader.transformation() != QImageIOHandler::TransformationNone;
    if (!size.isValid()) { if (error) *error = QStringLiteral("That file isn’t an image."); return std::nullopt; }
    if ((format == "jpeg" || format == "jpg" || format == "png") && imageData.size() < 12 * 1024 * 1024
        && std::max(size.width(), size.height()) <= 8192 && !rotated)
        return Artwork{imageData, format == "png" ? "image/png" : "image/jpeg", size.width(), size.height()};
    buffer.seek(0);
    QImageReader again(&buffer);
    again.setAutoTransform(true);
    QImage image = again.read();
    if (image.isNull()) { if (error) *error = QStringLiteral("That file isn’t an image."); return std::nullopt; }
    if (std::max(image.width(), image.height()) > 4096) image = image.scaled(4096, 4096, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray jpeg;
    QBuffer out(&jpeg);
    out.open(QIODevice::WriteOnly);
    image.convertToFormat(QImage::Format_RGB32).save(&out, "JPEG", 92);
    if (jpeg.isEmpty() || jpeg.size() >= 12 * 1024 * 1024) { if (error) *error = QStringLiteral("The image is too large to embed."); return std::nullopt; }
    return Artwork{jpeg, "image/jpeg", image.width(), image.height()};
}

bool embedFile(const QString &path, const Artwork &art, QString *error) {
    if (!supportsFile(path)) { if (error) *error = QStringLiteral("Cover Flow cannot embed artwork in this format."); return false; }
#if TAGLIB_MAJOR_VERSION < 2
    Q_UNUSED(art);
    if (error) *error = QStringLiteral("This build’s TagLib is too old to embed artwork.");
    return false;
#else
    return writeCopy(path, error, nullptr, [&](const QString &copy, QString *message) -> std::optional<bool> {
        auto fail = [&](const char *m) -> std::optional<bool> { *message = QString::fromUtf8(m); return std::nullopt; };
        try {
            if (art.data.isEmpty() || art.data.size() >= 12 * 1024 * 1024) return fail("The artwork is empty or too large for an embedded tag.");
            const TagLib::ByteVector image(art.data.constData(), static_cast<unsigned int>(art.data.size()));
            TagLib::PropertyMap expected;
            {
                TagLib::FileRef ref(fileName(copy), false);
                if (ref.isNull() || !ref.file()->isValid()) return fail("The audio file is damaged or this format cannot store cover art.");
                if (ref.file()->readOnly()) return fail("The audio file is read-only.");
                if (auto *aiff = dynamic_cast<TagLib::RIFF::AIFF::File *>(ref.file())) carryAIFFText(aiff);
                const auto properties = ref.file()->properties();
                seedID3v2(ref.file(), properties);
                TagLib::List<TagLib::VariantMap> pictures;
                pictures.append({{"data", image}, {"mimeType", tl(art.mimeType)}, {"pictureType", TagLib::String("Front Cover")},
                                 {"width", art.width}, {"height", art.height}, {"colorDepth", 32}});
                // Keep labelled back covers/booklets; replace untyped and "Other" covers.
                for (const auto &picture : ref.file()->complexProperties("PICTURE")) {
                    const auto type = picture.value("pictureType").value<TagLib::String>();
                    if (!type.isEmpty() && type != "Front Cover" && type != "Other") pictures.append(picture);
                }
                if (!ref.file()->setComplexProperties("PICTURE", pictures)) return fail("This audio format cannot store cover art.");
                expected = ref.file()->properties();
                if (expected.size() != properties.size()) return fail("Existing metadata changed; the original file was kept.");
                for (const auto &[key, values] : properties)
                    if (expected.value(key) != values) return fail("Existing metadata changed; the original file was kept.");
                if (!saveFile(ref)) return fail("Couldn’t save the artwork tags.");
            }
            TagLib::FileRef check(fileName(copy), false);
            if (check.isNull() || !check.file()->isValid()) return fail("The updated file could not be verified.");
            if (check.file()->properties() != expected) return fail("Existing metadata changed; the original file was kept.");
            const auto saved = check.file()->complexProperties("PICTURE");
            if (saved.isEmpty() || saved.front().value("data").value<TagLib::ByteVector>() != image)
                return fail("The embedded artwork could not be verified.");
            return true;
        } catch (const std::exception &e) { return fail(e.what()); }
        catch (...) { return fail("Unexpected error writing artwork tags."); }
    });
#endif
}

bool writeTagsFile(const QString &path, const QHash<QString, QString> &fields, bool *changed, QString *error) {
    if (changed) *changed = false;
    if (!supportsFile(path)) { if (error) *error = QStringLiteral("Cover Flow can’t write tags in this format."); return false; }
    return writeCopy(path, error, changed, [&](const QString &copy, QString *message) -> std::optional<bool> {
        auto fail = [&](const char *m) -> std::optional<bool> { *message = QString::fromUtf8(m); return std::nullopt; };
        try {
            TagLib::PropertyMap expected;
            TagLib::StringList written;
            {
                TagLib::FileRef ref(fileName(copy), false);
                if (ref.isNull() || !ref.file()->isValid()) return fail("The audio file is damaged or this format cannot store tags.");
                if (ref.file()->readOnly()) return fail("The audio file is read-only.");
                if (auto *aiff = dynamic_cast<TagLib::RIFF::AIFF::File *>(ref.file())) carryAIFFText(aiff);
                auto properties = ref.file()->properties();
                seedID3v2(ref.file(), properties);
                QStringList keys = fields.keys();
                keys.sort();
                for (const QString &k : keys) {
                    const TagLib::String key = tl(k).upper();
                    const TagLib::String value = tl(fields.value(k)).stripWhiteSpace();
                    const TagLib::StringList current = properties.contains(key) ? properties[key] : TagLib::StringList();
                    if (value.isEmpty()) {
                        if (current.isEmpty()) continue;
                        properties.erase(key);
                    } else {
                        if (sameValue(key, current, value)) continue;
                        TagLib::String output = value;
                        if ((key == "TRACKNUMBER" || key == "DISCNUMBER") && !current.isEmpty() && value.find("/") < 0) {
                            const int slash = current.front().find("/");
                            if (slash >= 0) output += current.front().substr(slash);
                        }
                        properties.replace(key, TagLib::StringList(output));
                    }
                    written.append(key);
                }
                if (written.isEmpty()) return false;
                const auto rejected = ref.file()->setProperties(properties);
                for (const auto &key : written)
                    if (rejected.contains(key)) return fail("This audio format can’t store one of the changed details.");
                expected = ref.file()->properties();
                for (const auto &key : written) {
                    const TagLib::StringList want = properties.contains(key) ? properties[key] : TagLib::StringList();
                    const TagLib::StringList got = expected.contains(key) ? expected[key] : TagLib::StringList();
                    if (want != got) return fail("This audio format can’t store one of the changed details.");
                }
                if (!saveFile(ref)) return fail("Couldn’t save the tags.");
            }
            TagLib::FileRef check(fileName(copy), false);
            if (check.isNull() || !check.file()->isValid()) return fail("The updated file could not be verified.");
            const TagLib::PropertyMap after = check.file()->properties();
            for (const auto &key : written) {
                const TagLib::StringList want = expected.contains(key) ? expected[key] : TagLib::StringList();
                const TagLib::StringList got = after.contains(key) ? after[key] : TagLib::StringList();
                if (want != got) return fail("The saved tags could not be verified; the original file was kept.");
            }
            return true;
        } catch (const std::exception &e) { return fail(e.what()); }
        catch (...) { return fail("Unexpected error writing tags."); }
    });
}

Report embed(const Artwork &art, const QStringList &paths) {
    Report report;
    QSet<QString> seen;
    for (const QString &p : paths) {
        const QString canonical = QFileInfo(p).canonicalFilePath();
        if (seen.contains(canonical.isEmpty() ? p : canonical)) continue;
        seen.insert(canonical.isEmpty() ? p : canonical);
        QString error;
        if (embedFile(p, art, &error)) ++report.updated;
        else report.failures << QFileInfo(p).fileName() + ": " + error;
    }
    return report;
}

Report writeTags(const QVector<Change> &changes) {
    Report report;
    report.action = QStringLiteral("Changes saved to");
    for (const Change &c : changes) {
        if (c.fields.isEmpty()) continue;
        QString error;
        bool changed = false;
        if (writeTagsFile(c.path, c.fields, &changed, &error)) { if (changed) ++report.updated; else ++report.unchanged; }
        else report.failures << QFileInfo(c.path).fileName() + ": " + error;
    }
    return report;
}

QVector<Picture> readExtras(const QString &path) {
    QVector<Picture> out;
#if TAGLIB_MAJOR_VERSION >= 2
    try {
        TagLib::FileRef ref(fileName(path), false);
        if (ref.isNull() || !ref.file()->isValid()) return out;
        for (const auto &picture : ref.file()->complexProperties("PICTURE")) {
            if (out.size() >= 16) break;
            const auto type = picture.value("pictureType").value<TagLib::String>();
            const int kind = type == "Back Cover" ? 1 : type == "Media" ? 2 : type == "Leaflet Page" ? 3 : 0;
            if (!kind) continue;
            const auto data = picture.value("data").value<TagLib::ByteVector>();
            if (data.isEmpty() || data.size() >= 12 * 1024 * 1024) continue;
            out.append({kind, QByteArray(data.data(), int(data.size()))});
        }
    } catch (...) {}
#else
    Q_UNUSED(path);
#endif
    return out;
}

} // namespace TagWriter
