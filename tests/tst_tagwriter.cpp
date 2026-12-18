#include "core/TagWriter.h"
#include "core/LibraryStore.h"
#include "TestAudio.h"

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

#include <fileref.h>
#include <tpropertymap.h>

static TagLib::PropertyMap props(const QString &path) {
    TagLib::FileRef f(QFile::encodeName(path).constData());
    return f.isNull() ? TagLib::PropertyMap() : f.file()->properties();
}
static QString first(const TagLib::PropertyMap &m, const char *key) {
    return m.contains(key) && !m[key].isEmpty() ? QString::fromStdString(m[key].front().to8Bit(true)) : QString();
}

class TestTagWriter : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString wav(const QString &name) {
        const QString p = m_dir.filePath(name);
        writeWav(p, 0.2);
        TagLib::FileRef f(QFile::encodeName(p).constData());
        TagLib::PropertyMap m;
        m["TITLE"] = TagLib::String("Old Title");
        m["ARTIST"] = TagLib::String("Someone");
        m["TRACKNUMBER"] = TagLib::String("3/12");
        m["DATE"] = TagLib::String("1997-05-21");
        f.file()->setProperties(m);
        f.save();
        return p;
    }
private slots:
    void writesAndVerifiesTags() {
        const QString p = wav("a.wav");
        bool changed = false;
        QString error;
        QVERIFY2(TagWriter::writeTagsFile(p, {{"TITLE", "New Title"}, {"TRACKNUMBER", "4"}, {"GENRE", "Jazz"}}, &changed, &error), qPrintable(error));
        QVERIFY(changed);
        const auto m = props(p);
        QCOMPARE(first(m, "TITLE"), QString("New Title"));
        QCOMPARE(first(m, "TRACKNUMBER"), QString("4/12"));     // keeps the total
        QCOMPARE(first(m, "GENRE"), QString("Jazz"));
        QCOMPARE(first(m, "ARTIST"), QString("Someone"));       // untouched
        // No temporary copies left behind.
        QCOMPARE(QDir(m_dir.path()).entryList({".coverflow-*"}, QDir::Files | QDir::Hidden).size(), 0);
    }
    void leavesMatchingValuesAlone() {
        const QString p = wav("b.wav");
        const QDateTime before = QFileInfo(p).lastModified();
        bool changed = true;
        QString error;
        // Same leading track number and same year: nothing to write, file untouched.
        QVERIFY2(TagWriter::writeTagsFile(p, {{"TRACKNUMBER", "3"}, {"DATE", "1997"}}, &changed, &error), qPrintable(error));
        QVERIFY(!changed);
        QCOMPARE(QFileInfo(p).lastModified(), before);
        QCOMPARE(first(props(p), "DATE"), QString("1997-05-21"));
    }
    void removesClearedValues() {
        const QString p = wav("c.wav");
        bool changed = false;
        QString error;
        QVERIFY2(TagWriter::writeTagsFile(p, {{"ARTIST", ""}}, &changed, &error), qPrintable(error));
        QVERIFY(changed);
        QVERIFY(first(props(p), "ARTIST").isEmpty());
    }
    void rejectsUnsupportedAndMissing() {
        bool changed = false;
        QString error;
        QVERIFY(!TagWriter::writeTagsFile(m_dir.filePath("nope.xyz"), {{"TITLE", "x"}}, &changed, &error));
        QVERIFY(!TagWriter::writeTagsFile(m_dir.filePath("missing.wav"), {{"TITLE", "x"}}, &changed, &error));
        QVERIFY(error.contains("missing"));
    }
    void preparesArtwork() {
        QImage img(64, 32, QImage::Format_RGB32);
        img.fill(Qt::red);
        QByteArray png;
        QBuffer b(&png); b.open(QIODevice::WriteOnly); img.save(&b, "PNG");
        auto art = TagWriter::prepare(png);
        QVERIFY(art);
        QCOMPARE(art->mimeType, QString("image/png"));
        QCOMPARE(art->width, 64);
        QByteArray bmp;
        QBuffer b2(&bmp); b2.open(QIODevice::WriteOnly); img.save(&b2, "BMP");
        art = TagWriter::prepare(bmp);
        QVERIFY(art);
        QCOMPARE(art->mimeType, QString("image/jpeg"));
        QVERIFY(!TagWriter::prepare("not an image"));
    }
    void embedsArtwork() {
        if (!TagWriter::canEmbedArtwork()) QSKIP("TagLib 1.x can't write pictures through complex properties");
        const QString p = wav("d.wav");
        QImage img(40, 40, QImage::Format_RGB32);
        img.fill(Qt::blue);
        QByteArray png;
        QBuffer b(&png); b.open(QIODevice::WriteOnly); img.save(&b, "PNG");
        const auto report = TagWriter::embed(*TagWriter::prepare(png), {p, p});
        QVERIFY2(report.failures.isEmpty(), qPrintable(report.failures.join("; ")));
        QCOMPARE(report.updated, 1);    // duplicates are written once
        QCOMPARE(first(props(p), "TITLE"), QString("Old Title"));
        QCOMPARE(report.summary(), QString("Artwork embedded in 1 audio file."));
    }
    void libraryKeepsUnknownKeys() {
        // Keys written by newer Mac versions (formatImages, …) survive a load/save.
        QFile file(QStringLiteral(TEST_DATA_DIR "/mac-library-extras.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        LibraryStore store;
        QVERIFY(store.fromJson(QJsonDocument::fromJson(file.readAll()).object()));
        const Album &a = store.albums().front();
        QVERIFY(a.backImage());
        QCOMPARE(a.backImage()->file, QString("x-back.jpg"));
        QCOMPARE(a.imagesOfKind("disc").size(), 1);
        const QJsonObject out = store.toJson();
        const QJsonObject album = out["albums"].toArray()[0].toObject();
        QCOMPARE(album["formatImages"].toArray().size(), 1);
        QCOMPARE(album["extraImages"].toArray().size(), 2);
        QCOMPARE(out["tracks"].toArray()[0].toObject()["futureTrackKey"].toInt(), 7);
    }
};

QTEST_GUILESS_MAIN(TestTagWriter)
#include "tst_tagwriter.moc"
