#include "core/LibraryStore.h"
#include "core/MediaOrganizer.h"
#include "core/DemoLibrary.h"
#include "core/LibraryScanner.h"
#include "TestAudio.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include "core/AlbumScene.h"
#include <QElapsedTimer>
#include <QtTest>

using namespace MediaOrganizer;

static Item item(const QString &source, const QString &title, std::optional<int> track = std::nullopt,
                 std::optional<int> disc = std::nullopt, bool multiDisc = false) {
    Item i;
    i.trackID = QUuid::createUuid();
    i.source = source;
    i.artist = "Artist"; i.album = "Album"; i.title = title;
    i.trackNumber = track; i.discNumber = disc; i.multiDisc = multiDisc;
    return i;
}

class TestMedia : public QObject {
    Q_OBJECT
    QTemporaryDir m_data;
private slots:
    void growsASceneAroundTheCover() {
        QImage cover(400, 400, QImage::Format_RGB32);
        for (int y = 0; y < 400; ++y)
            for (int x = 0; x < 400; ++x) cover.setPixelColor(x, y, QColor((x * 7) % 256, (y * 3) % 256, ((x ^ y) * 2) % 256));
        QElapsedTimer t; t.start();
        const QImage scene = AlbumScene::generate(cover, AlbumScene::stableHash("album-1-scene-v5-0"));
        qInfo() << "scene in" << t.elapsed() << "ms";
        QCOMPARE(scene.size(), QSize(AlbumScene::Width, AlbumScene::Height));
        // The cover itself is kept, on the right.
        const QRect r = AlbumScene::coverRect(400, 400);
        QVERIFY(r.right() < AlbumScene::Width && r.center().x() > AlbumScene::Width / 2);
        // Same seed, same scene.
        QCOMPARE(AlbumScene::generate(cover, AlbumScene::stableHash("album-1-scene-v5-0")), scene);
        // Rendered under a dark panel, every pixel keeps the text readable.
        Palette::AlbumPalette colors{QColor("#101418"), QColor("#f4f1ea"), QColor("#b8b2a6"), QColor("#e0b25a")};
        const QImage shown = AlbumScene::render(scene, colors, 1.0);
        for (int y = 0; y < shown.height(); y += 37)
            for (int x = 0; x < shown.width(); x += 41)
                QVERIFY(Palette::contrast(shown.pixelColor(x, y), colors.foreground) >= 4.4);
    }

    void initTestCase() { qputenv("COVERFLOW_DATA_DIR", m_data.path().toUtf8()); }

    void sanitizesPathComponents() {
        QCOMPARE(sanitize("AC/DC: Live?", "x"), QString("AC_DC_ Live_"));
        QCOMPARE(sanitize("  ..hidden  ", "x"), QString("hidden"));
        QCOMPARE(sanitize("Trailing dots...", "x"), QString("Trailing dots"));
        QCOMPARE(sanitize("a\tb\nc", "x"), QString("a b c"));
        QCOMPARE(sanitize("CON", "x"), QString("_CON"));
        QCOMPARE(sanitize("nul.txt", "x"), QString("_nul.txt"));
        QCOMPARE(sanitize("Console", "x"), QString("Console"));
        QCOMPARE(sanitize("   ", "Unknown Artist"), QString("Unknown Artist"));
        QCOMPARE(sanitize(QString(200, 'a'), "x").size(), MaxComponentLength);
    }

    void buildsOrganizedPaths() {
        QCOMPARE(relativePath(item("/m/x.FLAC", "Song", 2)), QString("Artist/Album/02 Song.flac"));
        QCOMPARE(relativePath(item("/m/x.mp3", "Song", 3, 2, true)), QString("Artist/Album/2-03 Song.mp3"));
        QCOMPARE(relativePath(item("/m/x.mp3", "", std::nullopt)), QString("Artist/Album/Untitled.mp3"));
        Item blank = item("/m/x.ogg", "Song", 1);
        blank.artist = ""; blank.album = "";
        QCOMPARE(relativePath(blank), QString("Unknown Artist/Unknown Album/01 Song.ogg"));
    }

    void avoidsCollisions() {
        QSet<QString> taken;
        auto exists = [](const QString &p) { return p.endsWith("/01 Song.mp3", Qt::CaseInsensitive); };   // NTFS ignores case
        const QString a = destination(item("/m/a.mp3", "Song", 1), "/media", taken, exists);
        const QString b = destination(item("/m/b.mp3", "Song", 1), "/media", taken, exists);
        const QString c = destination(item("/m/c.MP3", "song", 1), "/media", taken, exists);
        QCOMPARE(a, QString("/media/Artist/Album/01 Song 2.mp3"));
        QCOMPARE(b, QString("/media/Artist/Album/01 Song 3.mp3"));
        QCOMPARE(c, QString("/media/Artist/Album/01 song 4.mp3"));   // same name in another case
    }

    void copiesAndMovesWithLyrics() {
        QTemporaryDir dir;
        const QString src = dir.path() + "/in";
        QDir().mkpath(src);
        QVERIFY(writeWav(src + "/one.wav", 0.2));
        QVERIFY(writeWav(src + "/two.wav", 0.2));
        QFile lrc(src + "/ONE.LRC");
        QVERIFY(lrc.open(QIODevice::WriteOnly)); lrc.write("[00:01.00]hi\n"); lrc.close();
        QCOMPARE(lyricsSidecar(src + "/one.wav"), src + "/ONE.LRC");

        const QString media = dir.path() + "/media";
        const Item one = item(src + "/one.wav", "One", 1), two = item(src + "/two.wav", "Two", 2);
        Outcome copied = perform({one}, media, Mode::Copy);
        QCOMPARE(copied.moved.size(), 1);
        QVERIFY(QFile::exists(src + "/one.wav"));
        QCOMPARE(copied.moved.value(one.trackID), media + "/Artist/Album/01 One.wav");
        QVERIFY(QFile::exists(media + "/Artist/Album/01 One.lrc"));
        QVERIFY(isInside(copied.moved.value(one.trackID), media));
        QVERIFY(!isInside(src + "/one.wav", media));

        Outcome moved = perform({two}, media, Mode::Move);
        QCOMPARE(moved.moved.size(), 1);
        QCOMPARE(moved.copiedInstead, 0);
        QVERIFY(!QFile::exists(src + "/two.wav"));
        QVERIFY(QFile::exists(media + "/Artist/Album/02 Two.wav"));

        // Already inside: left alone. Missing: reported.
        Item inside = item(media + "/Artist/Album/02 Two.wav", "Two", 2);
        Item missing = item(src + "/gone.wav", "Gone", 3);
        Outcome again = perform({inside, missing}, media, Mode::Copy);
        QVERIFY(again.moved.isEmpty());
        QCOMPARE(again.failures.size(), 1);
        QVERIFY(again.failures[0].contains("file not found"));
    }

    void organizesImportsIntoMediaFolder() {
        QTemporaryDir dir;
        const QString src = dir.path() + "/Some Folder";
        QDir().mkpath(src);
        QVERIFY(writeWav(src + "/a.wav", 0.3, 44100, 2, 440));
        QVERIFY(writeWav(src + "/b.wav", 0.4, 44100, 2, 660));
        LibraryStore store;
        store.setMediaOptions({true, Mode::Copy, dir.path() + "/Media"});
        QSignalSpy finished(&store, &LibraryStore::importFinished);
        QVERIFY(store.importPaths({src}));
        QVERIFY(finished.wait(15000));
        QVERIFY2(finished[0][1].toString().contains("Copied 2 files to your media folder"), qPrintable(finished[0][1].toString()));
        for (const Album &a : store.albums())
            for (const Track *t : store.tracksOf(a)) {
                QVERIFY2(t->path.startsWith(dir.path() + "/Media/Unknown Artist/Some Folder/"), qPrintable(t->path));
                QVERIFY(QFile::exists(t->path));
            }
        QVERIFY(QFile::exists(src + "/a.wav"));
        QVERIFY(store.tracksOutsideMediaFolder().isEmpty());

        // Organize Existing Music with Move: switch folders and bring everything across.
        store.setMediaOptions({true, Mode::Move, dir.path() + "/Other"});
        QCOMPARE(store.tracksOutsideMediaFolder().size(), 2);
        finished.clear();
        QVERIFY(store.organizeExisting());
        QVERIFY(finished.wait(15000));
        QCOMPARE(finished[0][0].toString(), QString("Moved 2 files to your media folder."));
        QVERIFY(store.tracksOutsideMediaFolder().isEmpty());
        QVERIFY(!QFile::exists(dir.path() + "/Media/Unknown Artist/Some Folder/a.wav"));
    }

    void synthesizesDemoAudio() {
        const QVector<float> s = DemoLibrary::synthesize(0, 1, 4.0);
        QCOMPARE(s.size(), int(4.0 * DemoLibrary::SampleRate));
        float peak = 0;
        for (float v : s) peak = std::max(peak, std::abs(v));
        QVERIFY(std::abs(peak - 0.85f) < 0.01f);
        QCOMPARE(s.first(), 0.f);   // faded in
        QTemporaryDir dir;
        QVERIFY(DemoLibrary::writeWav(s, DemoLibrary::SampleRate, dir.path() + "/t.wav"));
        const auto r = LibraryScanner::read(dir.path() + "/t.wav");
        QVERIFY(r.metadata);
        QVERIFY(std::abs(r.metadata->duration - 4.0) < 0.05);
    }

    void drawsDemoCovers() {
        for (int i = 0; i < DemoLibrary::AlbumCount; ++i) {
            const QImage img = DemoLibrary::drawCover(i, 300);
            QCOMPARE(img.size(), QSize(300, 300));
            // Not a flat colour.
            QVERIFY(img.pixel(20, 20) != img.pixel(150, 150) || img.pixel(150, 280) != img.pixel(150, 150));
        }
    }

    void addsAndReplacesDemoCollection() {
        QTemporaryDir dir;
        LibraryStore store;
        auto first = DemoLibrary::generate(dir.path());
        QVERIFY(first);
        QCOMPARE(first->size(), 5);
        QVector<Album> albums; QVector<Track> tracks;
        for (const auto &g : *first) { albums.append(g.album); tracks += g.tracks; }
        store.addGenerated(albums, tracks);
        QVERIFY(store.hasDemoContent());
        QCOMPARE(store.albums().size(), 5);
        QVERIFY(store.albums()[0].artworkFile);
        QCOMPARE(store.albums()[0].genre.value_or(""), QString("Demo"));
        // Rebuild replaces rather than adds.
        auto second = DemoLibrary::generate(dir.path());
        albums.clear(); tracks.clear();
        for (const auto &g : *second) { albums.append(g.album); tracks += g.tracks; }
        store.addGenerated(albums, tracks);
        QCOMPARE(store.albums().size(), 5);
        QVERIFY(QFile::exists(store.tracksOf(store.albums()[0]).first()->path));
        // Demo tracks are never organized.
        store.setMediaOptions({true, Mode::Copy, dir.path() + "/Media"});
        QVERIFY(store.tracksOutsideMediaFolder().isEmpty());
        store.removeDemoContent();
        QVERIFY(!store.hasDemoContent());
        QVERIFY(store.albums().isEmpty());
    }
};

QTEST_MAIN(TestMedia)
#include "tst_media.moc"
