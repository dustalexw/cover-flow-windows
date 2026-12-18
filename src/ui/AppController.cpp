#include "AppController.h"
#include "AlbumModel.h"
#include "ArtworkImageProvider.h"
#include "audio/Player.h"
#include "audio/PlaybackEngine.h"
#include "core/Artwork.h"
#include "core/LibraryStore.h"
#include "core/DemoLibrary.h"
#include "core/MediaOrganizer.h"
#include "core/Palette.h"
#include "core/Paths.h"
#include "core/TagWriter.h"
#ifdef COVERFLOW_HAS_PROJECTM
#include "MilkDropWindow.h"
#endif

#include <QDateTime>
#include <QRegularExpression>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThreadPool>
#include <QtConcurrent>
#include <cmath>

AppController::AppController(LibraryStore *library, PlaybackEngine *engine, Player *player, ArtworkImageProvider *images, QObject *parent)
    : QObject(parent), m_library(library), m_engine(engine), m_player(player),
      m_images(images), m_filePool(new QThreadPool(this)) {
    m_filePool->setMaxThreadCount(1);
    // The image provider must know new albums before the model resets and covers ask for them.
    connect(library, &LibraryStore::changed, this, &AppController::syncImages);
    m_albums = new AlbumModel(library, this);
    // Last.fm: listening progress comes from the player.
    m_lastfm = new LastFmScrobbler(this);
    connect(player, &Player::trackStarted, this, [this](const QUuid &id) {
        const Track *t = m_library->track(id);
        m_lastfm->newPlayback(t ? std::optional<Track>(*t) : std::nullopt, t ? t->duration : m_player->duration(), m_player->position());
    });
    auto observe = [this] { if (m_player->hasTrack()) m_lastfm->observe(m_player->position(), m_player->duration(), m_player->isPlaying()); };
    connect(player, &Player::positionChanged, this, observe);
    connect(player, &Player::stateChanged, this, observe);
    connect(player, &Player::seeked, m_lastfm, &LastFmScrobbler::seek);
    loadAnalogSettings();
    connect(player, &Player::currentChanged, this, [this] {
        // A CD changing track on the same disc: the laser seeks.
        const QString track = m_player->currentTrackIdString();
        if (m_player->isPlaying() && playingMedia() == "cd" && m_cdLoadedAlbum == m_player->currentAlbumIdString()
            && !m_lastTrackForSeek.isEmpty() && track != m_lastTrackForSeek) ++m_cdSeeks;
        m_lastTrackForSeek = track;
        applyAnalog();
        emit mediaChanged();
    });
    connect(player, &Player::stateChanged, this, &AppController::onPlayStateForMedia);
    connect(player, &Player::positionChanged, this, [this] {
        // Side B, the next 8-track program, and the inner groove follow the album's progress.
        const QString media = playingMedia();
        if (media != "vinyl" && media != "cassette" && media != "eightTrack") return;
        const double side = std::round(albumProgress() * 20) / 20;
        if (side != m_lastSidePosition) { m_lastSidePosition = side; applyAnalog(); }
    });
    connect(player, &Player::seeked, this, [this] {
        if (m_player->isPlaying() && playingMedia() == "cd") { ++m_cdSeeks; applyAnalog(); }
    });
    connect(library, &LibraryStore::changed, this, &AppController::applyAnalog);
    applyAnalog();
    applyMediaOptions();
    connect(library, &LibraryStore::changed, this, &AppController::demoChanged);
    connect(library, &LibraryStore::changed, this, &AppController::queueItemsChanged);
    connect(library, &LibraryStore::importProgress, this, [this](int done, int total, const QString &current) {
        QString verb = "Importing", name = current;
        for (const char *v : {"Copying ", "Moving "})
            if (current.startsWith(QLatin1String(v))) { verb = QString(v).trimmed(); name = current.mid(int(strlen(v))); }
        m_importStatus = total > 0 ? QString("%1 %2 of %3 — %4").arg(verb).arg(done + 1).arg(total).arg(name) : current;
        emit importChanged();
    });
    connect(library, &LibraryStore::importFinished, this, [this](const QString &headline, const QString &details) {
        m_importStatus.clear();
        emit importChanged();
        const bool good = !headline.startsWith("No ") && !headline.startsWith("Nothing") && !headline.startsWith("An import");
        showBanner(headline, details, good ? "success" : "warning");
        if (browsedAlbumId().isEmpty() && m_albums->rowCount() > 0) setBrowsedAlbumId(m_albums->idAt(0));
    });
    connect(library, &LibraryStore::tracksRemoved, player, &Player::purge);
    connect(player, &Player::queueChanged, this, &AppController::queueItemsChanged);
    connect(player, &Player::currentChanged, this, &AppController::loadLyricsForCurrent);
    connect(player, &Player::currentChanged, this, &AppController::currentArtworkChanged);
    connect(library, &LibraryStore::changed, this, &AppController::currentArtworkChanged);
    connect(player, &Player::errorChanged, this, [this] {
        if (!m_player->errorMessage().isEmpty()) showBanner(m_player->errorMessage(), QString(), "error");
    });
    syncImages();
    loadLyricsForCurrent();
}

void AppController::syncImages() {
    QHash<QUuid, ArtworkImageProvider::Entry> entries;
    for (const Album &a : m_library->albums()) {
        ArtworkImageProvider::Entry e;
        e.artworkFile = a.artworkFile.value_or(QString());
        e.title = a.title; e.artist = a.artist; e.tintHex = a.tintHex.value_or(QString());
        e.artworkKey = a.artworkKey();
        if (const AlbumImage *back = a.backImage()) e.backFile = back->file;
        for (const AlbumImage &d : a.imagesOfKind("disc")) {
            const int n = std::clamp(d.disc.value_or(1), 1, 9);
            while (e.discFiles.size() < n) e.discFiles << QString();
            if (e.discFiles[n - 1].isEmpty()) e.discFiles[n - 1] = d.file;
        }
        for (const AlbumImage &b : a.imagesOfKind("booklet")) e.bookletFiles << b.file;
        for (const Track *t : m_library->tracksOf(a)) { e.trackTitles << t->title; e.trackDurations << t->duration; }
        entries.insert(a.id, e);
    }
    m_images->update(entries);
}

void AppController::setBrowsedAlbumId(const QString &id) {
    if (id == browsedAlbumId()) return;
    m_settings.setValue("browsedAlbum", id);
    emit browsedChanged();
}

bool AppController::importing() const { return m_library->isImporting() || m_generatingDemo; }

// ---------- keep media organized ----------

void AppController::applyMediaOptions() {
    m_library->setMediaOptions({keepOrganized(), MediaOrganizer::modeFromName(mediaImportMode()), mediaFolder()});
}
void AppController::setKeepOrganized(bool v) { m_settings.setValue("media.keepOrganized", v); applyMediaOptions(); emit settingsChanged(); }
void AppController::setMediaImportMode(const QString &mode) {
    m_settings.setValue("media.importMode", mode == "move" ? "move" : "copy");
    applyMediaOptions();
    emit settingsChanged();
}
QString AppController::mediaFolder() const {
    const QString stored = m_settings.value("media.folder").toString();
    return QDir::toNativeSeparators(stored.isEmpty() ? MediaOrganizer::defaultFolder() : stored);
}
bool AppController::mediaFolderIsDefault() const { return m_settings.value("media.folder").toString().isEmpty(); }
void AppController::setMediaFolder(const QUrl &folder) {
    const QString path = QDir::cleanPath(folder.toLocalFile());
    if (path.isEmpty()) return;
    if (path == QDir::cleanPath(MediaOrganizer::defaultFolder())) m_settings.remove("media.folder");
    else m_settings.setValue("media.folder", path);
    applyMediaOptions();
    emit settingsChanged();
}
void AppController::resetMediaFolder() { m_settings.remove("media.folder"); applyMediaOptions(); emit settingsChanged(); }
void AppController::revealFolder(const QString &path) {
    QDir().mkpath(path);
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}
void AppController::revealMediaFolder() { revealFolder(QDir::fromNativeSeparators(mediaFolder())); }
int AppController::tracksOutsideMediaFolder() const { return int(m_library->tracksOutsideMediaFolder().size()); }
void AppController::organizeExisting() {
    applyMediaOptions();
    m_library->organizeExisting();
    emit importChanged();
}

// ---------- demo collection & data ----------

bool AppController::hasDemo() const { return m_library->hasDemoContent(); }
void AppController::addDemoCollection() {
    if (m_generatingDemo || m_library->isImporting()) return;
    m_generatingDemo = true;
    m_importStatus = "Making the demo collection…";
    emit importChanged();
    auto *watcher = new QFutureWatcher<std::optional<QVector<DemoLibrary::Generated>>>(this);
    connect(watcher, &QFutureWatcher<std::optional<QVector<DemoLibrary::Generated>>>::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_generatingDemo = false;
        m_importStatus.clear();
        emit importChanged();
        const auto out = watcher->result();
        if (!out) { showBanner("The demo collection couldn’t be created.", QString(), "warning"); return; }
        QVector<Album> albums;
        QVector<Track> tracks;
        for (const DemoLibrary::Generated &g : *out) { albums.append(g.album); tracks += g.tracks; }
        m_library->addGenerated(albums, tracks);
        showBanner(QString("Added %1 demo albums.").arg(albums.size()), "Remove them any time in Settings › Media and Demo.", "success");
        if (!albums.isEmpty()) setBrowsedAlbumId(albums.first().id.toString(QUuid::WithoutBraces));
    });
    watcher->setFuture(QtConcurrent::run([] { return DemoLibrary::generate(Paths::ensure(Paths::dataDir() + "/Demo")); }));
}
void AppController::removeDemoCollection() { m_library->removeDemoContent(); }
QString AppController::dataFolder() const { return QDir::toNativeSeparators(Paths::dataDir()); }
void AppController::revealDataFolder() { revealFolder(Paths::dataDir()); }
void AppController::removeAll() { m_library->removeAll(); }

void AppController::showBanner(const QString &text, const QString &details, const QString &tone) {
    m_bannerText = text; m_bannerDetails = details; m_bannerTone = tone;
    const int serial = ++m_bannerSerial;
    emit bannerChanged();
    // success/warning 6 s (14 s with details), errors 9 s.
    const int ms = tone == "error" ? 9000 : details.isEmpty() ? 6000 : 14000;
    QTimer::singleShot(ms, this, [this, serial] { if (serial == m_bannerSerial) dismissBanner(); });
}

void AppController::dismissBanner() {
    m_bannerText.clear(); m_bannerDetails.clear();
    emit bannerChanged();
}

QString AppController::formatTime(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) seconds = 0;
    const int s = int(seconds);
    if (s >= 3600) return QString("%1:%2:%3").arg(s / 3600).arg((s / 60) % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
    return QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

// ---------- library ----------

void AppController::importUrls(const QList<QUrl> &urls) {
    QStringList paths;
    for (const QUrl &u : urls) if (u.isLocalFile()) paths << u.toLocalFile();
    if (!paths.isEmpty()) m_library->importPaths(paths);
    emit importChanged();
}

QVariantList AppController::albumTracks(const QString &albumId) const {
    QVariantList out;
    const Album *album = m_library->album(QUuid::fromString(albumId));
    if (!album) return out;
    const auto tracks = m_library->tracksOf(*album);
    QSet<int> discs;
    for (const Track *t : tracks) discs.insert(t->discNumber.value_or(1));
    int position = 0;
    for (const Track *t : tracks) {
        ++position;
        out.append(QVariantMap{
            {"trackId", t->id.toString(QUuid::WithoutBraces)},
            {"index", position - 1},
            {"number", t->trackNumber.value_or(position)},
            {"disc", t->discNumber.value_or(1)},
            {"multiDisc", discs.size() > 1},
            {"title", t->title},
            {"artist", t->artist},
            {"showArtist", Text::normalizedKey(t->artist) != Text::normalizedKey(album->artist)},
            {"duration", formatTime(t->duration)},
            {"seconds", t->duration},
            {"missing", !QFileInfo::exists(t->path)},
            {"path", QDir::toNativeSeparators(t->path)},
            {"isDemo", t->isDemo},
        });
    }
    return out;
}

QVariantMap AppController::albumInfo(const QString &albumId) const {
    const Album *a = m_library->album(QUuid::fromString(albumId));
    if (!a) return {};
    double total = 0;
    for (const Track *t : m_library->tracksOf(*a)) total += t->duration;
    QStringList meta;
    if (a->genre && *a->genre != "Demo") meta << *a->genre;
    if (a->year) meta << QString::number(*a->year);
    return {{"albumId", albumId}, {"title", a->title}, {"artist", a->artist}, {"year", a->year ? QString::number(*a->year) : QString()},
            {"genre", a->genre.value_or(QString())}, {"meta", meta.join(" · ")}, {"isDemo", a->isDemo},
            {"missingMetadata", a->missingMetadata}, {"hasArtwork", a->artworkFile.has_value()},
            {"artwork", QString("image://artwork/%1/%2").arg(albumId).arg(a->artworkVersion)},
            {"trackCount", int(a->trackIDs.size())},
            {"hasExtraImages", a->extraImages && !a->extraImages->isEmpty()},
            {"hasBooklet", !a->imagesOfKind("booklet").isEmpty()},
            {"discNumbers", [&] {
                QList<int> discs;
                for (const Track *t : m_library->tracksOf(*a)) if (!discs.contains(t->discNumber.value_or(1))) discs << t->discNumber.value_or(1);
                std::sort(discs.begin(), discs.end());
                QVariantList out;
                for (int d : discs) out << d;
                return out;
            }()},
            {"footer", QString("%1 %2, %3").arg(a->trackIDs.size()).arg(a->trackIDs.size() == 1 ? "song" : "songs", AlbumModel::formatLongDuration(total))}};
}

QVariantMap AppController::albumPalette(const QString &albumId) const {
    const Album *a = m_library->album(QUuid::fromString(albumId));
    if (!a) return {};
    Palette::AlbumPalette p = a->artworkFile
        ? Palette::extract(ArtworkStore::decode(*a->artworkFile, 720))
        : Palette::fallback(a->tintHex.value_or(QString()), a->title, a->artist);
    if (a->appearance)
        p = Palette::customized(p, a->appearance->backgroundHex.value_or(QString()), a->appearance->textHex.value_or(QString()),
                                a->appearance->accentHex.value_or(QString()));
    return {{"background", p.background}, {"foreground", p.foreground}, {"secondary", p.secondary}, {"accent", p.accent}, {"dark", p.isDark()}};
}

static AlbumAppearance appearanceFromMap(const QVariantMap &m, AlbumAppearance base = {}) {
    auto hex = [&](const char *key, std::optional<QString> &out) {
        if (!m.contains(key)) return;
        const QString v = m.value(key).toString().trimmed();
        out = QColor::isValidColorName(v) && !v.isEmpty() ? std::optional<QString>(QColor(v).name()) : std::nullopt;
    };
    hex("backgroundHex", base.backgroundHex);
    hex("textHex", base.textHex);
    hex("accentHex", base.accentHex);
    if (m.contains("sceneEnabled")) base.sceneEnabled = m.value("sceneEnabled").toBool();
    if (m.contains("sceneStrength")) base.sceneStrength = std::clamp(m.value("sceneStrength").toDouble(), 0.0, 1.0);
    if (m.contains("sceneVariation")) base.sceneVariation = std::max(0, m.value("sceneVariation").toInt());
    return base;
}

static Palette::AlbumPalette automaticPalette(const Album &a) {
    return a.artworkFile ? Palette::extract(ArtworkStore::decode(*a.artworkFile, 720))
                         : Palette::fallback(a.tintHex.value_or(QString()), a.title, a.artist);
}

QVariantMap AppController::albumAppearance(const QString &albumId) const {
    const Album *a = m_library->album(QUuid::fromString(albumId));
    if (!a) return {};
    const AlbumAppearance ap = a->appearance.value_or(AlbumAppearance());
    const Palette::AlbumPalette automatic = automaticPalette(*a);
    return {{"backgroundHex", ap.backgroundHex.value_or(QString())}, {"textHex", ap.textHex.value_or(QString())},
            {"accentHex", ap.accentHex.value_or(QString())}, {"sceneEnabled", ap.sceneEnabled},
            {"sceneStrength", ap.sceneStrength}, {"sceneVariation", ap.sceneVariation},
            {"hasArtwork", bool(a->artworkFile)},
            {"automatic", QVariantMap{{"background", automatic.background.name()}, {"text", automatic.foreground.name()},
                                      {"accent", automatic.accent.name()}}}};
}

void AppController::setAlbumAppearance(const QString &albumId, const QVariantMap &appearance) {
    const QUuid id = QUuid::fromString(albumId);
    const Album *a = m_library->album(id);
    if (!a) return;
    m_library->setAppearance(id, appearance.isEmpty() ? std::nullopt
                                                      : std::optional<AlbumAppearance>(appearanceFromMap(appearance, a->appearance.value_or(AlbumAppearance()))));
}

QVariantMap AppController::draftPalette(const QString &albumId, const QVariantMap &draft) const {
    const Album *a = m_library->album(QUuid::fromString(albumId));
    if (!a) return {};
    const AlbumAppearance ap = appearanceFromMap(draft, a->appearance.value_or(AlbumAppearance()));
    const Palette::AlbumPalette p = Palette::customized(automaticPalette(*a), ap.backgroundHex.value_or(QString()),
                                                        ap.textHex.value_or(QString()), ap.accentHex.value_or(QString()));
    return {{"background", p.background}, {"foreground", p.foreground}, {"secondary", p.secondary}, {"accent", p.accent}, {"dark", p.isDark()}};
}

QString AppController::sceneSource(const QString &albumId, const QVariantMap &draft) const {
    const Album *a = m_library->album(QUuid::fromString(albumId));
    if (!a || !a->artworkFile) return {};
    const AlbumAppearance ap = appearanceFromMap(draft, a->appearance.value_or(AlbumAppearance()));
    if (!ap.sceneEnabled) return {};
    const Palette::AlbumPalette p = Palette::customized(automaticPalette(*a), ap.backgroundHex.value_or(QString()),
                                                        ap.textHex.value_or(QString()), ap.accentHex.value_or(QString()));
    auto hex = [](const QColor &c) { return c.name().mid(1); };
    return QString("image://artwork/scene/%1/%2/%3/%4/%5/%6/%7/%8")
        .arg(a->id.toString(QUuid::WithoutBraces), QString::number(a->artworkVersion), QString::number(ap.sceneVariation),
             QString::number(std::lround(ap.strength() * 100)), hex(p.background), hex(p.foreground), hex(p.secondary))
        .arg(hex(p.accent));
}

QString AppController::backdropTint(const QString &albumId, bool dark) const {
    const Album *a = m_library->album(QUuid::fromString(albumId));
    if (!a) return {};
    const QColor base = a->tintHex ? QColor(*a->tintHex) : ArtworkStore::placeholderColor(a->title, a->artist);
    return Palette::themeTint(base, dark).name();
}

void AppController::removeAlbums(const QStringList &albumIds) {
    QVector<QUuid> ids;
    for (const QString &s : albumIds) ids.append(QUuid::fromString(s));
    m_library->removeAlbums(ids);
}

void AppController::removeTrack(const QString &trackId) { m_library->removeTracks({QUuid::fromString(trackId)}); }

void AppController::revealTrack(const QString &trackId) {
    const Track *t = m_library->track(QUuid::fromString(trackId));
    if (!t) return;
#ifdef Q_OS_WIN
    QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(t->path)});
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(t->path).absolutePath()));
#endif
}

void AppController::replaceArtwork(const QString &albumId, const QUrl &file) {
    QFile f(file.toLocalFile());
    if (!f.open(QIODevice::ReadOnly)) { showBanner("That image couldn’t be opened.", QString(), "warning"); return; }
    QString error;
    const QByteArray data = f.readAll();
    if (!m_library->setArtwork(QUuid::fromString(albumId), data, &error)) showBanner(error, QString(), "warning");
    else { emit artworkSaved(); embedArtwork(QUuid::fromString(albumId), data); }
}

void AppController::chooseExtraArtwork(const QString &albumId, const QString &kind, int disc, const QUrl &file) {
    QFile f(file.toLocalFile());
    if (!f.open(QIODevice::ReadOnly)) { showBanner("That image couldn’t be opened.", QString(), "warning"); return; }
    QString error;
    const std::optional<int> number = kind == "disc" ? std::optional<int>(std::max(1, disc)) : std::nullopt;
    if (!m_library->addExtraImage(QUuid::fromString(albumId), kind, number, f.readAll(), &error))
        showBanner(error.isEmpty() ? QStringLiteral("That image couldn’t be used.") : error, QString(), "warning");
    else emit artworkSaved();
}

void AppController::chooseBookletPages(const QString &albumId, const QList<QUrl> &files) {
    QStringList paths;
    for (const QUrl &u : files) paths << u.toLocalFile();
    std::sort(paths.begin(), paths.end(), [](const QString &a, const QString &b) {
        return Text::naturalCompare(QFileInfo(a).fileName(), QFileInfo(b).fileName()) < 0;
    });
    const QUuid id = QUuid::fromString(albumId);
    m_library->removeExtraImages(id, "booklet");
    int page = 0, failed = 0;
    for (const QString &p : paths) {
        QFile f(p);
        if (f.open(QIODevice::ReadOnly) && m_library->addExtraImage(id, "booklet", page + 1, f.readAll())) ++page;
        else ++failed;
    }
    if (failed) showBanner(QString("%1 of the pages couldn’t be used.").arg(failed), QString(), "warning");
    else if (page) showBanner(QString("Added a %1-page booklet.").arg(page), "Open the case in Cover Flow (turning style: Open Like a Jewel Case) to see it.", "success");
}

void AppController::removeExtraArtwork(const QString &albumId) { m_library->removeExtraImages(QUuid::fromString(albumId)); }

bool AppController::canEmbedArtwork() const { return TagWriter::canEmbedArtwork(); }

void AppController::runFileJob(std::function<QString()> job) {
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        watcher->deleteLater();
        const QString summary = watcher->result();
        if (summary.isEmpty()) return;
        const int split = summary.indexOf('\n');
        const QString head = split < 0 ? summary : summary.left(split);
        const QString details = split < 0 ? QString() : summary.mid(split + 1);
        showBanner(head, details, details.isEmpty() ? "success" : "warning");
    });
    watcher->setFuture(QtConcurrent::run(m_filePool, std::move(job)));
}

static QString reportText(const TagWriter::Report &r) {
    QString s = r.summary();
    if (!r.failures.isEmpty()) {
        QStringList shown = r.failures.mid(0, 3);
        s += "\n" + shown.join("; ") + (r.failures.size() > 3 ? QString(" and %1 more").arg(r.failures.size() - 3) : QString());
    }
    return s;
}

void AppController::embedArtwork(const QUuid &albumID, const QByteArray &data) {
    const Album *a = m_library->album(albumID);
    if (!a || !TagWriter::canEmbedArtwork()) return;
    QStringList files;
    for (const Track *t : m_library->tracksOf(*a)) if (!t->isDemo) files << t->path;
    if (files.isEmpty()) return;
    runFileJob([data, files] {
        QString error;
        const auto art = TagWriter::prepare(data, &error);
        if (!art) return "Artwork wasn’t embedded: " + error;
        return reportText(TagWriter::embed(*art, files));
    });
}

void AppController::removeArtwork(const QString &albumId) { m_library->removeArtwork(QUuid::fromString(albumId)); }

namespace {
const QSet<QString> placeholderNames = {"Unknown Artist", "Unknown Album"};
// A tag change: the new value, or a removal when the user cleared it. Placeholders aren't written.
void putField(QHash<QString, QString> &fields, const QString &key, const QString &now, const QString &was) {
    const QString value = now.trimmed();
    if (value.isEmpty()) { if (!was.trimmed().isEmpty()) fields.insert(key, QString()); }
    else if (!placeholderNames.contains(value)) fields.insert(key, value);
}
QString num(const std::optional<int> &v) { return v ? QString::number(*v) : QString(); }
std::optional<int> positive(const QString &s) {
    bool ok = false;
    const int v = s.trimmed().toInt(&ok);
    return ok && v > 0 ? std::optional<int>(v) : std::nullopt;
}
}

void AppController::updateAlbumInfo(const QString &albumId, const QString &title, const QString &artist, const QString &year, const QString &genre, int saveToFiles) {
    const Album *a = m_library->album(QUuid::fromString(albumId));
    if (!a) return;
    const Album before = *a;
    QHash<QUuid, QString> oldArtists;
    for (const Track *t : m_library->tracksOf(*a)) oldArtists.insert(t->id, t->artist);
    m_library->updateAlbumInfo(a->id, title.trimmed().isEmpty() ? a->title : title, artist.trimmed().isEmpty() ? a->artist : artist,
                               positive(year), genre.trimmed().isEmpty() ? std::nullopt : std::optional<QString>(genre.trimmed()));
    const bool write = saveToFiles < 0 ? writeEditsToFiles() : saveToFiles > 0;
    const Album *after = m_library->album(before.id);
    if (!write || !after) return;
    // Album-wide fields only when changed (tracks may keep their own years and genres).
    QVector<TagWriter::Change> changes;
    for (const Track *t : m_library->tracksOf(*after)) {
        if (t->isDemo) continue;
        QHash<QString, QString> f;
        if (after->title != before.title) putField(f, "ALBUM", after->title, before.title);
        if (after->artist != before.artist) putField(f, "ALBUMARTIST", after->artist, before.artist);
        if (after->year != before.year) putField(f, "DATE", num(after->year), num(before.year));
        if (after->genre != before.genre) putField(f, "GENRE", after->genre.value_or(QString()), before.genre.value_or(QString()));
        if (t->artist != oldArtists.value(t->id)) putField(f, "ARTIST", t->artist, oldArtists.value(t->id));
        if (!f.isEmpty()) changes.append({t->path, f});
    }
    if (!changes.isEmpty()) runFileJob([changes] { return reportText(TagWriter::writeTags(changes)); });
}

QVariantMap AppController::trackInfo(const QString &trackId) const {
    const Track *t = m_library->track(QUuid::fromString(trackId));
    if (!t) return {};
    return {{"trackId", trackId}, {"title", t->title}, {"artist", t->artist}, {"trackNumber", num(t->trackNumber)},
            {"discNumber", num(t->discNumber)}, {"year", num(t->year)}, {"genre", t->genre.value_or(QString())},
            {"path", QDir::toNativeSeparators(t->path)}, {"isDemo", t->isDemo}, {"canWrite", !t->isDemo && TagWriter::supportsFile(t->path)}};
}

void AppController::updateTrackInfo(const QString &trackId, const QString &title, const QString &artist, const QString &trackNumber,
                                    const QString &discNumber, const QString &year, const QString &genre, int saveToFiles) {
    const Track *t = m_library->track(QUuid::fromString(trackId));
    if (!t) return;
    const Track old = *t;
    m_library->updateTrackInfo(old.id, title, artist, positive(trackNumber), positive(discNumber), positive(year),
                               genre.trimmed().isEmpty() ? std::nullopt : std::optional<QString>(genre.trimmed()));
    const bool write = saveToFiles < 0 ? writeEditsToFiles() : saveToFiles > 0;
    const Track *now = m_library->track(old.id);
    if (!write || !now || now->isDemo) return;
    QHash<QString, QString> f;
    putField(f, "TITLE", now->title, old.title);
    putField(f, "ARTIST", now->artist, old.artist);
    putField(f, "TRACKNUMBER", num(now->trackNumber), num(old.trackNumber));
    putField(f, "DISCNUMBER", num(now->discNumber), num(old.discNumber));
    putField(f, "DATE", num(now->year), num(old.year));
    putField(f, "GENRE", now->genre.value_or(QString()), old.genre.value_or(QString()));
    const QVector<TagWriter::Change> changes{{now->path, f}};
    runFileJob([changes] { return reportText(TagWriter::writeTags(changes)); });
}

// ---------- playback ----------

QVector<QUuid> AppController::tracksForAlbums(const QStringList &albumIds) const {
    QVector<QUuid> out;
    for (const QString &id : orderedSelection(albumIds))
        if (const Album *a = m_library->album(QUuid::fromString(id))) out += a->trackIDs;
    return out;
}

QStringList AppController::orderedSelection(const QStringList &albumIds) const {
    // Selected albums in the displayed order.
    const QSet<QString> wanted(albumIds.begin(), albumIds.end());
    QStringList out;
    for (const QUuid &id : m_albums->orderedIds()) {
        const QString s = id.toString(QUuid::WithoutBraces);
        if (wanted.contains(s)) out << s;
    }
    return out;
}

void AppController::playAlbum(const QString &albumId, int startIndex, bool shuffle) {
    m_player->playAlbum(QUuid::fromString(albumId), shuffle ? std::nullopt : std::optional<int>(startIndex), shuffle ? std::optional<bool>(true) : std::nullopt);
}

void AppController::toggleAlbum(const QString &albumId) {
    if (m_player->currentAlbumIdString() == albumId) m_player->togglePlayPause();
    else playAlbum(albumId);
}

void AppController::playAlbums(const QStringList &ids) { const auto t = tracksForAlbums(ids); if (!t.isEmpty()) m_player->setQueue(t, 0, true); }
void AppController::playNextAlbums(const QStringList &ids) { m_player->playNext(tracksForAlbums(ids)); }
void AppController::addAlbumsToQueue(const QStringList &ids) { m_player->addToQueue(tracksForAlbums(ids)); }
void AppController::playTrackNext(const QString &id) { m_player->playNext({QUuid::fromString(id)}); }
void AppController::addTrackToQueue(const QString &id) { m_player->addToQueue({QUuid::fromString(id)}); }

QVariantList AppController::queueItems() const {
    QVariantList out;
    const auto &q = m_player->queue();
    for (int i = 0; i < q.size(); ++i) {
        const Track *t = m_library->track(q[i]);
        if (!t) continue;
        QString albumId;
        int version = 0;
        for (const Album &a : m_library->albums()) if (a.trackIDs.contains(t->id)) { albumId = a.id.toString(QUuid::WithoutBraces); version = a.artworkVersion; break; }
        out.append(QVariantMap{{"queueIndex", i}, {"trackId", t->id.toString(QUuid::WithoutBraces)}, {"title", t->title},
                               {"artist", t->artist}, {"duration", formatTime(t->duration)},
                               {"artwork", QString("image://artwork/%1/%2").arg(albumId).arg(version)}});
    }
    return out;
}

QString AppController::currentArtwork() const {
    const QString id = m_player->currentAlbumIdString();
    const Album *a = m_library->album(QUuid::fromString(id));
    return a ? QString("image://artwork/%1/%2").arg(id).arg(a->artworkVersion) : QString();
}

// ---------- lyrics ----------

QVariantList AppController::lyricLines() const {
    QVariantList out;
    for (const LyricCue &c : m_lyrics.cues)
        out.append(QVariantMap{{"text", c.text.isEmpty() ? QStringLiteral("♪") : c.text}, {"time", m_lyrics.playbackTime(c)}});
    return out;
}

double AppController::lyricsSeekTime(int cue) const {
    return cue >= 0 && cue < m_lyrics.cues.size() ? m_lyrics.playbackTime(m_lyrics.cues[cue]) : 0;
}

void AppController::loadLyricsForCurrent() {
    const auto id = m_player->currentTrackID();
    if (id && *id == m_lyricsTrack) return;
    m_lyricsTrack = id.value_or(QUuid());
    reloadLyrics();
}

void AppController::reloadLyrics() {
    m_lyrics = {};
    m_lyricsSource.clear();
    m_lyricsError.clear();
    if (const Track *t = m_library->track(m_lyricsTrack)) {
        QString error;
        if (auto found = LyricsStore::find(t->id, t->path, &error)) {
            m_lyrics = found->document;
            m_lyricsSource = found->imported ? QStringLiteral("Saved lyrics") : QFileInfo(found->sourcePath).fileName();
        } else {
            m_lyricsError = error;
        }
    }
    emit lyricsChanged();
}

QString AppController::currentTrackFolder() const {
    const Track *t = m_library->track(m_lyricsTrack);
    return t ? QUrl::fromLocalFile(QFileInfo(t->path).absolutePath()).toString() : QString();
}

void AppController::importLyricsFile(const QUrl &file) {
    if (m_lyricsTrack.isNull()) return;
    QString error;
    if (LyricsStore::importFile(file.toLocalFile(), m_lyricsTrack, &error)) reloadLyrics();
    else showBanner(error, QString(), "warning");
}

void AppController::searchLyrics(const QString &title, const QString &artist) {
    const Track *t = m_library->track(m_lyricsTrack);
    m_lyricSearchTrack = m_lyricsTrack;
    m_lookupBusy = true;
    m_lookupMessage = QStringLiteral("Searching…");
    m_lyricMatches.clear();
    const int serial = ++m_lookupSerial;
    emit lookupChanged();
    m_lookup.lyrics(title, artist, t ? t->duration : 0, [this, serial](QVector<LyricMatch> matches, QString error) {
        if (serial != m_lookupSerial) return;
        m_lookupBusy = false;
        m_lyricMatches = matches;
        m_lookupMessage = error;
        emit lookupChanged();
    });
}

QVariantList AppController::lyricResults() const {
    QVariantList out;
    for (const LyricMatch &m : m_lyricMatches)
        out.append(QVariantMap{{"track", m.trackName}, {"detail", m.artistName + (m.albumName.isEmpty() ? QString() : " · " + m.albumName)},
                               {"info", formatTime(m.duration) + " · " + (m.isSynced() ? "Synced LRC" : "Plain lyrics")},
                               {"synced", m.isSynced()}});
    return out;
}

QString AppController::lyricPreview(int index) const {
    if (index < 0 || index >= m_lyricMatches.size()) return {};
    const LyricsDocument doc = LyricsDocument::parse(m_lyricMatches[index].text());
    if (!doc.isSynced()) return doc.plainText;
    QStringList lines;
    for (int i = 0; i < doc.cues.size() && i < 8; ++i) lines << QString("%1  %2").arg(formatTime(doc.cues[i].time), doc.cues[i].text);
    return lines.join('\n');
}

void AppController::useLyricResult(int index) {
    if (index < 0 || index >= m_lyricMatches.size() || m_lyricSearchTrack.isNull()) return;
    QString error;
    if (LyricsStore::importText(m_lyricMatches[index].text(), m_lyricSearchTrack, &error)) {
        if (m_lyricSearchTrack == m_lyricsTrack) reloadLyrics();
        emit lyricsSaved();
    } else {
        m_lookupMessage = error;
        emit lookupChanged();
    }
}

// ---------- artwork lookup ----------

void AppController::searchArtwork(const QString &title, const QString &artist) {
    m_lookupBusy = true;
    m_lookupMessage = QStringLiteral("Searching…");
    m_artworkMatches.clear();
    m_artworkPreview.clear(); m_artworkData.clear();
    const int serial = ++m_lookupSerial;
    emit lookupChanged();
    m_lookup.artwork(title, artist, [this, serial](QVector<ArtworkMatch> matches, QString error) {
        if (serial != m_lookupSerial) return;
        m_lookupBusy = false;
        m_artworkMatches = matches;
        m_lookupMessage = error;
        emit lookupChanged();
    });
}

QVariantList AppController::artworkResults() const {
    QVariantList out;
    for (const ArtworkMatch &m : m_artworkMatches) out.append(QVariantMap{{"title", m.title}, {"artist", m.artist}, {"year", m.year}});
    return out;
}

void AppController::previewArtwork(int index) {
    if (index < 0 || index >= m_artworkMatches.size()) return;
    m_lookupBusy = true;
    m_lookupMessage = QStringLiteral("Loading cover…");
    m_artworkPreview.clear(); m_artworkData.clear();
    const int serial = ++m_lookupSerial;
    emit lookupChanged();
    m_lookup.cover(m_artworkMatches[index].id, [this, serial](QByteArray data, QString error) {
        if (serial != m_lookupSerial) return;
        m_lookupBusy = false;
        m_lookupMessage = error;
        if (error.isEmpty()) {
            m_artworkData = data;
            m_artworkPreview = "data:image/jpeg;base64," + QString::fromLatin1(data.toBase64());
        }
        emit lookupChanged();
    });
}

void AppController::useArtworkPreview(const QString &albumId) {
    if (m_artworkData.isEmpty()) return;
    QString error;
    if (m_library->setArtwork(QUuid::fromString(albumId), m_artworkData, &error)) { emit artworkSaved(); embedArtwork(QUuid::fromString(albumId), m_artworkData); }
    else { m_lookupMessage = error; emit lookupChanged(); }
}

QVariantList AppController::artCandidates() const {
    QVariantList out;
    for (int i = 0; i < m_artCandidates.size(); ++i) {
        const ArtCandidate &c = m_artCandidates[i];
        out.append(QVariantMap{{"index", i}, {"kind", c.kind}, {"disc", c.disc ? QVariant(*c.disc) : QVariant()},
                               {"preview", (c.previewUrl.isEmpty() ? c.url : c.previewUrl).toString()},
                               {"source", c.source}, {"note", c.note}});
    }
    return out;
}

void AppController::loadArtCandidates(int resultIndex) {
    if (resultIndex < 0 || resultIndex >= m_artworkMatches.size()) return;
    m_lookupBusy = true;
    m_lookupMessage = QStringLiteral("Looking for covers, back covers, disc art and booklets…");
    m_artCandidates.clear();
    const int serial = ++m_lookupSerial;
    emit lookupChanged();
    m_lookup.artCandidates(m_artworkMatches[resultIndex], m_settings.value("artwork.fanartKey").toString(),
                           [this, serial](QVector<ArtCandidate> found) {
        if (serial != m_lookupSerial) return;
        m_lookupBusy = false;
        m_artCandidates = found;
        m_lookupMessage = found.isEmpty() ? QStringLiteral("No artwork is available for this album. Try another result.") : QString();
        emit lookupChanged();
    });
}

void AppController::applyCandidates(const QUuid &albumID, QVector<ArtCandidate> queue, int saved) {
    if (queue.isEmpty()) {
        m_lookupBusy = false;
        m_lookupMessage = saved > 0 ? QString("Saved %1.").arg(saved == 1 ? QStringLiteral("1 image") : QString("%1 images").arg(saved)) : m_lookupMessage;
        emit lookupChanged();
        if (saved > 0) emit artworkSaved();
        return;
    }
    const ArtCandidate c = queue.takeFirst();
    const int serial = m_lookupSerial;
    m_lookup.image(c.url, [this, albumID, c, queue, saved, serial](QByteArray data, QString error) mutable {
        if (serial != m_lookupSerial) return;
        if (!error.isEmpty()) { m_lookupMessage = error; return applyCandidates(albumID, queue, saved); }
        QString problem;
        bool ok;
        if (c.kind == "front") {
            ok = m_library->setArtwork(albumID, data, &problem);
            if (ok) embedArtwork(albumID, data);
        } else {
            ok = m_library->addExtraImage(albumID, c.kind, c.disc, data, &problem);
        }
        if (!ok) m_lookupMessage = problem;
        applyCandidates(albumID, queue, saved + (ok ? 1 : 0));
    });
}

void AppController::useArtCandidate(const QString &albumId, int candidate) {
    if (candidate < 0 || candidate >= m_artCandidates.size()) return;
    m_lookupBusy = true;
    m_lookupMessage = QStringLiteral("Downloading…");
    emit lookupChanged();
    applyCandidates(QUuid::fromString(albumId), {m_artCandidates[candidate]}, 0);
}

void AppController::useSuggestedArt(const QString &albumId, bool includeFront) {
    const auto picks = MusicLookupClient::defaultChoices(m_artCandidates);
    QVector<ArtCandidate> queue;
    if (includeFront && picks.front) queue << *picks.front;
    if (picks.back) queue << *picks.back;
    for (const ArtCandidate &d : picks.discs) queue << d;
    if (queue.isEmpty()) { m_lookupMessage = QStringLiteral("Nothing to add for this album."); emit lookupChanged(); return; }
    m_lookupBusy = true;
    m_lookupMessage = QString("Downloading %1 images…").arg(queue.size());
    emit lookupChanged();
    applyCandidates(QUuid::fromString(albumId), queue, 0);
}

void AppController::useBooklet(const QString &albumId, int candidate) {
    if (candidate < 0 || candidate >= m_artCandidates.size()) return;
    const QString edition = m_artCandidates[candidate].note;
    QVector<ArtCandidate> pages;
    for (const ArtCandidate &c : m_artCandidates) if (c.kind == "booklet" && c.note == edition) pages << c;
    if (pages.isEmpty()) return;
    // A new booklet replaces the old one's pages beyond its length.
    const QUuid id = QUuid::fromString(albumId);
    if (const Album *a = m_library->album(id); a && a->extraImages) {
        bool hasOld = false;
        for (const AlbumImage &i : *a->extraImages) if (i.kind == "booklet" && i.disc.value_or(1) > pages.size()) hasOld = true;
        if (hasOld) m_library->removeExtraImages(id, "booklet");
    }
    m_lookupBusy = true;
    m_lookupMessage = QString("Downloading %1 booklet pages…").arg(pages.size());
    emit lookupChanged();
    applyCandidates(id, pages, 0);
}

void AppController::clearLookup() {
    ++m_lookupSerial;
    m_lookupBusy = false;
    m_lookupMessage.clear();
    m_lyricMatches.clear(); m_artworkMatches.clear(); m_artworkData.clear(); m_artworkPreview.clear(); m_artCandidates.clear();
    emit lookupChanged();
}

// ---------- vinyl and cassette ----------

void AppController::setSetting(const QString &key, const QVariant &value) {
    m_settings.setValue(key, value);
    if (key.startsWith("analog.") || key.startsWith("coverFlip.") || key.startsWith("coverFlow.")) {
        ++m_mediaRevision;
        if (key.startsWith("analog.")) loadAnalogSettings();
        applyAnalog();
        emit mediaChanged();
    }
}

static QJsonObject albumMediaMap(const QSettings &s) {
    return QJsonDocument::fromJson(s.value("analog.albumMedia", "{}").toString().toUtf8()).object();
}

QString AppController::albumMediaOverride(const QString &albumId) const {
    return albumMediaMap(m_settings).value(QUuid::fromString(albumId).toString(QUuid::WithoutBraces).toUpper()).toString();
}

void AppController::setAlbumMedia(const QString &albumId, const QString &media) {
    QJsonObject map = albumMediaMap(m_settings);
    const QString key = QUuid::fromString(albumId).toString(QUuid::WithoutBraces).toUpper();
    if (media.isEmpty()) map.remove(key); else map[key] = media;
    setSetting("analog.albumMedia", QString::fromUtf8(QJsonDocument(map).toJson(QJsonDocument::Compact)));
}

QString AppController::mediaFor(const QString &albumId) const {
    const Album *a = m_library->album(QUuid::fromString(albumId));
    QString chosen = albumMediaOverride(albumId);
    if (chosen.isEmpty()) chosen = m_settings.value("analog.media", "cd").toString();
    if (chosen == "auto") return a ? AlbumModel::automaticMedia(a->year, a->genre) : QStringLiteral("cd");
    return chosen == "vinyl" || chosen == "cassette" || chosen == "eightTrack" ? chosen : QStringLiteral("cd");
}

void AppController::loadAnalogSettings() {
    AnalogFX::Settings d, &s = m_analogSettings;
    s = d;
    auto number = [&](const char *key, double fallback) {
        bool ok = false;
        const double v = m_settings.value(key, fallback).toDouble(&ok);
        return ok && std::isfinite(v) ? v : fallback;
    };
    auto flag = [&](const char *key, bool fallback) {
        const QVariant v = m_settings.value(key, fallback);
        return v.typeId() == QMetaType::QString ? v.toString() == "true" : v.toBool();
    };
    auto text = [&](const char *key, const char *fallback) { return m_settings.value(key, fallback).toString(); };
    s.enabled = flag("analog.fx.enabled", true);
    s.surfaceNoise = number("analog.vinyl.surfaceNoise", d.surfaceNoise);
    s.dust = number("analog.vinyl.dust", d.dust);
    s.speed = text("analog.vinyl.speed", "33").toStdString();
    s.hiss = number("analog.cassette.hiss", d.hiss);
    const QString tape = text("analog.cassette.tapeType", "typeI");
    s.tapeType = tape == "typeII" ? AnalogFX::TapeType::TypeII : tape == "typeIV" ? AnalogFX::TapeType::TypeIV : AnalogFX::TapeType::TypeI;
    s.wowFlutter = number("analog.cassette.wowFlutter", d.wowFlutter);
    s.autoMute = flag("analog.autoMute", true);
    s.fadeSeconds = number("analog.fadeSeconds", d.fadeSeconds);
    s.rumble = number("analog.vinyl.rumble", d.rumble);
    s.crackle = number("analog.vinyl.crackle", d.crackle);
    s.warp = number("analog.vinyl.warp", d.warp);
    s.grooveWear = number("analog.vinyl.grooveWear", d.grooveWear);
    s.stereoWidth = number("analog.vinyl.stereoWidth", d.stereoWidth);
    const QString cart = text("analog.vinyl.cartridge", "movingMagnet");
    s.cartridge = cart == "movingCoil" ? AnalogFX::Cartridge::MovingCoil : cart == "ceramic" ? AnalogFX::Cartridge::Ceramic : AnalogFX::Cartridge::MovingMagnet;
    s.needleDrop = flag("analog.vinyl.needleDrop", true);
    s.flutter = number("analog.cassette.flutter", d.flutter);
    s.saturation = number("analog.cassette.saturation", d.saturation);
    s.dropouts = number("analog.cassette.dropouts", d.dropouts);
    s.azimuth = number("analog.cassette.azimuth", d.azimuth);
    s.tapeAge = number("analog.cassette.tapeAge", d.tapeAge);
    s.printThrough = number("analog.cassette.printThrough", d.printThrough);
    const QString nr = text("analog.cassette.noiseReduction", "off");
    s.noiseReduction = nr == "dolbyB" ? AnalogFX::NoiseReduction::DolbyB : nr == "dolbyC" ? AnalogFX::NoiseReduction::DolbyC : AnalogFX::NoiseReduction::Off;
    s.hum = number("analog.hum", d.hum);
    s.humFrequency = text("analog.humFrequency", "60") == "50" ? 50 : 60;
    s.intensity = number("analog.intensity", d.intensity);
    s.autoSpeed = flag("analog.vinyl.autoSpeed", true);
    s.pitch = number("analog.pitch", 0);
    s.pitchRange = number("analog.pitchRange", 8) / 100;
    s.motor = flag("analog.motor", true);
    s.motorSeconds = number("analog.motorSeconds", d.motorSeconds);
    s.innerGroove = number("analog.vinyl.innerGroove", d.innerGroove);
    s.runout = flag("analog.vinyl.runout", true);
    s.transportNoise = number("analog.cassette.transportNoise", d.transportNoise);
    s.autoReverse = flag("analog.cassette.autoReverse", true);
    s.eightHiss = number("analog.eight.hiss", d.eightHiss);
    s.eightWow = number("analog.eight.wowFlutter", d.eightWow);
    s.crosstalk = number("analog.eight.crosstalk", d.crosstalk);
    s.trackWander = number("analog.eight.trackWander", d.trackWander);
    s.squeal = number("analog.eight.squeal", d.squeal);
    s.programChange = flag("analog.eight.programChange", true);
    s.cdEnabled = flag("analog.cd.enabled", true);
    s.cdDrive = number("analog.cd.drive", d.cdDrive);
    s.cdScratches = number("analog.cd.scratches", d.cdScratches);
    s.cdAntiSkip = flag("analog.cd.antiSkip", false);
    const QString conv = text("analog.cd.converter", "modern");
    s.cdConverter = conv == "early" ? AnalogFX::CDConverter::Early : conv == "philips14" ? AnalogFX::CDConverter::Philips14 : AnalogFX::CDConverter::Modern;
    s.cdMegaBass = flag("analog.cd.megaBass", false);
    s.cdPreEmphasis = flag("analog.cd.preEmphasis", false);
    s.cdMechanics = flag("analog.cd.mechanics", true);
}

QString AppController::recordSpeed(const QString &albumId) const {
    const Album *a = m_library->album(QUuid::fromString(albumId));
    if (!a) return QStringLiteral("33");
    if (a->genre) {
        static const QRegularExpression split(QStringLiteral("[^\\p{L}\\p{N}]+"));
        const QStringList words = a->genre->toLower().split(split, Qt::SkipEmptyParts);
        for (const char *w : {"78", "78rpm", "shellac"}) if (words.contains(QLatin1String(w))) return QStringLiteral("78");
        for (const char *w : {"45", "45rpm", "single", "7inch"}) if (words.contains(QLatin1String(w))) return QStringLiteral("45");
    }
    return !a->trackIDs.isEmpty() && a->trackIDs.size() <= 4 ? QStringLiteral("45") : QStringLiteral("33");
}

double AppController::transportRate() const { return m_engine->analog().transportRate; }

static const std::vector<AnalogFX::Preset> &presetsFor(const QString &kind) {
    return kind == "vinyl" ? AnalogFX::vinylConditions() : kind == "cassette" ? AnalogFX::cassetteConditions() : AnalogFX::cdConditions();
}

QVariantList AppController::analogPresets(const QString &kind) const {
    QVariantList out;
    for (const auto &p : presetsFor(kind)) out << QVariantMap{{"id", QString::fromLatin1(p.id)}, {"label", QString::fromUtf8(p.label)}};
    return out;
}

QString AppController::matchingAnalogPreset(const QString &kind) const {
    for (const auto &p : presetsFor(kind)) {
        bool all = true;
        for (const auto &[key, value] : p.values) {
            const AnalogFX::Settings d;
            bool ok = false;
            const double v = m_settings.value(key).toDouble(&ok);
            const double current = ok ? v : -1;
            // A missing key reads as its default: find it by matching the default preset.
            const bool missing = !m_settings.contains(key);
            if (missing ? std::string(p.id) != (kind == "vinyl" ? "good" : kind == "cassette" ? "played" : "pristine")
                        : std::abs(current - value) >= 0.005) { all = false; break; }
        }
        if (all) return QString::fromLatin1(p.id);
    }
    return {};
}

void AppController::applyAnalogPreset(const QString &kind, const QString &id) {
    for (const auto &p : presetsFor(kind)) {
        if (id != QLatin1String(p.id)) continue;
        for (const auto &[key, value] : p.values) m_settings.setValue(key, value);
        setSetting(QString::fromLatin1(p.values.front().first), p.values.front().second);   // reload and notify once
    }
}

int AppController::currentProgram() const {
    return m_player->hasTrack() ? std::clamp(int(albumProgress() * 4) + 1, 1, 4) : 0;
}

void AppController::nextProgram() {
    if (playingMedia() != "eightTrack") return;
    const auto id = m_player->currentTrackID();
    const Album *a = id ? m_library->albumOfTrack(*id) : nullptr;
    if (!a) return;
    const auto tracks = m_library->tracksOf(*a);
    double total = 0;
    for (const Track *t : tracks) total += t->duration;
    if (total <= 0 || tracks.isEmpty()) return;
    const int next = currentProgram() % 4 + 1;
    const double target = total * (next - 1) / 4;
    double running = 0;
    int index = 0;
    while (index < tracks.size() - 1 && running + tracks[index]->duration <= target) running += tracks[index++]->duration;
    m_programSeekUntil = QDateTime::currentMSecsSinceEpoch() + 1500;
    ++m_programChanges;
    m_lastProgram = next;
    applyAnalog();
    const double seconds = std::max(0.0, target - running);
    if (tracks[index]->id == *id) {
        m_player->seek(seconds);
    } else if (const int q = int(m_player->queue().indexOf(tracks[index]->id)); q >= 0) {
        m_player->jumpTo(q);
        QTimer::singleShot(150, this, [this, seconds] { m_player->seek(seconds); });
    }
}

bool AppController::milkDropAvailable() const {
#ifdef COVERFLOW_HAS_PROJECTM
    return true;
#else
    return false;
#endif
}

QString AppController::openMilkDrop() {
#ifdef COVERFLOW_HAS_PROJECTM
    auto *w = qobject_cast<MilkDropWindow *>(m_milkDrop);
    if (!w) {
        w = new MilkDropWindow(m_engine, m_player);
        m_milkDrop = w;
        connect(this, &QObject::destroyed, w, [w] { delete w; });
    }
    if (w->visibility() == QWindow::Hidden) w->show();
    w->raise();
    w->requestActivate();
    return w->error();
#else
    return QStringLiteral("This build of Cover Flow doesn’t include projectM.");
#endif
}

QStringList AppController::milkDropPresets() const {
    QStringList names;
#ifdef COVERFLOW_HAS_PROJECTM
    for (const QString &p : MilkDropWindow::presetPaths()) names << QFileInfo(p).completeBaseName();
#endif
    return names;
}

static QString milkDropUserDir() { return QDir(Paths::dataDir()).filePath("Presets"); }

int AppController::addMilkDropPresets(const QList<QUrl> &files) {
    QDir().mkpath(milkDropUserDir());
    int added = 0;
    for (const QUrl &url : files) {
        const QFileInfo info(url.toLocalFile());
        if (info.suffix().compare("milk", Qt::CaseInsensitive) != 0) continue;
        // Keep existing presets when two imports have the same name.
        QString target = QDir(milkDropUserDir()).filePath(info.fileName());
        for (int n = 2; QFileInfo::exists(target); ++n)
            target = QDir(milkDropUserDir()).filePath(QString("%1 (%2).milk").arg(info.completeBaseName()).arg(n));
        if (QFile::copy(info.filePath(), target)) ++added;
    }
    if (added) showBanner(added == 1 ? "Added 1 MilkDrop preset" : QString("Added %1 MilkDrop presets").arg(added), {}, "success");
    return added;
}

void AppController::showMilkDropPresetsFolder() {
    QDir().mkpath(milkDropUserDir());
    QDesktopServices::openUrl(QUrl::fromLocalFile(milkDropUserDir()));
}

void AppController::beginScratch(bool tape) {
    if (m_scratching || !m_player->hasTrack()) return;
    m_scratching = true;
    applyAnalog();
    m_engine->beginScratch(tape);
}

void AppController::scratchTo(double offsetSeconds) { if (m_scratching) m_engine->scratchTo(offsetSeconds); }

void AppController::endScratch() {
    if (!m_scratching) return;
    m_scratching = false;
    m_engine->endScratch();
    applyAnalog();
}

void AppController::onPlayStateForMedia() {
    const bool playing = m_player->isPlaying();
    if (playing && !m_wasPlaying && !m_scratching) {
        const QString media = playingMedia();
        const QString album = m_player->currentAlbumIdString();
        if (media == "cd") {
            // The disc goes in (a new one) and spins up; a player paused briefly keeps the
            // disc turning, so only after a while does it spin up again.
            const bool newDisc = album != m_cdLoadedAlbum;
            if (newDisc) { m_cdLoadedAlbum = album; ++m_cdTrayLoads; }
            if (newDisc || QDateTime::currentMSecsSinceEpoch() - m_cdPausedAt > 15000) ++m_cdSpinUps;
        }
        const auto &s = m_analogSettings;
        if (s.enabled && s.motor && (media == "vinyl" || media == "cassette" || media == "eightTrack"))
            m_engine->spinUp(media == "vinyl" ? std::clamp(s.motorSeconds, 0.1, 4.0) : std::min(0.35, s.motorSeconds * 0.3));
    }
    if (!playing && m_wasPlaying) m_cdPausedAt = QDateTime::currentMSecsSinceEpoch();
    m_wasPlaying = playing;
    applyAnalog();
}

void AppController::applyAnalog() {
    const QString album = m_player->hasTrack() ? m_player->currentAlbumIdString() : QString();
    const QString media = album.isEmpty() ? QStringLiteral("cd") : mediaFor(album);
    const auto kind = AnalogFX::mediaFromString(media.toStdString());
    const double progress = album.isEmpty() ? 0 : albumProgress();
    const bool playing = m_player->isPlaying();
    // Turning from side A to side B while playing a cassette: auto-reverse.
    const bool sideB = progress >= 0.5;
    if (!album.isEmpty() && album == m_lastSideAlbum && sideB && !m_lastSideB && playing && media == "cassette") ++m_sideFlips;
    m_lastSideAlbum = album; m_lastSideB = sideB;
    // An 8-track reaching the next quarter of the album changes program.
    const int program = album.isEmpty() ? 0 : std::clamp(int(progress * 4) + 1, 1, 4);
    if (!album.isEmpty() && album == m_lastProgramAlbum && program != m_lastProgram && playing && media == "eightTrack"
        && QDateTime::currentMSecsSinceEpoch() > m_programSeekUntil) ++m_programChanges;
    m_lastProgramAlbum = album; m_lastProgram = program;

    AnalogFX::Context c;
    c.playing = playing;
    c.scratching = m_scratching;
    c.recordSpeed = m_analogSettings.autoSpeed && !album.isEmpty() ? recordSpeed(album).toStdString() : std::string();
    c.sidePosition = std::round(progress * 20) / 20;
    c.sideFlips = m_sideFlips; c.programChanges = m_programChanges;
    c.cdSpinUps = m_cdSpinUps; c.cdTrayLoads = m_cdTrayLoads; c.cdSeeks = m_cdSeeks;
    AnalogFX::Parameters p = AnalogFX::make(m_analogSettings, kind, c);
    if (album.isEmpty()) { p = AnalogFX::Parameters(); p.fadeSeconds = std::clamp(m_analogSettings.fadeSeconds, 0.02, 3.0); }
    m_engine->setAnalog(p);
}

double AppController::albumProgress() const {
    const auto id = m_player->currentTrackID();
    const Album *a = id ? m_library->albumOfTrack(*id) : nullptr;
    if (!a) return 0;
    double before = 0, total = 0;
    bool seen = false;
    for (const Track *t : m_library->tracksOf(*a)) {
        if (t->id == *id) seen = true;
        else if (!seen) before += t->duration;
        total += t->duration;
    }
    return total > 0 ? std::clamp((before + m_player->position()) / total, 0.0, 1.0) : 0;
}
