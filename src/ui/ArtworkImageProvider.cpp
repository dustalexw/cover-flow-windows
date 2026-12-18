#include "ArtworkImageProvider.h"
#include "core/AlbumScene.h"
#include "core/Palette.h"
#include "core/Paths.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include "core/Artwork.h"
#include "core/MediaArt.h"

#include <QRunnable>
#include <QMutexLocker>

namespace {
class Response : public QQuickImageResponse, public QRunnable {
public:
    Response(ArtworkImageProvider *provider, QString id, QSize size) : m_provider(provider), m_id(std::move(id)), m_size(size) {
        setAutoDelete(false);
    }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    void run() override {
        if (!m_cancelled) m_image = m_provider->load(m_id, m_size);
        emit finished();
    }
    void cancel() override { m_cancelled = true; }
private:
    ArtworkImageProvider *m_provider;
    QString m_id;
    QSize m_size;
    QImage m_image;
    std::atomic<bool> m_cancelled{false};
};
}

ArtworkImageProvider::ArtworkImageProvider() { m_pool.setMaxThreadCount(1); }
ArtworkImageProvider::~ArtworkImageProvider() { m_pool.clear(); m_pool.waitForDone(); }

void ArtworkImageProvider::update(const QHash<QUuid, Entry> &albums) {
    QMutexLocker lock(&m_mutex);
    m_albums = albums;
}

QQuickImageResponse *ArtworkImageProvider::requestImageResponse(const QString &id, const QSize &requestedSize) {
    auto *response = new Response(this, id, requestedSize);
    m_pool.start(response);
    return response;
}

QImage ArtworkImageProvider::load(const QString &id, const QSize &requestedSize) {
    static const QStringList routes = {"back", "disc", "booklet", "vinyl", "sheen", "cassette", "reel", "eight", "scene"};
    const QString first = id.section('/', 0, 0);
    const bool media = routes.contains(first);
    const QUuid albumID = QUuid::fromString(media ? id.section('/', 1, 1) : first);
    const int requested = std::max(requestedSize.width(), requestedSize.height());
    const int pixels = ArtworkStore::bucketFor(requested <= 0 ? 720 : requested);
    Entry entry;
    {
        QMutexLocker lock(&m_mutex);
        entry = m_albums.value(albumID);
        const QString key = id + "@" + QString::number(pixels);
        QCache<QString, QImage> &cache = pixels > 1100 ? m_full : m_thumbs;
        if (QImage *hit = cache.object(key)) return *hit;
    }
    QImage image;
    if (media) image = render(id, std::min(pixels, 1100), entry);
    else {
        if (!entry.artworkFile.isEmpty()) image = ArtworkStore::decode(entry.artworkFile, pixels);
        if (image.isNull()) image = ArtworkStore::placeholder(entry.title, entry.artist, std::min(pixels, 720));
    }
    QMutexLocker lock(&m_mutex);
    QCache<QString, QImage> &cache = pixels > 1100 ? m_full : m_thumbs;
    if (pixels > 1100 && cache.count() >= 3) cache.clear();   // keep at most 3 full-size images
    cache.insert(id + "@" + QString::number(pixels), new QImage(image), std::max<qsizetype>(1, image.sizeInBytes() / 1024));
    return image;
}

QImage ArtworkImageProvider::render(const QString &id, int pixels, const Entry &e) {
    const QStringList parts = id.split('/');
    const QString route = parts.value(0);
    auto front = [&](int px) {
        QImage img = e.artworkFile.isEmpty() ? QImage() : ArtworkStore::decode(e.artworkFile, px);
        return img.isNull() ? ArtworkStore::placeholder(e.title, e.artist, std::min(px, 720)) : img;
    };
    if (route == "back") {
        if (!e.backFile.isEmpty()) {
            const QImage img = ArtworkStore::decode(e.backFile, pixels);
            if (!img.isNull()) return img;
        }
        const QColor base = e.tintHex.isEmpty() ? ArtworkStore::placeholderColor(e.title, e.artist) : QColor(e.tintHex);
        return MediaArt::printedBack(base, e.title, e.artist, e.trackTitles, std::min(pixels, 720));
    }
    if (route == "booklet") {
        const QString file = e.bookletFiles.value(std::max(1, parts.value(2).toInt()) - 1);
        return file.isEmpty() ? QImage() : ArtworkStore::decode(file, pixels);
    }
    if (route == "disc") {
        const int n = std::max(1, parts.value(2).toInt());
        const QString file = e.discFiles.value(n - 1);
        return MediaArt::compactDisc(file.isEmpty() ? QImage() : ArtworkStore::decode(file, pixels), std::min(pixels, 720));
    }
    if (route == "vinyl") {
        QVector<double> starts;
        double total = 0;
        for (double d : e.trackDurations) total += d;
        double acc = 0;
        for (int i = 0; i + 1 < e.trackDurations.size() && total > 0; ++i) { acc += e.trackDurations[i]; starts.append(acc / total); }
        const QString file = e.discFiles.value(0);
        QImage label = file.isEmpty() ? QImage() : ArtworkStore::decode(file, 360);
        if (label.isNull()) label = front(360);
        QColor vinyl(14, 14, 16);
        if (parts.value(3) == "album" && !e.tintHex.isEmpty()) {
            const QColor t(e.tintHex);
            vinyl = QColor::fromHsvF(t.hsvHueF() < 0 ? 0 : t.hsvHueF(), std::min(1.0f, t.hsvSaturationF() + 0.3f), 0.55f, 0.92f);
        }
        return MediaArt::vinylRecord(label, vinyl, starts, std::min(pixels, 1100));
    }
    if (route == "sheen") return MediaArt::vinylSheen(std::min(pixels, 1100));
    if (route == "cassette") return MediaArt::cassetteShell(front(360), e.title, e.artist, parts.value(3, "smoked"), std::min(pixels, 1100));
    if (route == "scene") {
        // The quilted scene is slow to grow, so it is kept on disk per cover and variation;
        // the colours are laid over it each time.
        if (e.artworkFile.isEmpty()) return {};
        const QString key = e.artworkKey + "-scene-v5-" + parts.value(3, "0");
        const QString dir = QDir(Paths::artworkDir()).filePath("Scenes");
        const QString file = QDir(dir).filePath(key + ".png");
        QImage scene(file);
        if (scene.isNull()) {
            scene = AlbumScene::generate(ArtworkStore::decode(e.artworkFile, 1024), AlbumScene::stableHash(key));
            if (scene.isNull()) return {};
            QDir().mkpath(dir);
            // One scene per album: drop the ones for older covers and variations.
            const QString albumPrefix = e.artworkKey.section('-', 0, 4) + "-";
            for (const QFileInfo &old : QDir(dir).entryInfoList({albumPrefix + "*"}, QDir::Files))
                if (old.fileName() != key + ".png") QFile::remove(old.filePath());
            scene.save(file);
        }
        const Palette::AlbumPalette colors{QColor("#" + parts.value(5)), QColor("#" + parts.value(6)), QColor("#" + parts.value(7)), QColor("#" + parts.value(8))};
        QImage shown = AlbumScene::render(scene, colors, parts.value(4, "55").toDouble() / 100);
        if (pixels < shown.width()) shown = shown.scaledToWidth(std::max(pixels, 1100), Qt::SmoothTransformation);
        return shown;
    }
    if (route == "eight") return MediaArt::eightTrack(front(360), e.title, e.artist, parts.value(3).toInt(), std::min(pixels, 1100));
    if (route == "reel") return MediaArt::tapeReel(parts.value(1).toDouble() / 100.0, std::min(pixels, 360));
    return {};
}
