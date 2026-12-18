#include "audio/AnalogFX.h"
#include "audio/VisualizerSignal.h"
#include "core/Model.h"
#include <QtTest>
#include <cmath>
#include <numbers>

static double rms(const std::vector<float> &v, size_t from = 0) {
    double s = 0;
    for (size_t i = from; i < v.size(); ++i) s += double(v[i]) * v[i];
    return std::sqrt(s / std::max<size_t>(1, v.size() - from));
}

class TestAnalog : public QObject {
    Q_OBJECT
private slots:
    void vinylAddsSurfaceNoiseToSilence() {
        AnalogFX::DSP dsp(48000);
        AnalogFX::Parameters p;
        p.surfaceNoise = 1; p.dust = 1; p.noiseOn = true;
        dsp.apply(p);
        std::vector<float> buf(48000 * 2, 0.f);
        dsp.process(buf.data(), 48000);
        const double level = rms(buf, 24000);
        QVERIFY2(level > 0.001 && level < 0.2, qPrintable(QString::number(level)));
    }
    void noiseFadesWhenStopped() {
        AnalogFX::DSP dsp(48000);
        AnalogFX::Parameters p;
        p.hiss = 1; p.noiseOn = true;
        dsp.apply(p);
        std::vector<float> buf(48000 * 2, 0.f);
        dsp.process(buf.data(), 48000);
        QVERIFY(dsp.noiseEnvelope() > 0.99f);
        p.noiseOn = false; p.fadeSeconds = 0.5;
        dsp.apply(p);
        std::fill(buf.begin(), buf.end(), 0.f);
        dsp.process(buf.data(), 48000);
        QCOMPARE(dsp.noiseEnvelope(), 0.f);
        QVERIFY(rms(buf, 2 * 30000) < 1e-6);   // silent after the 0.5 s fade
    }
    void cassetteBendsPitchGently() {
        // A 1 kHz tone through wow and flutter stays close to its level.
        AnalogFX::DSP dsp(48000);
        AnalogFX::Parameters p;
        p.wowFlutter = 1; p.tapeColor = 1; p.noiseOn = true;
        dsp.apply(p);
        std::vector<float> buf(48000 * 2);
        for (int i = 0; i < 48000; ++i) buf[2 * i] = buf[2 * i + 1] = 0.5f * float(std::sin(2 * std::numbers::pi * 1000 * i / 48000.0));
        dsp.process(buf.data(), 48000);
        const double level = rms(buf, 9600);
        QVERIFY2(std::abs(level - 0.3536) < 0.03, qPrintable(QString::number(level)));
    }
    void inactiveParametersAreQuiet() {
        AnalogFX::Parameters p;
        QVERIFY(!p.active());
        p.tapeColor = 1;
        QVERIFY(p.active());
        QCOMPARE(AnalogFX::DSP::wowDepth(0), 0.0);
        QVERIFY(AnalogFX::DSP::wowDepth(1) <= 0.0015 + 1e-9);      // up to 0.15 %
        QVERIFY(AnalogFX::DSP::flutterDepth(1) <= 0.0008 + 1e-9);   // up to 0.08 %
    }
    void picksMediaAutomatically() {
        QCOMPARE(::automaticMedia(1975, std::nullopt), QString("vinyl"));
        QCOMPARE(::automaticMedia(1986, std::nullopt), QString("cassette"));
        QCOMPARE(::automaticMedia(2004, std::nullopt), QString("cd"));
        QCOMPARE(::automaticMedia(std::nullopt, std::nullopt), QString("cd"));
        QCOMPARE(::automaticMedia(2010, QString("Rock / Vinyl")), QString("vinyl"));
        QCOMPARE(::automaticMedia(1970, QString("Mixtape")), QString("cassette"));
    }
    void visualizerHearsATone() {
        VisualizerSignal sig;
        std::vector<float> buf(2048 * 2);
        for (int f = 0; f < 30; ++f) {
            for (int i = 0; i < 2048; ++i) {
                const float v = 0.5f * float(std::sin(2 * std::numbers::pi * 100 * (f * 2048 + i) / 48000.0));
                buf[2 * i] = buf[2 * i + 1] = v;
            }
            sig.update(buf.data(), 2048, 1.0 / 60, true, 48000);
        }
        int loudest = 0;
        for (int b = 1; b < VisualizerSignal::BandCount; ++b) if (sig.bands[b] > sig.bands[loudest]) loudest = b;
        QVERIFY(VisualizerSignal::frequency(loudest) <= 100 && VisualizerSignal::frequency(loudest + 1) >= 100);
        QVERIFY(sig.bass > 0.5f);
        QVERIFY(sig.treble < sig.bass);
    }
};

QTEST_GUILESS_MAIN(TestAnalog)
#include "tst_analog.moc"
