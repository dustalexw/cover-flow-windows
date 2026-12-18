#pragma once
#include "Model.h"
#include <QObject>
#include <QHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QTimer>
#include <QJsonObject>
#include <QUuid>
#include <QVector>
#include <functional>
#include <optional>

class QNetworkAccessManager;
class QNetworkReply;

// Scrobbling/LastFm*.swift: Last.fm web auth, Now Playing, scrobbles (batches of 50,
// 30 s → 900 s backoff) with a pending queue in LastfmPending.json.
namespace LastFm {

struct Credentials {
    QString apiKey, secret, sessionKey, username;
    bool configured() const { return !apiKey.isEmpty() && !secret.isEmpty(); }
    bool connected() const { return configured() && !sessionKey.isEmpty() && !username.isEmpty(); }
};
// Windows Credential Manager ("CoverFlow/Last.fm"); elsewhere a private file in the data folder.
std::optional<Credentials> loadCredentials();
bool saveCredentials(const Credentials &c, QString *error = nullptr);

struct Record {
    QUuid id;
    QString username, artist, title, album;
    std::optional<QString> albumArtist;
    std::optional<int> trackNumber;
    double duration = 0;
    qint64 timestamp = 0;
    QHash<QString, QString> parameters() const;
};

// md5 of the sorted key+value pairs (minus format/callback/api_sig) + secret.
QString signature(const QHash<QString, QString> &parameters, const QString &secret);
// The form body for a signed POST (sorted keys, RFC 3986 unreserved characters kept).
QByteArray requestBody(const QString &method, QHash<QString, QString> parameters, const Credentials &c);

// Media progress measures listening, the monotonic clock bounds credit.
struct Progress {
    double listened = 0;
    bool submitted = false;
    std::optional<qint64> timestamp;
    double position = 0, uptime = 0;
    bool playing = false;
    double duration = 0;
    void update(double position, bool playing, double uptime, double unixTime);
    void seek(double position, double uptime);
    bool claimScrobble();   // > 30 s tracks, after half or 4 minutes of listening
};

struct ApiError { int code = 0; QString message; bool retryable() const { return code == 11 || code == 16 || code == 29 || code >= 500; } };
}

class LastFmScrobbler : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(QString username READ username NOTIFY changed)
    Q_PROPERTY(bool authorizationPending READ authorizationPending NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY changed)
public:
    explicit LastFmScrobbler(QObject *parent = nullptr);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    bool configured() const { return m_credentials.configured(); }
    bool connected() const { return m_credentials.connected(); }
    QString username() const { return m_credentials.username; }
    bool authorizationPending() const { return m_authorizationPending; }
    bool busy() const { return m_busy; }
    QString status() const { return m_status; }
    int pendingCount() const;

    Q_INVOKABLE bool configure(const QString &apiKey, const QString &secret);
    Q_INVOKABLE void beginConnection();
    Q_INVOKABLE void finishConnection();
    Q_INVOKABLE void cancelConnection();
    Q_INVOKABLE void disconnect();
    Q_INVOKABLE void retryPending();

    // Fed by the player.
    void newPlayback(const std::optional<Track> &track, double duration, double position);
    void observe(double position, double duration, bool playing);
    void seek(double position);

    // Overridable for tests.
    QString endpoint = QStringLiteral("https://ws.audioscrobbler.com/2.0/");

signals:
    void changed();

private:
    using Reply = std::function<void(const QJsonObject &, const std::optional<LastFm::ApiError> &)>;
    void call(const QString &method, const QHash<QString, QString> &params, const LastFm::Credentials &c, Reply done);
    void invalidate();
    void expire();
    void persist();
    void flush();
    void setStatus(const QString &s) { m_status = s; emit changed(); }
    LastFm::Record makeRecord(const Track &t, double duration, qint64 timestamp) const;

    QNetworkAccessManager *m_net;
    LastFm::Credentials m_credentials;
    bool m_enabled = false, m_authorizationPending = false, m_busy = false, m_uploading = false;
    QString m_status, m_token;
    int m_revision = 0, m_playbackRevision = 0;
    QVector<LastFm::Record> m_records;
    QDateTime m_retryAfter;
    double m_retryDelay = 30;
    std::optional<Track> m_track;
    std::optional<LastFm::Progress> m_progress;
    bool m_sentNowPlaying = false;
    QElapsedTimer m_clock;
    QTimer m_retryTimer;
};
