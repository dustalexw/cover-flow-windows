#include <QtTest>
#include <QTemporaryDir>
#include <cmath>
#include <random>
#include "core/Karaoke.h"
#include "audio/Decoder.h"

using namespace Karaoke;

namespace {
constexpr double Pi = 3.14159265358979323846;

// Two tones, different per channel, interleaved stereo.
std::vector<float> tone(int frames) {
    std::vector<float> out(size_t(frames) * 2);
    for (int i = 0; i < frames; ++i) {
        out[size_t(2 * i)] = float(0.4 * std::sin(2 * Pi * 440 * i / SampleRate));
        out[size_t(2 * i + 1)] = float(0.3 * std::sin(2 * Pi * 660 * i / SampleRate + 0.3));
    }
    return out;
}

std::vector<float> readAll(const QString &path) {
    Decoder d(SampleRate);
    if (!d.open(path)) return {};
    QByteArray pcm;
    while (d.read(pcm, 65536) > 0) {}
    const float *f = reinterpret_cast<const float *>(pcm.constData());
    return std::vector<float>(f, f + pcm.size() / qsizetype(sizeof(float)));
}

double rmsDifference(const std::vector<float> &a, const std::vector<float> &b, double scale, size_t from, size_t to) {
    double sum = 0;
    for (size_t i = from; i < to; ++i) { const double d = a[i] - scale * b[i]; sum += d * d; }
    return std::sqrt(sum / double(to - from));
}

MdxParameters testParameters() {
    MdxParameters p;
    p.compensate = 1; p.dimF = 1024; p.dimT = 4; p.fft = 2048; p.primaryStem = "Vocals";
    return p;
}
}

class TestKaraoke : public QObject {
    Q_OBJECT
private slots:
    void reflectsLikeTorch() {
        QCOMPARE(MdxSpectrum::reflected(-1, 5), 1);
        QCOMPARE(MdxSpectrum::reflected(-4, 5), 4);
        QCOMPARE(MdxSpectrum::reflected(5, 5), 3);
        QCOMPARE(MdxSpectrum::reflected(2, 5), 2);
    }

    void spectrumRoundTrips() {
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
        const int frames = 15360;
        std::vector<float> l(frames), r(frames);
        for (int i = 0; i < frames; ++i) { l[size_t(i)] = dist(rng); r[size_t(i)] = dist(rng); }
        MdxSpectrum s(2048, 1025);
        const auto packed = s.encode(l, r);
        QCOMPARE(packed.size(), size_t(4 * 1025 * (frames / 1024 + 1)));
        std::vector<float> l2, r2;
        QVERIFY(s.decode(packed, frames, l2, r2));
        float worst = 0;
        for (int i = 0; i < frames; ++i)
            worst = std::max({worst, std::abs(l2[size_t(i)] - l[size_t(i)]), std::abs(r2[size_t(i)] - r[size_t(i)])});
        QVERIFY2(worst < 1e-4f, qPrintable(QString::number(worst)));
        QVERIFY(!s.decode(packed, frames - 1024, l2, r2));
    }

    void readsUvrSettings() {
        const QString model = QStringLiteral(TEST_DATA_DIR "/karaoke/half.onnx");
        QString error;
        QFile flat(QStringLiteral(TEST_DATA_DIR "/karaoke/half.json"));
        QVERIFY(flat.open(QIODevice::ReadOnly));
        const auto p = parametersFor(model, flat.readAll(), &error);
        QVERIFY2(p.has_value(), qPrintable(error));
        QVERIFY(*p == testParameters());

        // A UVR catalog finds the entry by the model's hash.
        QJsonObject catalog{{uvrHash(model), testParameters().toJson()}, {"ffff", QJsonObject{}}};
        const auto fromCatalog = parametersFor(model, QJsonDocument(catalog).toJson(), &error);
        QVERIFY(fromCatalog && *fromCatalog == testParameters());

        // The bundled catalog only knows real UVR models.
        QVERIFY(!bundledCatalog().isEmpty());
        QVERIFY(!parametersFor(model, {}, &error));
        QVERIFY(error.contains("UVR JSON"));

        MdxParameters bad = testParameters();
        bad.primaryStem = "Drums";
        QVERIFY(!parametersFor(model, QJsonDocument(bad.toJson()).toJson(), &error));
        bad = testParameters(); bad.dimF = 2000;
        QVERIFY(!bad.valid());
    }

    void separatesIntoTwoStems() {
        QTemporaryDir dir;
        const QString source = dir.filePath("song.wav");
        const auto mix = tone(SampleRate * 2);
        QVERIFY(writeWav(source, mix, SampleRate, nullptr));
        // Stand-in model: "vocals" are half the spectrum.
        Runner half = [](const std::vector<float> &in, std::vector<float> &out, QString *) {
            out.resize(in.size());
            for (size_t i = 0; i < in.size(); ++i) out[i] = in[i] * 0.5f;
            return true;
        };
        double last = 0;
        Progress progress;
        progress.notify = [&](const QString &, double f) { QVERIFY(f >= last - 1e-9); last = f; };
        QString error;
        QVERIFY2(separate(source, dir.filePath("stems"), testParameters(), half, progress, &error), qPrintable(error));
        QCOMPARE(last, 1.0);
        const auto vocals = readAll(dir.filePath("stems/vocals.wav"));
        const auto instrumental = readAll(dir.filePath("stems/instrumental.wav"));
        QCOMPARE(vocals.size(), mix.size());
        QCOMPARE(instrumental.size(), mix.size());
        const size_t from = 4096, to = mix.size() - 4096;
        QVERIFY2(rmsDifference(vocals, mix, 0.5, from, to) < 0.003, qPrintable(QString::number(rmsDifference(vocals, mix, 0.5, from, to))));
        QVERIFY(rmsDifference(instrumental, mix, 0.5, from, to) < 0.003);
        QVERIFY(Decoder::isStemFolder(dir.filePath("stems")));
    }

    void cancels() {
        QTemporaryDir dir;
        QVERIFY(writeWav(dir.filePath("a.wav"), tone(SampleRate), SampleRate, nullptr));
        std::atomic_bool stop{true};
        Progress progress;
        progress.cancelled = &stop;
        QString error;
        Runner same = [](const std::vector<float> &in, std::vector<float> &out, QString *) { out = in; return true; };
        QVERIFY(!separate(dir.filePath("a.wav"), dir.filePath("stems"), testParameters(), same, progress, &error));
        QCOMPARE(error, QStringLiteral("Cancelled"));
        QVERIFY(!QFile::exists(dir.filePath("stems/vocals.wav")));
    }

    void runsAnOnnxModel() {
        if (!onnxAvailable()) QSKIP("Built without ONNX Runtime");
        QString error;
        const auto runner = onnxRunner(QStringLiteral(TEST_DATA_DIR "/karaoke/half.onnx"), testParameters(), &error);
        QVERIFY2(runner, qPrintable(error));
        std::vector<float> in(4 * 1024 * 16, 2.f), out;
        QVERIFY2(runner(in, out, &error), qPrintable(error));
        QCOMPARE(out.size(), in.size());
        QCOMPARE(out.front(), 1.f);
        // Settings that don't match the model's shape are refused.
        MdxParameters wrong = testParameters();
        wrong.dimF = 512;
        QVERIFY(!onnxRunner(QStringLiteral(TEST_DATA_DIR "/karaoke/half.onnx"), wrong, &error));
    }

    void mixesStemsWhilePlaying() {
        QTemporaryDir dir;
        std::vector<float> a(2000, 0.25f), b(2000, -0.5f);
        QVERIFY(writeWav(dir.filePath("instrumental.wav"), a, SampleRate, nullptr));
        QVERIFY(writeWav(dir.filePath("vocals.wav"), b, SampleRate, nullptr));
        Decoder d(SampleRate);
        QVERIFY(d.open(dir.path()));
        QVERIFY(std::abs(d.duration() - 1000.0 / SampleRate) < 0.001);
        Mix::set(1, 0);
        QByteArray out;
        QCOMPARE(d.read(out, 100), qint64(100));
        QCOMPARE(reinterpret_cast<const float *>(out.constData())[10], 0.25f);
        Mix::set(0.5f, 1);
        out.clear();
        QCOMPARE(d.read(out, 100), qint64(100));
        QCOMPARE(reinterpret_cast<const float *>(out.constData())[10], 0.125f - 0.5f);
        QVERIFY(d.seek(0));
        Mix::set(1, 0);
    }
};

QTEST_GUILESS_MAIN(TestKaraoke)
#include "tst_karaoke.moc"
