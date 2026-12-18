#include "core/LastFm.h"
#include <QtTest>

class TestLastFm : public QObject {
    Q_OBJECT
private slots:
    void signatureSkipsFormat() {
        QCOMPARE(LastFm::signature({{"api_key", "k"}, {"method", "auth.getToken"}, {"format", "json"}}, "s"),
                 QString("fcb68e4c03131d77e8851e889687a441"));
    }
    void bodyIsSortedAndEscaped() {
        LastFm::Credentials c{"key", "secret", "sess", "me"};
        const QByteArray body = LastFm::requestBody("track.scrobble", {{"artist[0]", "AC/DC + Friends"}, {"track[0]", "Ça"}}, c);
        QVERIFY(body.startsWith("api_key=key&api_sig="));
        QVERIFY(body.contains("artist%5B0%5D=AC%2FDC%20%2B%20Friends"));
        QVERIFY(body.contains("&format=json&method=track.scrobble&sk=sess&track%5B0%5D=%C3%87a"));
    }
    void recordParameters() {
        LastFm::Record r{QUuid::createUuid(), "me", "A", "T", "Al", QString("AA"), 3, 201.7, 1700000000};
        const auto p = r.parameters();
        QCOMPARE(p["duration"], QString("201"));
        QCOMPARE(p["albumArtist"], QString("AA"));
        QCOMPARE(p["trackNumber"], QString("3"));
        QCOMPARE(p["timestamp"], QString("1700000000"));
    }
    void scrobblesAfterHalfOrFourMinutes() {
        LastFm::Progress p;
        p.duration = 100;
        p.update(0, true, 0, 1000);
        for (int s = 1; s <= 49; ++s) p.update(s, true, s, 1000 + s);
        QVERIFY(!p.claimScrobble());
        p.update(50, true, 50, 1050);
        QVERIFY(p.claimScrobble());
        QCOMPARE(*p.timestamp, qint64(1000));
        QVERIFY(!p.claimScrobble());               // once only

        LastFm::Progress longTrack;
        longTrack.duration = 1200;
        longTrack.update(0, true, 0, 0);
        for (int s = 10; s <= 240; s += 10) longTrack.update(s, true, s, s);
        QVERIFY(longTrack.claimScrobble());        // 4 minutes cap
    }
    void seeksAndPausesEarnNothing() {
        LastFm::Progress p;
        p.duration = 100;
        p.update(0, true, 0, 0);
        p.seek(80, 0.5);                            // jump ahead
        p.update(80.5, true, 1, 1);
        QVERIFY(p.listened < 1.5);
        p.update(81, false, 2, 2);
        p.update(81, false, 60, 60);                // paused for a minute
        QVERIFY(p.listened < 2);
        LastFm::Progress shortTrack;
        shortTrack.duration = 25;
        shortTrack.update(0, true, 0, 0);
        shortTrack.update(25, true, 25, 25);
        QVERIFY(!shortTrack.claimScrobble());       // 30 s minimum
    }
};

QTEST_GUILESS_MAIN(TestLastFm)
#include "tst_lastfm.moc"
