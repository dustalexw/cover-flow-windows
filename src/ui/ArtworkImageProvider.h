#pragma once
#include <QQuickAsyncImageProvider>
#include <QCache>
#include <QHash>
#include <QMutex>
#include <QThreadPool>
#include <QUuid>
#include <QImage>
#include <QStringList>
#include <QVector>

// image://artwork/<albumUUID>/<artworkVersion> — decoded on one worker thread
// (like ArtworkRasterCache) at bucketed sizes, with LRU budgets of 192 MiB for
// thumbnails and 96 MiB for full-size images. Albums without art get the placeholder.
class ArtworkImageProvider : public QQuickAsyncImageProvider {
public:
    ArtworkImageProvider();
    ~ArtworkImageProvider() override;
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

    struct Entry {
        QString artworkFile, title, artist, tintHex, backFile, artworkKey;
        QStringList discFiles;          // disc 1, 2, … ("" where missing)
        QStringList bookletFiles;       // booklet pages in order
        QStringList trackTitles;
        QVector<double> trackDurations;
    };
    void update(const QHash<QUuid, Entry> &albums);

    QImage load(const QString &id, const QSize &requestedSize);   // synchronous, any thread
    // Media routes: back/<album>/<v>, disc/<album>/<n>/<v>, vinyl/<album>/<v>/<black|album>,
    // booklet/<album>/<page>/<v>, sheen/<v>, cassette/<album>/<v>/<shell>, reel/<fill 0-100>,
    // eight/<album>/<v>/<program>, scene/<album>/<v>/<variation>/<strength %>/<bg>/<text>/<secondary>/<accent>.
    QImage render(const QString &id, int pixels, const Entry &entry);

private:
    QMutex m_mutex;
    QHash<QUuid, Entry> m_albums;
    QCache<QString, QImage> m_thumbs{192 * 1024};   // KiB cost
    QCache<QString, QImage> m_full{96 * 1024};
    QThreadPool m_pool;
};
