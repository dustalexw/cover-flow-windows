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
    void makesParametersPerMedia() {
        AnalogFX::Settings s;
        AnalogFX::Context c;
        c.playing = true;
        auto vinyl = AnalogFX::make(s, AnalogFX::Media::Vinyl, c);
        QVERIFY(vinyl.vinylColor == 1 && vinyl.surfaceNoise > 0 && vinyl.hiss == 0 && vinyl.noiseOn);
        auto eight = AnalogFX::make(s, AnalogFX::Media::EightTrack, c);
        QVERIFY(eight.tapeColor == 1 && eight.crosstalk > 0 && eight.trackWander > 0 && eight.tapeAge >= 0.35f);
        auto cd = AnalogFX::make(s, AnalogFX::Media::CD, c);
        QVERIFY(cd.cdColor == 1 && cd.cdScratches == 0 && cd.surfaceNoise == 0);
        s.enabled = false;
        QVERIFY(!AnalogFX::make(s, AnalogFX::Media::Vinyl, c).active());
        // A 45 on a turntable set to 33⅓ plays slow; the pitch fader is clamped to its range.
        s.enabled = true; s.speed = "33";
        c.recordSpeed = "45";
        QVERIFY(std::abs(AnalogFX::make(s, AnalogFX::Media::Vinyl, c).transportRate - (100.0 / 3) / 45) < 1e-9);
        s.pitch = 0.5; c.recordSpeed = "33";
        QVERIFY(std::abs(AnalogFX::make(s, AnalogFX::Media::Cassette, c).transportRate - 1.08) < 1e-9);
        QCOMPARE(AnalogFX::make(s, AnalogFX::Media::CD, c).transportRate, 1.0);
        // A 78 is shellac.
        c.recordSpeed = "78";
        QVERIFY(AnalogFX::make(s, AnalogFX::Media::Vinyl, c).shellac);
    }
    void programChangeDropsTheMusicOut() {
        AnalogFX::DSP dsp(48000);
        AnalogFX::Settings s;
        AnalogFX::Context c; c.playing = true;
        dsp.apply(AnalogFX::make(s, AnalogFX::Media::EightTrack, c));
        std::vector<float> buf(4800 * 2, 0.5f);
        dsp.process(buf.data(), 4800);
        c.programChanges = 1;
        dsp.apply(AnalogFX::make(s, AnalogFX::Media::EightTrack, c));
        std::fill(buf.begin(), buf.end(), 0.5f);
        dsp.process(buf.data(), 4800);
        // 50–100 ms in, the head is moving and the music is gone (only the clunk's tail).
        double sum = 0;
        for (int i = 2400; i < 4800; ++i) sum += std::abs(buf[2 * i]);
        QVERIFY2(sum / 2400 < 0.05, qPrintable(QString::number(sum / 2400)));
    }
    void scratchingPlaysTheHand() {
        // A held, still record is silent; pulled back it plays the past.
        AnalogFX::DSP dsp(48000);
        AnalogFX::Parameters p; p.noiseOn = true;
        dsp.apply(p);
        std::vector<float> buf(48000 * 2);
        for (int i = 0; i < 48000; ++i) buf[2 * i] = buf[2 * i + 1] = 0.5f * float(std::sin(2 * std::numbers::pi * 440 * i / 48000.0));
        dsp.process(buf.data(), 48000);
        dsp.setScratch({true, 0, false, 0});
        std::vector<float> held(9600 * 2, 0.f);
        dsp.process(held.data(), 9600);
        QVERIFY2(rms(held, 2 * 4800) < 0.01, qPrintable(QString::number(rms(held, 2 * 4800))));
        dsp.setScratch({true, -0.5, false, 0});
        std::fill(held.begin(), held.end(), 0.f);
        dsp.process(held.data(), 9600);
        QVERIFY2(rms(held) > 0.02, qPrintable(QString::number(rms(held))));
        dsp.setScratch({});
        QVERIFY(!dsp.scratchActive());
    }
    void scratchedCDSkips() {
        AnalogFX::DSP dsp(48000);
        AnalogFX::Settings s; s.cdScratches = 2; s.intensity = 3; s.cdDrive = 0;
        AnalogFX::Context c; c.playing = true;
        dsp.apply(AnalogFX::make(s, AnalogFX::Media::CD, c));
        // A rising ramp: any stutter or held sample shows up as a step back or a flat run.
        std::vector<float> buf(48000 * 2 * 10);
        for (int i = 0; i < 480000; ++i) buf[2 * i] = buf[2 * i + 1] = float(i % 48000) / 48000.f * 0.5f;
        dsp.process(buf.data(), 480000);
        int errors = 0;
        for (int i = 48000; i < 480000; ++i) {
            const float d = buf[2 * i] - buf[2 * (i - 1)];
            if ((d < -0.001f && i % 48000 != 0) || d == 0) ++errors;
        }
        QVERIFY2(errors > 100, qPrintable(QString::number(errors)));
    }
    void picksMediaAutomatically() {
        QCOMPARE(::automaticMedia(1975, std::nullopt), QString("vinyl"));
        QCOMPARE(::automaticMedia(1986, std::nullopt), QString("cassette"));
        QCOMPARE(::automaticMedia(2004, std::nullopt), QString("cd"));
        QCOMPARE(::automaticMedia(std::nullopt, std::nullopt), QString("cd"));
        QCOMPARE(::automaticMedia(2010, QString("Rock / Vinyl")), QString("vinyl"));
        QCOMPARE(::automaticMedia(1970, QString("Mixtape")), QString("cassette"));
        QCOMPARE(::automaticMedia(1972, QString("Rock; 8-Track")), QString("eightTrack"));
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
