#include "MusicLookupClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QTimeZone>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QSet>
#include <cmath>

MusicLookupClient::MusicLookupClient(QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent), m_nam(nam ? nam : new QNetworkAccessManager(this)) {}

QString MusicLookupClient::userAgent() {
    return QStringLiteral("CoverFlow/%1 (https://github.com/dustalexw/cover-flow)").arg(COVERFLOW_VERSION);
}

static QUrl withQuery(const QString &base, const QVector<QPair<QString, QString>> &items) {
    QStringList parts;
    for (const auto &[k, v] : items) parts << k + "=" + QString::fromLatin1(QUrl::toPercentEncoding(v));
    QUrl url(base);
    url.setQuery(parts.join('&'), QUrl::StrictMode);
    return url;
}

QUrl MusicLookupClient::lyricsURL(const QString &title, const QString &artist) {
    QVector<QPair<QString, QString>> items{{"track_name", title.trimmed()}};
    const QString a = artist.trimmed();
    if (!a.isEmpty()) items.append({"artist_name", a});
    return withQuery("https://lrclib.net/api/search", items);
}

QUrl MusicLookupClient::artworkURL(const QString &title, const QString &artist) {
    auto escaped = [](const QString &v) {
        static const QString special = R"(\+-&|!(){}[]^"~*?:/)";
        QString out;
        for (QChar c : v) { if (special.contains(c)) out += '\\'; out += c; }
        return out;
    };
    const QString a = artist.trimmed();
    const QString query = QString("releasegroup:\"%1\"").arg(escaped(title)) + (a.isEmpty() ? QString() : QString(" AND artist:\"%1\"").arg(escaped(a)));
    return withQuery("https://musicbrainz.org/ws/2/release-group/", {{"query", query}, {"fmt", "json"}, {"limit", "12"}});
}

QVector<LyricMatch> MusicLookupClient::rankLyrics(QVector<LyricMatch> matches, double duration) {
    const double reference = std::isfinite(duration) ? std::max(0.0, duration) : 0;
    matches.erase(std::remove_if(matches.begin(), matches.end(), [](const LyricMatch &m) {
        return !std::isfinite(m.duration) || m.duration < 0 || m.duration > 86400 || m.instrumental || m.text().trimmed().isEmpty();
    }), matches.end());
    std::sort(matches.begin(), matches.end(), [&](const LyricMatch &a, const LyricMatch &b) {
        const double da = std::abs(a.duration - reference), db = std::abs(b.duration - reference);
        const double ba = std::floor(da / 2), bb = std::floor(db / 2);
        if (ba != bb) return ba < bb;
        if (a.isSynced() != b.isSynced()) return a.isSynced();
        return da == db ? a.id < b.id : da < db;
    });
    return matches;
}

void MusicLookupClient::lyrics(const QString &title, const QString &artist, double duration, LyricsCallback done) {
    enqueue({lyricsURL(title, artist), 8 * 1024 * 1024, [duration, done](QByteArray data, QString error) {
        if (!error.isEmpty()) return done({}, error);
        const QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isArray()) return done({}, "The service returned an unreadable response. Try again later.");
        QVector<LyricMatch> matches;
        for (const QJsonValue &v : doc.array()) {
            const QJsonObject o = v.toObject();
            LyricMatch m;
            m.id = o["id"].toInt();
            m.trackName = o["trackName"].toString(); m.artistName = o["artistName"].toString(); m.albumName = o["albumName"].toString();
            m.duration = o["duration"].toDouble(-1);
            m.instrumental = o["instrumental"].toBool();
            m.plainLyrics = o["plainLyrics"].toString(); m.syncedLyrics = o["syncedLyrics"].toString();
            matches.append(m);
        }
        matches = rankLyrics(matches, duration);
        if (matches.isEmpty()) return done({}, "No matches found. Try changing the title or artist.");
        done(matches, {});
    }});
}

void MusicLookupClient::artwork(const QString &title, const QString &artist, ArtworkCallback done) {
    enqueue({artworkURL(title, artist), 2 * 1024 * 1024, [done](QByteArray data, QString error) {
        if (!error.isEmpty()) return done({}, error);
        const QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isObject() || !doc["release-groups"].isArray())
            return done({}, "The service returned an unreadable response. Try again later.");
        QVector<ArtworkMatch> out;
        for (const QJsonValue &v : doc["release-groups"].toArray()) {
            const QJsonObject g = v.toObject();
            const QUuid id = QUuid::fromString(g["id"].toString());
            if (id.isNull()) continue;
            QStringList credits;
            for (const QJsonValue &c : g["artist-credit"].toArray()) {
                const QJsonObject co = c.toObject();
                credits << (co.contains("name") ? co["name"].toString() : co["artist"].toObject()["name"].toString());
            }
            out.append({id, g["title"].toString(), credits.join(", "), g["first-release-date"].toString()});
        }
        if (out.isEmpty()) return done({}, "No matches found. Try changing the title or artist.");
        done(out, {});
    }});
}

void MusicLookupClient::cover(const QUuid &releaseGroup, DataCallback done) {
    const QUrl url("https://coverartarchive.org/release-group/" + releaseGroup.toString(QUuid::WithoutBraces).toLower() + "/front-1200");
    enqueue({url, 25 * 1024 * 1024, done});
}

// ---------- back covers, disc art, booklets ----------

static bool archiveHost(const QUrl &url) {
    const QString host = url.host().toLower();
    return url.scheme() == "https" || url.scheme() == "http"
        ? (host == "coverartarchive.org" || host == "archive.org" || host.endsWith(".archive.org")) : false;
}

static QUrl safeURL(const QString &s) {
    QUrl url(s.trimmed());
    if (!url.isValid() || (url.scheme() != "https" && url.scheme() != "http") || url.host().isEmpty()) return {};
    if (url.scheme() == "http") url.setScheme("https");
    return url;
}

static std::optional<int> discNumberIn(const QString &comment) {
    static const QRegularExpression re("(?:disc|disk|cd|lp|vinyl|side)\\s*([0-9]{1,2})", QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(comment);
    if (!m.hasMatch()) return std::nullopt;
    const int n = m.captured(1).toInt();
    return n > 0 ? std::optional<int>(n) : std::nullopt;
}

QVector<ArtCandidate> MusicLookupClient::parseCoverCandidates(const QByteArray &json, const QString &note) {
    QVector<ArtCandidate> out;
    const QJsonArray images = QJsonDocument::fromJson(json).object()["images"].toArray();
    QSet<int> discsTaken;
    int nextDisc = 1, page = 0;
    for (const QJsonValue &v : images) {
        const QJsonObject o = v.toObject();
        QSet<QString> types;
        for (const QJsonValue &t : o["types"].toArray()) types.insert(t.toString().toLower());
        const QJsonObject thumbs = o["thumbnails"].toObject();
        QUrl url = safeURL(thumbs["1200"].toString(thumbs["large"].toString(o["image"].toString())));
        if (!archiveHost(url)) continue;
        QUrl preview = safeURL(thumbs["250"].toString(thumbs["small"].toString()));
        if (!archiveHost(preview)) preview = QUrl();
        const QString comment = o["comment"].toString().trimmed();
        QStringList label;
        if (!note.isEmpty()) label << note;
        if (!comment.isEmpty()) label << comment;
        ArtCandidate c{QString(), std::nullopt, url, preview, "Cover Art Archive", label.join(" · ")};
        if (types.contains("front") || o["front"].toBool()) c.kind = "front";
        else if (types.contains("back") || o["back"].toBool()) c.kind = "back";
        else if (types.contains("spine")) c.kind = "spine";
        else if (types.contains("booklet")) { c.kind = "booklet"; c.disc = ++page; c.note = note.isEmpty() ? "Chosen release" : note; }
        else if (types.contains("medium")) {
            int disc = discNumberIn(comment).value_or(nextDisc);
            while (discsTaken.contains(disc)) ++disc;
            discsTaken.insert(disc);
            nextDisc = disc + 1;
            c.kind = "disc"; c.disc = disc;
        } else continue;
        out.append(c);
    }
    return out;
}

QString MusicLookupClient::releaseIdInIndex(const QByteArray &json) {
    const QString release = QJsonDocument::fromJson(json).object()["release"].toString();
    return release.isEmpty() ? QString() : QUrl(release).fileName().toLower();
}

QVector<QPair<QString, QString>> MusicLookupClient::parseEditions(const QByteArray &json) {
    struct Edition { QString id, label; bool back; int count; int order; };
    QVector<Edition> list;
    const QJsonArray releases = QJsonDocument::fromJson(json).object()["releases"].toArray();
    for (int i = 0; i < releases.size(); ++i) {
        const QJsonObject r = releases[i].toObject();
        const QString id = r["id"].toString().toLower();
        if (QUuid::fromString(id).isNull()) continue;
        const QJsonObject art = r["cover-art-archive"].toObject();
        const bool back = art["back"].toBool();
        const int count = art["count"].toInt();
        if (!back && count <= 1) continue;
        QStringList parts;
        const QString year = r["date"].toString().left(4);
        if (!year.isEmpty()) parts << year;
        if (!r["country"].toString().isEmpty()) parts << r["country"].toString();
        if (!r["disambiguation"].toString().isEmpty()) parts << r["disambiguation"].toString();
        list.append({id, parts.isEmpty() ? QStringLiteral("Other edition") : parts.join(" · "), back, count, i});
    }
    std::stable_sort(list.begin(), list.end(), [](const Edition &a, const Edition &b) {
        if (a.back != b.back) return a.back;
        if (a.count != b.count) return a.count > b.count;
        return a.order < b.order;
    });
    QVector<QPair<QString, QString>> out;
    for (const Edition &e : list) out.append({e.id, e.label});
    return out;
}

QUrl MusicLookupClient::audioDBSearchURL(const QString &title, const QString &artist) {
    return withQuery(QString("https://www.theaudiodb.com/api/v1/json/%1/searchalbum.php").arg(AudioDBKey),
                     {{"s", artist.trimmed()}, {"a", title.trimmed()}});
}

QVector<ArtCandidate> MusicLookupClient::parseAudioDBCandidates(const QByteArray &json) {
    QVector<ArtCandidate> out;
    const QJsonArray albums = QJsonDocument::fromJson(json).object()["album"].toArray();
    if (albums.isEmpty()) return out;
    const QJsonObject a = albums.first().toObject();
    auto add = [&](const char *field, const QString &kind, const QString &note = {}) {
        const QUrl url = safeURL(a[field].toString());
        if (url.isEmpty()) return;
        out.append({kind, kind == "disc" ? std::optional<int>(1) : std::nullopt, url, QUrl(url.toString() + "/small"), "TheAudioDB", note});
    };
    add("strAlbumThumbHQ", "front", "High quality");
    add("strAlbumThumb", "front");
    add("strAlbumBack", "back");
    add("strAlbumSpine", "spine");
    add("strAlbumCDart", "disc");
    return out;
}

QVector<ArtCandidate> MusicLookupClient::parseFanartCandidates(const QByteArray &json, const QString &releaseGroup) {
    const QJsonObject albums = QJsonDocument::fromJson(json).object()["albums"].toObject();
    QJsonObject album = albums[releaseGroup].toObject();
    if (album.isEmpty())
        for (auto it = albums.begin(); it != albums.end(); ++it) if (it.key().toLower() == releaseGroup.toLower()) album = it->toObject();
    auto items = [&](const char *field, const QString &kind) {
        QVector<QPair<int, ArtCandidate>> list;
        for (const QJsonValue &v : album[field].toArray()) {
            const QJsonObject o = v.toObject();
            const QUrl url = safeURL(o["url"].toString());
            if (url.isEmpty()) continue;
            const int likes = o["likes"].isString() ? o["likes"].toString().toInt() : o["likes"].toInt();
            const int disc = o["disc"].isString() ? o["disc"].toString().toInt() : o["disc"].toInt();
            const QUrl preview(url.toString().replace("/fanart/", "/preview/"));
            list.append({likes, {kind, kind == "disc" ? std::optional<int>(std::max(1, disc)) : std::nullopt, url, preview, "fanart.tv",
                                 likes == 1 ? QStringLiteral("1 like") : QString("%1 likes").arg(likes)}});
        }
        std::stable_sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
        QVector<ArtCandidate> out;
        for (const auto &p : list) out.append(p.second);
        return out;
    };
    return items("albumcover", "front") + items("cdart", "disc");
}

MusicLookupClient::Choices MusicLookupClient::defaultChoices(const QVector<ArtCandidate> &candidates) {
    Choices c;
    for (const ArtCandidate &a : candidates) if (a.kind == "front") { c.front = a; break; }
    for (const ArtCandidate &a : candidates) if (a.kind == "back" && a.source == "Cover Art Archive") { c.back = a; break; }
    if (!c.back) for (const ArtCandidate &a : candidates) if (a.kind == "back") { c.back = a; break; }
    auto perDisc = [&](const QString &source) {
        QMap<int, ArtCandidate> m;
        for (const ArtCandidate &a : candidates)
            if (a.kind == "disc" && a.source == source && !m.contains(a.disc.value_or(1))) m.insert(a.disc.value_or(1), a);
        return m;
    };
    const auto scans = perDisc("Cover Art Archive");
    const auto fanart = perDisc("fanart.tv");
    const auto cutOuts = fanart.isEmpty() ? perDisc("TheAudioDB") : fanart;
    c.discs = !cutOuts.isEmpty() && cutOuts.size() >= scans.size() ? cutOuts : scans;
    return c;
}

void MusicLookupClient::image(const QUrl &url, DataCallback done) { enqueue({url, 25 * 1024 * 1024, std::move(done), 0, "image/*"}); }

void MusicLookupClient::artCandidates(const ArtworkMatch &match, const QString &fanartKey, CandidatesCallback done) {
    struct State { QVector<ArtCandidate> all; QStringList editions; QStringList labels; };
    auto state = std::make_shared<State>();
    const QString group = match.id.toString(QUuid::WithoutBraces).toLower();
    const QString title = match.title, artist = match.artist, key = fanartKey.trimmed();
    // Last: fanart.tv, then hand everything back.
    auto fanart = [this, state, group, key, done] {
        if (key.isEmpty()) return done(state->all);
        const QUrl url = withQuery("https://webservice.fanart.tv/v3/music/albums/" + group, {{"api_key", key}});
        enqueue({url, 1024 * 1024, [state, group, done](QByteArray data, QString error) {
            if (error.isEmpty()) state->all += parseFanartCandidates(data, group);
            done(state->all);
        }});
    };
    auto audioDB = [this, state, group, title, artist, fanart] {
        const QUrl byGroup(QString("https://www.theaudiodb.com/api/v1/json/%1/album-mb.php?i=%2").arg(AudioDBKey, group));
        enqueue({byGroup, 1024 * 1024, [this, state, title, artist, fanart](QByteArray data, QString error) {
            const auto found = error.isEmpty() ? parseAudioDBCandidates(data) : QVector<ArtCandidate>();
            if (!found.isEmpty()) { state->all += found; return fanart(); }
            enqueue({audioDBSearchURL(title, artist), 1024 * 1024, [state, fanart](QByteArray data, QString error) {
                if (error.isEmpty()) state->all += parseAudioDBCandidates(data);
                fanart();
            }});
        }});
    };
    // Other editions' indexes, one after another.
    auto next = std::make_shared<std::function<void()>>();
    *next = [this, state, audioDB, next] {
        if (state->editions.isEmpty()) { audioDB(); *next = nullptr; return; }
        const QString id = state->editions.takeFirst(), label = state->labels.takeFirst();
        enqueue({QUrl("https://coverartarchive.org/release/" + id), 2 * 1024 * 1024, [state, label, next](QByteArray data, QString error) {
            if (error.isEmpty()) state->all += parseCoverCandidates(data, label);
            if (*next) (*next)();
        }, 0, "application/json"});
    };
    enqueue({QUrl("https://coverartarchive.org/release-group/" + group), 2 * 1024 * 1024,
             [this, state, group, next](QByteArray index, QString error) {
        const QString chosen = error.isEmpty() ? releaseIdInIndex(index) : QString();
        if (error.isEmpty()) state->all += parseCoverCandidates(index, QString());
        const QUrl browse("https://musicbrainz.org/ws/2/release?release-group=" + group + "&fmt=json&limit=100");
        enqueue({browse, 4 * 1024 * 1024, [state, chosen, next](QByteArray data, QString error) {
            if (error.isEmpty())
                for (const auto &edition : parseEditions(data)) {
                    if (edition.first == chosen) continue;
                    if (state->editions.size() >= 5) break;
                    state->editions << edition.first; state->labels << edition.second;
                }
            (*next)();
        }});
    }, 0, "application/json"});
}

void MusicLookupClient::enqueue(Request request) {
    m_queue.push_back(std::move(request));
    pump();
}

void MusicLookupClient::pump() {
    if (m_busy || m_queue.empty()) return;
    m_busy = true;
    Request request = std::move(m_queue.front());
    m_queue.pop_front();
    const qint64 wait = QDateTime::currentDateTimeUtc().msecsTo(m_nextRequest.value(request.url.host(), QDateTime()));
    QTimer::singleShot(std::max<qint64>(0, qint64(wait * m_timeScale)), this, [this, request] { perform(request); });
}

QString MusicLookupClient::errorFor(int status, const QUrl &url) const {
    if (status == 404 && url.host() == "coverartarchive.org") return "No artwork is available for this edition. Try another result.";
    return QString("The service is unavailable (%1). Try again later.").arg(status);
}

void MusicLookupClient::perform(Request request) {
    QNetworkRequest req(request.url);
    const QString host = request.url.host();
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setRawHeader("Accept", !request.accept.isEmpty() ? request.accept : host == "coverartarchive.org" ? QByteArray("image/*") : QByteArray("application/json"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setTransferTimeout(25'000);
    QNetworkReply *reply = m_nam->get(req);

    auto buffer = std::make_shared<QByteArray>();
    auto tooLarge = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::readyRead, reply, [reply, buffer, tooLarge, limit = request.limit] {
        buffer->append(reply->readAll());
        if (buffer->size() > limit) { *tooLarge = true; reply->abort(); }
    });
    // Hard cap on the whole transfer (45 s resource timeout).
    QTimer::singleShot(45'000, reply, [reply] { if (reply->isRunning()) reply->abort(); });

    connect(reply, &QNetworkReply::finished, this, [this, reply, buffer, tooLarge, request, host]() mutable {
        reply->deleteLater();
        // Minimum gap after every request, even failed ones; MusicBrainz allows one per second.
        const QDateTime gap = QDateTime::currentDateTimeUtc().addMSecs(host == "musicbrainz.org" ? 1100 : 350);
        if (m_nextRequest.value(host) < gap) m_nextRequest[host] = gap;
        auto finish = [this](const DataCallback &done, QByteArray data, QString error) {
            m_busy = false;
            done(std::move(data), std::move(error));
            pump();
        };
        buffer->append(reply->readAll());
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (*tooLarge) return finish(request.done, {}, "The download is too large to import.");
        if (status == 429 || status == 503) {
            const QByteArray header = reply->rawHeader("Retry-After");
            bool ok = false;
            double delay = header.trimmed().toDouble(&ok);
            if (!ok) {
                const QDateTime when = QLocale::c().toDateTime(QString::fromLatin1(header).trimmed().replace(" GMT", ""), "ddd, dd MMM yyyy HH:mm:ss");
                delay = when.isValid() ? QDateTime::currentDateTimeUtc().msecsTo(QDateTime(when.date(), when.time(), QTimeZone::utc())) / 1000.0 : 5;
            }
            delay = std::max(1.0, delay);
            m_nextRequest[host] = QDateTime::currentDateTimeUtc().addMSecs(qint64(delay * 1000));
            const int seconds = int(std::ceil(delay));
            if (request.attempt < MaxRetries && seconds <= MaxAutoRetryWait) {
                // Brief overload (LRCLIB answers with 503 + Retry-After: 1): retry quietly with a growing pad.
                ++request.attempt;
                m_nextRequest[host] = m_nextRequest[host].addMSecs(500 * request.attempt);
                m_busy = false;
                m_queue.push_front(std::move(request));
                pump();
                return;
            }
            const QString message = status == 503
                ? QStringLiteral("The service is busy right now. Try searching again in a moment.")
                : QString("The service asked us to wait %1 %2 before searching again.").arg(seconds).arg(seconds == 1 ? "second" : "seconds");
            return finish(request.done, {}, message);
        }
        if (reply->error() != QNetworkReply::NoError && status == 0)
            return finish(request.done, {}, "Couldn’t reach the service. Check your connection and try again.");
        if (status < 200 || status >= 300) return finish(request.done, {}, errorFor(status, request.url));
        finish(request.done, *buffer, {});
    });
}
