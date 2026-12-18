#pragma once
#include <QObject>
#include <QHash>
#include <QMap>
#include <QDateTime>
#include <QUrl>
#include <QUuid>
#include <QVector>
#include <deque>
#include <functional>
#include <optional>

class QNetworkAccessManager;

struct LyricMatch {
    int id = 0;
    QString trackName, artistName, albumName;
    double duration = 0;
    bool instrumental = false;
    QString plainLyrics, syncedLyrics;
    bool isSynced() const { return !syncedLyrics.trimmed().isEmpty(); }
    QString text() const { return isSynced() ? syncedLyrics : plainLyrics; }
};

struct ArtworkMatch { QUuid id; QString title, artist, year; };

// One downloadable image for an album: front, back, disc art, booklet page or spine
// (MusicLookupClient.swift ArtCandidate).
struct ArtCandidate {
    QString kind;                 // "front", "back", "disc", "booklet", "spine"
    std::optional<int> disc;      // disc number, or page number for booklet pages
    QUrl url, previewUrl;
    QString source;               // "Cover Art Archive", "TheAudioDB", "fanart.tv"
    QString note;                 // "2009 · GB", "12 likes"…
};

// MusicLookupClient.swift. User-initiated lookups only, run one at a time with
// per-host spacing; 429/503 honour Retry-After and short waits are retried quietly.
class MusicLookupClient : public QObject {
    Q_OBJECT
public:
    static constexpr int MaxRetries = 3;
    static constexpr int MaxAutoRetryWait = 5;

    explicit MusicLookupClient(QNetworkAccessManager *nam = nullptr, QObject *parent = nullptr);

    using LyricsCallback = std::function<void(QVector<LyricMatch>, QString error)>;
    using ArtworkCallback = std::function<void(QVector<ArtworkMatch>, QString error)>;
    using DataCallback = std::function<void(QByteArray, QString error)>;

    void lyrics(const QString &title, const QString &artist, double duration, LyricsCallback done);
    void artwork(const QString &title, const QString &artist, ArtworkCallback done);
    void cover(const QUuid &releaseGroup, DataCallback done);
    // Every image the services have for a release group: the Cover Art Archive (the group's
    // own release plus up to five other editions), TheAudioDB, and fanart.tv when a key is set.
    using CandidatesCallback = std::function<void(QVector<ArtCandidate>)>;
    void artCandidates(const ArtworkMatch &match, const QString &fanartKey, CandidatesCallback done);
    // Any image URL from those services (25 MB cap).
    void image(const QUrl &url, DataCallback done);

    static constexpr const char *AudioDBKey = "123";
    static QVector<ArtCandidate> parseCoverCandidates(const QByteArray &json, const QString &note);
    static QVector<QPair<QString, QString>> parseEditions(const QByteArray &json);   // (release id, label), best first
    static QString releaseIdInIndex(const QByteArray &json);
    static QVector<ArtCandidate> parseAudioDBCandidates(const QByteArray &json);
    static QVector<ArtCandidate> parseFanartCandidates(const QByteArray &json, const QString &releaseGroup);
    // The usual picks: first front, a back scan, one disc image per disc.
    struct Choices { std::optional<ArtCandidate> front, back; QMap<int, ArtCandidate> discs; };
    static Choices defaultChoices(const QVector<ArtCandidate> &candidates);
    static QUrl audioDBSearchURL(const QString &title, const QString &artist);

    static QUrl lyricsURL(const QString &title, const QString &artist);
    static QUrl artworkURL(const QString &title, const QString &artist);
    static QString userAgent();
    // Ranking used for LRCLIB results (exposed for tests).
    static QVector<LyricMatch> rankLyrics(QVector<LyricMatch> matches, double duration);
    // Tests can shrink the waits.
    void setTimeScale(double scale) { m_timeScale = scale; }

private:
    struct Request { QUrl url; qint64 limit; DataCallback done; int attempt = 0; QByteArray accept; };
    void enqueue(Request request);
    void pump();
    void perform(Request request);
    QString errorFor(int status, const QUrl &url) const;

    QNetworkAccessManager *m_nam;
    std::deque<Request> m_queue;
    bool m_busy = false;
    QHash<QString, QDateTime> m_nextRequest;
    double m_timeScale = 1.0;
};
