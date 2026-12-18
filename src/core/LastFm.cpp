#include "LastFm.h"
#include "Paths.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSettings>
#include <QUrl>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#endif

namespace LastFm {

namespace {
QJsonObject credentialsJson(const Credentials &c) {
    return {{"apiKey", c.apiKey}, {"secret", c.secret}, {"sessionKey", c.sessionKey}, {"username", c.username}};
}
Credentials credentialsFrom(const QJsonObject &o) {
    return {o["apiKey"].toString(), o["secret"].toString(), o["sessionKey"].toString(), o["username"].toString()};
}
#ifndef Q_OS_WIN
QString credentialsPath() { return Paths::dataDir() + "/LastfmCredentials.json"; }
#endif
const wchar_t *credentialTarget = L"CoverFlow/Last.fm";
}

std::optional<Credentials> loadCredentials() {
#ifdef Q_OS_WIN
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(credentialTarget, CRED_TYPE_GENERIC, 0, &cred)) return std::nullopt;
    const QByteArray blob(reinterpret_cast<const char *>(cred->CredentialBlob), int(cred->CredentialBlobSize));
    CredFree(cred);
    const QJsonDocument doc = QJsonDocument::fromJson(blob);
#else
    QFile f(credentialsPath());
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
#endif
    if (!doc.isObject()) return std::nullopt;
    return credentialsFrom(doc.object());
}

bool saveCredentials(const Credentials &c, QString *error) {
    const QByteArray blob = QJsonDocument(credentialsJson(c)).toJson(QJsonDocument::Compact);
#ifdef Q_OS_WIN
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(credentialTarget);
    cred.CredentialBlobSize = DWORD(blob.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(blob.constData()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    static wchar_t user[] = L"Cover Flow";
    cred.UserName = user;
    if (!CredWriteW(&cred, 0)) { if (error) *error = QStringLiteral("Couldn’t save Last.fm credentials in Windows Credential Manager."); return false; }
    return true;
#else
    QSaveFile f(credentialsPath());
    if (!f.open(QIODevice::WriteOnly)) { if (error) *error = QStringLiteral("Couldn’t save Last.fm credentials."); return false; }
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(blob);
    return f.commit();
#endif
}

QHash<QString, QString> Record::parameters() const {
    QHash<QString, QString> p{{"artist", artist}, {"track", title}, {"album", album},
                              {"duration", QString::number(qint64(duration))}, {"timestamp", QString::number(timestamp)}};
    if (albumArtist && !albumArtist->isEmpty()) p["albumArtist"] = *albumArtist;
    if (trackNumber) p["trackNumber"] = QString::number(*trackNumber);
    return p;
}

QString signature(const QHash<QString, QString> &parameters, const QString &secret) {
    QStringList keys;
    for (auto it = parameters.begin(); it != parameters.end(); ++it)
        if (it.key() != "format" && it.key() != "callback" && it.key() != "api_sig") keys << it.key();
    std::sort(keys.begin(), keys.end());   // byte order, like Swift's sorted()
    QByteArray text;
    for (const QString &k : keys) text += k.toUtf8() + parameters.value(k).toUtf8();
    text += secret.toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Md5).toHex());
}

QByteArray requestBody(const QString &method, QHash<QString, QString> fields, const Credentials &c) {
    fields["method"] = method;
    fields["api_key"] = c.apiKey;
    if (!c.sessionKey.isEmpty()) fields["sk"] = c.sessionKey;
    fields["api_sig"] = signature(fields, c.secret);
    fields["format"] = "json";
    QStringList keys = fields.keys();
    std::sort(keys.begin(), keys.end());
    QByteArray body;
    for (const QString &k : keys) {
        if (!body.isEmpty()) body += '&';
        body += QUrl::toPercentEncoding(k) + '=' + QUrl::toPercentEncoding(fields.value(k));
    }
    return body;
}

void Progress::update(double pos, bool isPlaying, double now, double unixTime) {
    if (playing) {
        const double movement = std::max(0.0, pos - position);
        listened += std::min(movement, std::max(0.0, now - uptime) + 0.1);
    }
    if (isPlaying && !timestamp) timestamp = qint64(unixTime);
    position = pos; uptime = now; playing = isPlaying;
}

void Progress::seek(double pos, double now) { position = pos; uptime = now; }

bool Progress::claimScrobble() {
    if (submitted || !timestamp || !std::isfinite(duration) || duration <= 30 || listened < std::min(duration / 2, 240.0)) return false;
    submitted = true;
    return true;
}
} // namespace LastFm

using namespace LastFm;

static QString pendingPath() { return Paths::dataDir() + "/LastfmPending.json"; }
static const QString uuidFormat(const QUuid &id) { return id.toString(QUuid::WithoutBraces).toUpper(); }

LastFmScrobbler::LastFmScrobbler(QObject *parent) : QObject(parent), m_net(new QNetworkAccessManager(this)) {
    m_clock.start();
    m_credentials = loadCredentials().value_or(Credentials{});
    m_enabled = QSettings().value("lastfmEnabled", false).toBool();
    QFile f(pendingPath());
    if (f.open(QIODevice::ReadOnly)) {
        for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
            const QJsonObject o = v.toObject();
            Record r;
            r.id = QUuid::fromString(o["id"].toString());
            r.username = o["username"].toString(); r.artist = o["artist"].toString(); r.title = o["title"].toString();
            r.album = o["album"].toString();
            if (o["albumArtist"].isString()) r.albumArtist = o["albumArtist"].toString();
            if (o["trackNumber"].isDouble()) r.trackNumber = o["trackNumber"].toInt();
            r.duration = o["duration"].toDouble(); r.timestamp = qint64(o["timestamp"].toDouble());
            if (!r.id.isNull()) m_records.append(r);
        }
    }
    m_retryTimer.setInterval(30'000);
    connect(&m_retryTimer, &QTimer::timeout, this, &LastFmScrobbler::flush);
    m_retryTimer.start();
    QTimer::singleShot(0, this, &LastFmScrobbler::flush);
}

int LastFmScrobbler::pendingCount() const {
    return int(std::count_if(m_records.begin(), m_records.end(), [&](const Record &r) { return r.username == m_credentials.username; }));
}

void LastFmScrobbler::setEnabled(bool on) {
    if (on == m_enabled) return;
    m_enabled = on;
    QSettings().setValue("lastfmEnabled", on);
    m_progress.reset();
    m_sentNowPlaying = false;
    ++m_playbackRevision;
    emit changed();
    if (on) flush();
}

void LastFmScrobbler::call(const QString &method, const QHash<QString, QString> &params, const Credentials &c, Reply done) {
    QNetworkRequest request{QUrl(endpoint)};
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded; charset=utf-8");
    request.setHeader(QNetworkRequest::UserAgentHeader, "CoverFlow-Windows/" COVERFLOW_VERSION);
    request.setTransferTimeout(20'000);
    QNetworkReply *reply = m_net->post(request, requestBody(method, params, c));
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const QByteArray data = reply->readAll();
        const QJsonObject json = QJsonDocument::fromJson(data).object();
        if (json.contains("error")) { done(json, ApiError{json["error"].toInt(), json["message"].toString("Last.fm rejected the request.")}); return; }
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || http < 200 || http >= 300) {
            done(json, ApiError{http >= 400 ? http : 503, QStringLiteral("Last.fm is unavailable. Try again later.")});
            return;
        }
        if (json.isEmpty()) { done(json, ApiError{503, QStringLiteral("Last.fm returned an unreadable response.")}); return; }
        done(json, std::nullopt);
    });
}

bool LastFmScrobbler::configure(const QString &apiKey, const QString &secret) {
    const QString key = apiKey.trimmed(), sec = secret.trimmed();
    static const QRegularExpression hex(QStringLiteral("^[0-9a-fA-F]{32}$"));
    if (!hex.match(key).hasMatch() || !hex.match(sec).hasMatch()) {
        setStatus(QStringLiteral("Enter the 32-character API key and shared secret from your Last.fm API account."));
        return false;
    }
    Credentials c{key, sec, {}, {}};
    QString error;
    if (!saveCredentials(c, &error)) { setStatus(error); return false; }
    invalidate();
    m_credentials = c;
    m_enabled = false; QSettings().setValue("lastfmEnabled", false);
    m_records.clear(); persist();
    setStatus(QStringLiteral("Setup saved. Connect your Last.fm account."));
    return true;
}

void LastFmScrobbler::beginConnection() {
    if (!configured() || m_busy) return;
    m_busy = true;
    setStatus(QStringLiteral("Requesting Last.fm authorization…"));
    const int version = m_revision;
    Credentials auth = m_credentials; auth.sessionKey.clear();
    call("auth.getToken", {}, auth, [this, version](const QJsonObject &json, const std::optional<ApiError> &err) {
        if (version != m_revision) return;
        m_busy = false;
        const QString token = json["token"].toString();
        if (err || token.isEmpty()) { setStatus(err ? err->message : QStringLiteral("Last.fm didn’t return an authorization token.")); return; }
        QUrl url("https://www.last.fm/api/auth/");
        url.setQuery(QUrlQuery{{"api_key", m_credentials.apiKey}, {"token", token}});
        if (!QDesktopServices::openUrl(url)) { setStatus(QStringLiteral("Couldn’t open your browser. Try connecting again.")); return; }
        m_token = token;
        m_authorizationPending = true;
        setStatus(QStringLiteral("Approve access in your browser, then click Finish Connecting."));
    });
}

void LastFmScrobbler::finishConnection() {
    if (m_token.isEmpty() || !m_authorizationPending || m_busy) return;
    m_busy = true;
    emit changed();
    const int version = m_revision;
    Credentials auth = m_credentials; auth.sessionKey.clear();
    call("auth.getSession", {{"token", m_token}}, auth, [this, version](const QJsonObject &json, const std::optional<ApiError> &err) {
        if (version != m_revision) return;
        m_busy = false;
        if (err) {
            setStatus(err->code == 14 ? QStringLiteral("Approve access on Last.fm first, then finish connecting.") : err->message);
            return;
        }
        const QJsonObject session = json["session"].toObject();
        Credentials c = m_credentials;
        c.username = session["name"].toString(); c.sessionKey = session["key"].toString();
        if (c.username.isEmpty() || c.sessionKey.isEmpty()) { setStatus(QStringLiteral("Last.fm didn’t return a session. Try again.")); return; }
        QString error;
        if (!saveCredentials(c, &error)) { setStatus(error); return; }
        m_credentials = c;
        m_authorizationPending = false; m_token.clear();
        m_records.erase(std::remove_if(m_records.begin(), m_records.end(), [&](const Record &r) { return r.username != c.username; }), m_records.end());
        persist();
        m_retryAfter = {};
        setEnabled(true);
        setStatus("Connected to " + c.username + ".");
    });
}

void LastFmScrobbler::cancelConnection() { invalidate(); setStatus(QStringLiteral("Connection cancelled.")); }

void LastFmScrobbler::disconnect() {
    Credentials c = m_credentials; c.sessionKey.clear(); c.username.clear();
    QString error;
    if (!saveCredentials(c, &error)) { setStatus(error); return; }
    invalidate();
    m_credentials = c;
    setEnabled(false);
    m_records.clear(); persist();
    setStatus(QStringLiteral("Disconnected."));
}

void LastFmScrobbler::invalidate() {
    ++m_revision;
    m_uploading = false;
    m_token.clear(); m_authorizationPending = false; m_busy = false;
    emit changed();
}

void LastFmScrobbler::expire() {
    invalidate();
    Credentials c = m_credentials; c.sessionKey.clear();
    saveCredentials(c);
    m_credentials = c;
    setStatus(QStringLiteral("Last.fm access expired. Reconnect to send pending listens."));
}

void LastFmScrobbler::persist() {
    QJsonArray out;
    for (const Record &r : m_records) {
        QJsonObject o{{"id", uuidFormat(r.id)}, {"username", r.username}, {"artist", r.artist}, {"title", r.title},
                      {"album", r.album}, {"duration", r.duration}, {"timestamp", double(r.timestamp)}};
        if (r.albumArtist) o["albumArtist"] = *r.albumArtist;
        if (r.trackNumber) o["trackNumber"] = *r.trackNumber;
        out.append(o);
    }
    QSaveFile f(pendingPath());
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(out).toJson(QJsonDocument::Compact)) < 0 || !f.commit())
        m_status = QStringLiteral("Couldn’t save pending scrobbles on this computer.");
    emit changed();
}

Record LastFmScrobbler::makeRecord(const Track &t, double duration, qint64 timestamp) const {
    return {QUuid::createUuid(), m_credentials.username, t.artist, t.title, t.albumTitle, t.albumArtist, t.trackNumber, duration, timestamp};
}

void LastFmScrobbler::newPlayback(const std::optional<Track> &track, double duration, double position) {
    ++m_playbackRevision;
    m_track = track;
    m_progress = Progress{};
    m_progress->duration = duration;
    m_progress->position = position;
    m_progress->uptime = m_clock.elapsed() / 1000.0;
    m_sentNowPlaying = false;
}

void LastFmScrobbler::observe(double position, double duration, bool playing) {
    if (!m_enabled || !connected() || !m_track || m_track->isDemo || m_track->missingMetadata
        || m_track->title.trimmed().isEmpty() || m_track->artist.trimmed().isEmpty()) return;
    const double now = m_clock.elapsed() / 1000.0;
    if (!m_progress) { m_progress = Progress{}; m_progress->position = position; m_progress->uptime = now; }
    m_progress->duration = duration;
    m_progress->update(position, playing, now, QDateTime::currentMSecsSinceEpoch() / 1000.0);
    if (playing && !m_sentNowPlaying) {
        m_sentNowPlaying = true;
        auto params = makeRecord(*m_track, duration, QDateTime::currentSecsSinceEpoch()).parameters();
        params.remove("timestamp");
        const int version = m_revision, playback = m_playbackRevision;
        // Now Playing is ephemeral: never retried or queued.
        call("track.updateNowPlaying", params, m_credentials, [this, version, playback](const QJsonObject &, const std::optional<ApiError> &err) {
            if (err && err->code == 9 && version == m_revision && playback == m_playbackRevision) expire();
        });
    }
    if (m_progress->claimScrobble() && m_progress->timestamp) {
        m_records.append(makeRecord(*m_track, duration, *m_progress->timestamp));
        persist();
        flush();
    }
}

void LastFmScrobbler::seek(double position) { if (m_progress) m_progress->seek(position, m_clock.elapsed() / 1000.0); }

void LastFmScrobbler::retryPending() { m_retryAfter = {}; flush(); }

void LastFmScrobbler::flush() {
    if (!m_enabled || !connected() || m_uploading || (m_retryAfter.isValid() && QDateTime::currentDateTimeUtc() < m_retryAfter)) return;
    QVector<Record> batch;
    for (const Record &r : m_records) if (r.username == m_credentials.username && batch.size() < 50) batch.append(r);
    if (batch.isEmpty()) return;
    QHash<QString, QString> params;
    for (int i = 0; i < batch.size(); ++i) {
        const auto p = batch[i].parameters();
        for (auto it = p.begin(); it != p.end(); ++it) params[QString("%1[%2]").arg(it.key()).arg(i)] = it.value();
    }
    m_uploading = true;
    const int version = m_revision;
    call("track.scrobble", params, m_credentials, [this, version, batch](const QJsonObject &json, std::optional<ApiError> err) {
        if (version != m_revision) return;
        m_uploading = false;
        int accepted = 0, ignored = 0;
        if (!err) {
            const QJsonObject s = json["scrobbles"].toObject();
            const QJsonObject attr = s["@attr"].toObject();
            auto number = [](const QJsonValue &v) { return v.isString() ? v.toString().toInt() : v.toInt(); };
            accepted = number(attr.isEmpty() ? s["accepted"] : attr["accepted"]);
            ignored = number(attr.isEmpty() ? s["ignored"] : attr["ignored"]);
            if (accepted + ignored != batch.size()) err = ApiError{503, QStringLiteral("Last.fm didn’t confirm the scrobbles. They’ll be retried.")};
        }
        if (!err) {
            QSet<QUuid> ids;
            for (const Record &r : batch) ids.insert(r.id);
            m_records.erase(std::remove_if(m_records.begin(), m_records.end(), [&](const Record &r) { return ids.contains(r.id); }), m_records.end());
            persist();
            m_retryDelay = 30;
            setStatus(ignored == 0 ? QStringLiteral("Listening history is up to date.")
                                   : QString("Last.fm ignored %1 listen(s). Check track tags and your Last.fm limits.").arg(ignored));
            flush();
        } else if (err->code == 9) {
            expire();
        } else if (!err->retryable()) {
            setEnabled(false);
            setStatus("Scrobbling paused: " + err->message);
        } else {
            m_retryAfter = QDateTime::currentDateTimeUtc().addMSecs(qint64(m_retryDelay * 1000));
            m_retryDelay = std::min(m_retryDelay * 2, 900.0);
            setStatus(QString("Last.fm is unavailable. %1 listen(s) saved for retry.").arg(pendingCount()));
        }
    });
}
