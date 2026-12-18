#include "AnalogFX.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace AnalogFX {
namespace {
constexpr double TwoPi = 2 * std::numbers::pi;
constexpr float RumbleGain = 0.22f;   // ≈ −40 dBFS RMS, 20–40 Hz
constexpr float DragGain = 0.022f;    // ≈ −40 dBFS RMS surface friction
constexpr float HissGain = 0.0077f;   // ≈ −40 dBFS RMS for Type I
constexpr float ClicksPerSecondAtFull = 5;   // 300 a minute

float hermite(float xm1, float x0, float x1, float x2, float frac) {
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2 * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * frac + c2) * frac + c1) * frac + x0;
}

// 4-point Hermite read `offset` samples behind the write position.
float hermite(const std::vector<float> &buf, int write, double offset, int mask) {
    const int whole = int(offset);
    const float frac = float(offset - whole);
    const int i0 = (write - whole) & mask;
    return hermite(buf[(i0 + 1) & mask], buf[i0], buf[(i0 - 1) & mask], buf[(i0 - 2) & mask], frac);
}

float cartridgeBassDB(Cartridge c) { return c == Cartridge::MovingMagnet ? 1.2f : c == Cartridge::MovingCoil ? 0.f : -3.f; }
void cartridgePresence(Cartridge c, double &db, double &hz, double &q) {
    switch (c) {
    case Cartridge::MovingMagnet: db = 1.5; hz = 11000; q = 1.2; break;
    case Cartridge::MovingCoil: db = 2.5; hz = 14000; q = 0.9; break;
    case Cartridge::Ceramic: db = 4; hz = 3200; q = 0.8; break;
    }
}
double cartridgeTop(Cartridge c) { return c == Cartridge::MovingMagnet ? 18500 : c == Cartridge::MovingCoil ? 21000 : 8000; }
float cartridgeDistortion(Cartridge c) { return c == Cartridge::Ceramic ? 2.5f : c == Cartridge::MovingCoil ? 0.8f : 1.f; }
float hissFloor(NoiseReduction n) { return n == NoiseReduction::Off ? 1.f : n == NoiseReduction::DolbyB ? 0.32f : 0.1f; }
}

Media mediaFromString(const std::string &s) {
    if (s == "vinyl") return Media::Vinyl;
    if (s == "cassette") return Media::Cassette;
    if (s == "eightTrack") return Media::EightTrack;
    return Media::CD;
}

double Settings::transportRate(Media media, const std::string &recordSpeed) const {
    if (!enabled) return 1;
    const double fader = 1 + std::clamp(pitch, -pitchRange, pitchRange);
    switch (media) {
    case Media::Vinyl: return rpm(speed) / rpm(recordSpeed.empty() ? speed : recordSpeed) * fader;
    case Media::Cassette: case Media::EightTrack: return fader;
    default: return 1;
    }
}

Parameters make(const Settings &s, Media media, const Context &c) {
    Parameters p;
    const std::string record = c.recordSpeed.empty() ? s.speed : c.recordSpeed;
    p.scratching = c.scratching;
    p.rotationSeconds = 60 / Settings::rpm(record);
    p.tapeType = s.tapeType;
    p.fadeSeconds = std::clamp(s.fadeSeconds, 0.02, 3.0);
    const bool runout = c.runningOut && s.runout && media == Media::Vinyl;
    p.noiseOn = c.playing || c.scratching || runout || !s.autoMute;
    if (!s.enabled) return p;
    auto unit = [](double v) { return float(std::clamp(std::isfinite(v) ? v : 0, 0.0, 1.0)); };
    const double intensity = std::clamp(std::isfinite(s.intensity) ? s.intensity : 1, 0.0, 3.0);
    auto amount = [&](double v) { return float(std::clamp(std::isfinite(v) ? v : 0, 0.0, Settings::SliderMax) * intensity); };
    auto scale = [](double v, double standard) { return float(std::clamp(std::isfinite(v) ? v : standard, 0.0, Settings::SliderMax) / standard); };
    const Settings d;   // the defaults are the standard sound
    p.transportRate = s.transportRate(media, record);
    switch (media) {
    case Media::Vinyl: {
        p.surfaceNoise = amount(s.surfaceNoise);
        p.dust = amount(s.dust);
        p.vinylColor = 1;
        p.rumbleScale = scale(s.rumble, d.rumble);
        p.crackle = amount(s.crackle);
        p.warpScale = scale(s.warp, d.warp) * float(intensity);
        p.grooveWear = scale(s.grooveWear, d.grooveWear);
        p.trebleWear = unit((s.grooveWear - d.grooveWear) / (1 - d.grooveWear));
        p.stereoWidth = unit(s.stereoWidth);
        p.cartridge = s.cartridge;
        p.shellac = record == "78";
        p.needleDrop = s.needleDrop;
        p.hum = amount(s.hum);
        const double late = std::clamp((c.sidePosition - 0.5) / 0.5, 0.0, 1.0);
        p.innerGroove = float(late * late) * amount(s.innerGroove);
        p.runout = runout;
        break;
    }
    case Media::Cassette:
        p.hiss = amount(s.hiss);
        p.wowFlutter = amount(s.wowFlutter);
        p.tapeColor = 1;
        p.flutterScale = scale(s.flutter, d.flutter);
        p.saturationScale = scale(s.saturation, d.saturation);
        p.dropouts = amount(s.dropouts);
        p.azimuthScale = scale(s.azimuth, d.azimuth);
        p.tapeAge = unit(s.tapeAge);
        p.printThrough = amount(s.printThrough);
        p.noiseReduction = s.noiseReduction;
        p.hum = amount(s.hum);
        p.transportNoise = amount(s.transportNoise);
        p.sideFlips = s.autoReverse ? c.sideFlips : 0;
        break;
    case Media::EightTrack:
        // 3¾ ips on a quarter of the tape's width: hissier, wobblier and duller than a
        // cassette, with the next program bleeding through.
        p.hiss = amount(s.eightHiss);
        p.wowFlutter = amount(s.eightWow);
        p.tapeColor = 1;
        p.tapeType = TapeType::TypeI;
        p.flutterScale = 1.4f;
        p.saturationScale = scale(s.saturation, d.saturation) * 1.2f;
        p.dropouts = amount(s.dropouts) * 1.5f;
        p.azimuthScale = 1.5f;
        p.tapeAge = std::max(0.35f, unit(s.tapeAge));
        p.hum = amount(s.hum);
        p.transportNoise = amount(s.transportNoise) * 1.3f;
        p.crosstalk = amount(s.crosstalk);
        p.trackWander = amount(s.trackWander);
        p.squeal = amount(s.squeal);
        p.programChanges = s.programChange ? c.programChanges : 0;
        break;
    case Media::CD:
        if (!s.cdEnabled) break;
        p.cdColor = 1;
        p.cdDrive = amount(s.cdDrive);
        p.cdScratches = amount(s.cdScratches);
        p.cdAntiSkip = s.cdAntiSkip;
        p.cdConverter = s.cdConverter;
        p.cdMegaBass = s.cdMegaBass;
        p.cdPreEmphasis = s.cdPreEmphasis;
        if (s.cdMechanics) { p.cdSpinUps = c.cdSpinUps; p.cdTrayLoads = c.cdTrayLoads; p.cdSeeks = c.cdSeeks; }
        p.hum = amount(s.hum);
        break;
    }
    p.humFrequency = s.humFrequency;
    return p;
}

const std::vector<Preset> &vinylConditions() {
    static const std::vector<Preset> presets = [] {
        auto v = [](double a, double b, double c, double d, double e, double f) {
            return std::vector<std::pair<const char *, double>>{{"analog.vinyl.surfaceNoise", a}, {"analog.vinyl.dust", b},
                {"analog.vinyl.rumble", c}, {"analog.vinyl.crackle", d}, {"analog.vinyl.warp", e}, {"analog.vinyl.grooveWear", f}};
        };
        return std::vector<Preset>{{"mint", "Mint", v(0.08, 0.04, 0.3, 0, 0.1, 0.1)},
                                   {"good", "Good (Default)", v(0.25, 0.15, 0.5, 0, 0.35, 0.25)},
                                   {"worn", "Well Played", v(0.45, 0.4, 0.6, 0.3, 0.55, 0.55)},
                                   {"thrift", "Thrift Store Find", v(0.7, 0.7, 0.75, 0.65, 0.8, 0.85)}};
    }();
    return presets;
}

const std::vector<Preset> &cassetteConditions() {
    static const std::vector<Preset> presets = [] {
        auto v = [](double a, double b, double c, double d, double e, double f, double g) {
            return std::vector<std::pair<const char *, double>>{{"analog.cassette.hiss", a}, {"analog.cassette.wowFlutter", b},
                {"analog.cassette.flutter", c}, {"analog.cassette.saturation", d}, {"analog.cassette.dropouts", e},
                {"analog.cassette.azimuth", f}, {"analog.cassette.tapeAge", g}};
        };
        return std::vector<Preset>{{"fresh", "Fresh from the Shrink-wrap", v(0.12, 0.04, 0.4, 0.4, 0, 0.1, 0)},
                                   {"played", "Played (Default)", v(0.2, 0.1, 0.5, 0.5, 0.1, 0.3, 0)},
                                   {"worn", "Worn Out", v(0.35, 0.3, 0.6, 0.65, 0.35, 0.55, 0.4)},
                                   {"dashboard", "Left on the Dashboard", v(0.45, 0.6, 0.8, 0.8, 0.55, 0.8, 0.65)}};
    }();
    return presets;
}

const std::vector<Preset> &cdConditions() {
    static const std::vector<Preset> presets = {{"pristine", "Pristine (Default)", {{"analog.cd.scratches", 0}}},
                                                {"light", "Light Scratches", {{"analog.cd.scratches", 0.2}}},
                                                {"library", "Library Copy", {{"analog.cd.scratches", 0.6}}},
                                                {"coaster", "Coaster", {{"analog.cd.scratches", 1.5}}}};
    return presets;
}

void Biquad::set(Kind kind, double frequency, double q, double sampleRate, double db) {
    const double w0 = TwoPi * std::min(frequency, sampleRate * 0.49) / sampleRate;
    const double cw = std::cos(w0), alpha = std::sin(w0) / (2 * q);
    double c0, c1, c2, c3, c4, c5;
    switch (kind) {
    case LowPass: c0 = (1 - cw) / 2; c1 = 1 - cw; c2 = (1 - cw) / 2; c3 = 1 + alpha; c4 = -2 * cw; c5 = 1 - alpha; break;
    case HighPass: c0 = (1 + cw) / 2; c1 = -(1 + cw); c2 = (1 + cw) / 2; c3 = 1 + alpha; c4 = -2 * cw; c5 = 1 - alpha; break;
    case BandPass: c0 = alpha; c1 = 0; c2 = -alpha; c3 = 1 + alpha; c4 = -2 * cw; c5 = 1 - alpha; break;
    default: {
        const double a = std::pow(10, db / 40);
        c0 = 1 + alpha * a; c1 = -2 * cw; c2 = 1 - alpha * a; c3 = 1 + alpha / a; c4 = -2 * cw; c5 = 1 - alpha / a;
    }
    }
    b0 = float(c0 / c3); b1 = float(c1 / c3); b2 = float(c2 / c3); a1 = float(c4 / c3); a2 = float(c5 / c3);
}

DSP::DSP(double sampleRate) { configure(sampleRate); }

double DSP::wowDepth(float a) { return a <= 0 ? 0 : (0.0005 + 0.001 * a) * std::min(1.0, a * 10.0); }
double DSP::flutterDepth(float a) { return a <= 0 ? 0 : (0.0002 + 0.0006 * a) * std::min(1.0, a * 10.0); }

void DSP::configure(double fs) {
    m_rate = fs;
    m_smoothing = float(1 - std::exp(-1 / (0.05 * fs)));
    m_baseDelay = float(0.004 * fs);
    std::fill(m_delayL.begin(), m_delayL.end(), 0.f);
    std::fill(m_delayR.begin(), m_delayR.end(), 0.f);
    m_write = 0;
    std::fill(m_historyL.begin(), m_historyL.end(), 0.f);
    std::fill(m_historyR.begin(), m_historyR.end(), 0.f);
    m_historyWrite = m_historyCount = 0;
    m_scratchFadeStep = float(1 / (0.005 * fs));
    m_scratchOmega = 1 / (0.006 * fs);
    m_scratchLevelStep = float(1 - std::exp(-1 / (0.0015 * fs)));
    m_scratchCrackleDecay = float(std::exp(-1 / (0.0004 * fs)));
    m_scratchGrit = Biquad(Biquad::BandPass, 2500, 0.8, fs);
    m_scratchRub = Biquad(Biquad::HighPass, 2000, 0.7, fs);
    for (auto &b : m_tapeLowPass) b.set(Biquad::LowPass, 15000, 0.6, fs);
    for (auto &b : m_headBump) b.set(Biquad::Peaking, 65, 1.4, fs, 1.8);
    for (auto &b : m_tapeSubsonic) b.set(Biquad::HighPass, 28, 0.7, fs);
    for (auto &b : m_preEmphasis) b.set(Biquad::Peaking, 6000, 0.5, fs, 6);
    for (auto &b : m_deEmphasis) b.set(Biquad::Peaking, 6000, 0.5, fs, -6);
    m_rollOffType = -1;
    m_azimuth = 0.00006 * fs;
    m_dropoutCoefficient = float(1 - std::exp(-TwoPi * 2000 / fs));
    m_sideHighPass.set(Biquad::HighPass, 150, 0.7, fs);
    for (auto &b : m_hissHighPass) b.set(Biquad::HighPass, 1800, 0.6, fs);
    m_hissType = -1;
    updateHissContour(m_p.tapeType);
    m_rumble.set(Biquad::BandPass, 30, 0.9, fs);
    for (auto &b : m_crackleBand) b.set(Biquad::BandPass, 3500, 0.7, fs);
    m_printCoefficient = float(1 - std::exp(-TwoPi * 4000 / fs));
    m_cdFilter[0].set(Biquad::LowPass, 18500, 1.3, fs); m_cdFilter[1].set(Biquad::LowPass, 18500, 1.3, fs);
    m_cdFilter[2].set(Biquad::LowPass, 19500, 0.6, fs); m_cdFilter[3].set(Biquad::LowPass, 19500, 0.6, fs);
    for (auto &b : m_megaBass) b.set(Biquad::Peaking, 70, 0.7, fs, 9);
    for (auto &b : m_emphasis) b.set(Biquad::Peaking, 10000, 0.6, fs, 7);
    m_servoBand.set(Biquad::BandPass, 3200, 1.5, fs);
    m_seekBand.set(Biquad::BandPass, 2600, 2.5, fs);
    m_crossBand.set(Biquad::HighPass, 250, 0.7, fs);
    m_crossLow.set(Biquad::LowPass, 3500, 0.7, fs);
    m_mechanismBand[0].set(Biquad::BandPass, 260, 1.2, fs);
    m_mechanismBand[1].set(Biquad::BandPass, 310, 1.2, fs);
    m_musicLevelCoefficient = float(1 - std::exp(-1 / (0.04 * fs)));
    m_toneCartridge = -1;
    updateTone(m_p);
    for (auto &b : m_dragHighPass) b.set(Biquad::HighPass, 350, 0.7, fs);
    for (auto &b : m_dragLowPass) b.set(Biquad::LowPass, 5000, 0.7, fs);
}

void DSP::updateHissContour(TapeType t) {
    if (int(t) == m_hissType) return;
    m_hissType = int(t);
    for (auto &b : m_hissPresence) {
        const float z1 = b.z1, z2 = b.z2;
        b.set(Biquad::Peaking, 8500, 0.8, m_rate, hissPresenceDB(t));
        b.z1 = z1; b.z2 = z2;
    }
}

// Points the cartridge's filters at the settings, when they change.
void DSP::updateTone(const Parameters &p) {
    if (m_toneCartridge == int(p.cartridge) && m_toneWear == p.trebleWear && m_toneShellac == int(p.shellac)) return;
    m_toneCartridge = int(p.cartridge); m_toneWear = p.trebleWear; m_toneShellac = int(p.shellac);
    double top = cartridgeTop(p.cartridge) * (1 - 0.55 * double(p.trebleWear));
    if (p.shellac) top = std::min(top, 6000.0);
    double db, hz, q;
    cartridgePresence(p.cartridge, db, hz, q);
    m_cartridgeBass.set(Biquad::Peaking, 110, 0.7, m_rate, cartridgeBassDB(p.cartridge));
    for (auto &b : m_cartridgePresence) b.set(Biquad::Peaking, hz, q, m_rate, db);
    for (auto &b : m_cartridgeTop) b.set(Biquad::LowPass, top, 0.7, m_rate);
}

void DSP::thump(float amplitude, double seconds) {
    m_thumpAmplitude = amplitude;
    m_thumpDecay = float(std::exp(-1 / (seconds * m_rate)));
    m_thumpPhase = 0;
}

void DSP::apply(const Parameters &next) {
    const bool wasOn = m_p.noiseOn;
    const int wasFlips = m_p.sideFlips, wasPrograms = m_p.programChanges;
    const int wasSpins = m_p.cdSpinUps, wasTray = m_p.cdTrayLoads, wasSeeks = m_p.cdSeeks;
    m_p = next;
    updateHissContour(next.tapeType);
    if (m_rollOffType != int(next.tapeType) || m_rollOffAge != next.tapeAge) {
        m_rollOffType = int(next.tapeType); m_rollOffAge = next.tapeAge;
        // An old tape loses up to half its top end.
        const double cutoff = rollOff(next.tapeType) * (1 - 0.5 * double(next.tapeAge));
        for (auto &b : m_tapeLowPass) b.set(Biquad::LowPass, cutoff, 0.6, m_rate);
    }
    updateTone(next);
    // The cassette turns over to side B: a clunk, and the music drops out a moment.
    if (next.sideFlips != wasFlips && next.sideFlips != 0 && next.tapeColor > 0) {
        thump(0.09f, 0.025);
        trigger(0.14f, 5, 0.15f);
        trigger(0.06f, 2, -0.3f);
        m_flipLength = int(0.45 * m_rate); m_flipRemaining = m_flipLength;
    }
    // An 8-track changing program: the foil splice ticks past the sensor, the solenoid
    // throws the head over with a ka-chunk, and the music is gone a moment.
    if (next.programChanges != wasPrograms && next.programChanges != 0 && next.tapeColor > 0) {
        trigger(0.05f, 1, 0.4f);
        thump(0.14f, 0.04);
        trigger(0.2f, 6, -0.1f);
        trigger(0.09f, 3, 0.2f);
        m_flipLength = int(0.8 * m_rate); m_flipRemaining = m_flipLength;
    }
    // A CD: the tray pulls in with a clunk, the disc spins up with a rising whine and the
    // laser focuses with a couple of ticks; a seek is a quick servo buzz.
    if (next.cdColor > 0) {
        if (next.cdTrayLoads != wasTray && next.cdTrayLoads != 0) { thump(0.07f, 0.03); trigger(0.09f, 4, 0); }
        if (next.cdSpinUps != wasSpins && next.cdSpinUps != 0) {
            m_spinLength = int(1.1 * m_rate); m_spinRemaining = m_spinLength;
            trigger(0.02f, 0.8f, 0.1f);
        }
        if (next.cdSeeks != wasSeeks && next.cdSeeks != 0) {
            m_seekLength = int(0.14 * m_rate); m_seekRemaining = m_seekLength;
            trigger(0.015f, 0.6f, -0.1f);
        }
    }
    // The arm lifting when a record stops.
    if (next.needleDrop && wasOn && !next.noiseOn && next.vinylColor > 0)
        trigger(0.025f + 0.04f * std::min(1.f, next.dust), 1.5f, 0);
    // Needle drop when a record starts playing.
    if (next.needleDrop && next.noiseOn && !wasOn && (next.surfaceNoise > 0 || next.dust > 0)) {
        thump(0.04f + 0.08f * std::max(next.surfaceNoise, next.dust), 0.03);
        trigger(0.05f + 0.1f * next.dust, 2.5f, 0);
    }
}

void DSP::setScratch(const ScratchControl &control, int futureFrames) {
    if (control.active && !m_scratchActive) {
        m_scratchPosition = 0;
        std::fill(std::begin(m_scratchDC), std::end(m_scratchDC), 0.f);
        m_scratchVelocity = std::clamp(std::isfinite(control.fromSpeed) ? control.fromSpeed : 0, 0.0, 2.0);
        m_scratchLevel = float(m_scratchVelocity);
        std::fill(std::begin(m_scratchTone), std::end(m_scratchTone), 0.f);
        m_scratchDirection = 0; m_scratchPeak = 0; m_scratchCounter = 0;
        m_scratchGrab = (m_historyWrite - 1) & HistoryMask;
    }
    m_scratchActive = control.active;
    if (!control.active) return;
    m_scratchTape = control.tape;
    const double wanted = control.offsetSeconds * m_rate;
    m_scratchLimitBack = -double(std::max(0, m_historyCount - 4));
    m_scratchLimitAhead = double(std::max(0, futureFrames - 3));
    m_scratchTarget = std::clamp(std::isfinite(wanted) ? wanted : 0, m_scratchLimitBack, m_scratchLimitAhead);
}

// One sample `i` frames from the grab: the past from history, the future beyond it.
void DSP::scratchSample(int i, float &l, float &r) const {
    if (i <= 0) {
        const int index = (m_scratchGrab + i) & HistoryMask;
        l = m_historyL[index]; r = m_historyR[index];
        return;
    }
    if (m_future && m_futureFrames > 0) {
        const int j = std::min(i - 1, m_futureFrames - 1);
        l = m_future[2 * j]; r = m_future[2 * j + 1];
        return;
    }
    l = m_historyL[m_scratchGrab]; r = m_historyR[m_scratchGrab];
}

void DSP::trigger(float amplitude, float decayMs, float pan) {
    Click c;
    c.amplitude = amplitude;
    c.decay = float(std::exp(-1 / (double(decayMs) * 0.001 * m_rate)));
    c.left = std::min(1.f, 1 - pan * 0.7f);
    c.right = std::min(1.f, 1 + pan * 0.7f);
    m_clicks[m_nextClick] = c;
    m_nextClick = (m_nextClick + 1) % int(m_clicks.size());
}

float DSP::render(Click &c, Noise &n) {
    if (c.amplitude <= 0.00001f) return 0;
    // A Dirac-like spike, then exponentially decaying crackle.
    const float s = c.first ? c.amplitude : c.amplitude * n.bipolar();
    c.first = false;
    c.amplitude *= c.decay;
    return s;
}

void DSP::process(float *io, int frames, const float *future, int futureFrames) {
    const Parameters p = m_p;
    m_future = future; m_futureFrames = future ? futureFrames : 0;
    const float k = m_smoothing;
    const double fs = m_rate;
    const float fadeStep = float(1 / (std::max(0.02, p.noiseOn ? std::min(p.fadeSeconds, 0.25) : p.fadeSeconds) * fs));
    const float envelopeTarget = p.noiseOn ? 1.f : 0.f;
    const float clickChance = ClicksPerSecondAtFull * p.dust / float(fs);
    const double rotationStep = 1 / (p.rotationSeconds * fs);
    const int mask = DelayLength - 1;
    const float sat = std::max(0.05f, saturation(p.tapeType) * p.saturationScale);
    const float crackleChance = (60 + 900 * p.crackle) / float(fs);
    // Hum is electrical, so it stays on the mains note whatever speed the platter runs at.
    const double humStep = TwoPi * p.humFrequency / std::max(0.25, p.transportRate) / fs;
    const double motorStep = TwoPi * 175 / fs;
    const int printDelay = int(1.2 * fs);
    const int crossDelay = int(7.3 * fs);
    const float errorChance = p.cdScratches * 0.6f / float(fs);   // up to one a second at 100 %
    const double spindleStep = TwoPi * 1250 / fs;
    const float chirpChance = p.squeal * 0.08f / float(fs);
    const float surfaceBoost = p.shellac ? 1.7f : 1.f;
    const float width = p.shellac ? 0.f : p.stereoWidth;
    const float grooveDistortion = 0.035f * (p.grooveWear + 6 * p.innerGroove) * cartridgeDistortion(p.cartridge) * (p.shellac ? 1.5f : 1.f);

    for (int i = 0; i < frames; ++i) {
        float &outL = io[2 * i], &outR = io[2 * i + 1];
        m_surface += (p.surfaceNoise - m_surface) * k;
        m_dust += (p.dust - m_dust) * k;
        m_hiss += (p.hiss - m_hiss) * k;
        m_wow += (p.wowFlutter - m_wow) * k;
        m_color += (p.tapeColor - m_color) * k;
        m_vinyl += (p.vinylColor - m_vinyl) * k;
        if (m_envelope < envelopeTarget) m_envelope = std::min(envelopeTarget, m_envelope + fadeStep);
        else if (m_envelope > envelopeTarget) m_envelope = std::max(envelopeTarget, m_envelope - fadeStep);

        // Wow and flutter: pitch deviation A·sin(φ) needs a delay of (A/ω)·cos(φ).
        m_delayL[m_write] = outL;
        m_delayR[m_write] = outR;
        double offset = m_baseDelay;
        if (m_wow > 0.0001f) {
            const double wd = wowDepth(m_wow), fd = flutterDepth(m_wow) * p.flutterScale;
            offset += fs * wd / (TwoPi * m_wowRate) * std::cos(m_wowPhase);
            offset += fs * fd * (0.5 / (TwoPi * m_flutterRate[0]) * std::cos(m_flutterPhase[0])
                                 + 0.3 / (TwoPi * m_flutterRate[1]) * std::cos(m_flutterPhase[1])
                                 + 0.2 / (TwoPi * m_flutterRate[2]) * std::cos(m_flutterPhase[2]));
        }
        if (m_vinyl > 0.0001f) {
            // The warp: a slow sway once a turn (and a little twice a turn).
            const double w = TwoPi / p.rotationSeconds;
            offset += fs * WarpDepth * double(m_vinyl * p.warpScale) / w * (std::cos(m_warpPhase) + 0.25 * std::cos(2 * m_warpPhase));
        }
        m_warpPhase += TwoPi / (p.rotationSeconds * fs);
        if (m_warpPhase > TwoPi) m_warpPhase -= TwoPi;
        m_wowPhase += TwoPi * m_wowRate / fs;
        for (int f = 0; f < 3; ++f) m_flutterPhase[f] += TwoPi * m_flutterRate[f] / fs;
        if (++m_modCounter >= 512) {
            // Rates wander: slow wow 0.5–1.5 Hz, stochastic flutter 5–12 Hz.
            m_modCounter = 0;
            m_wowRate = std::clamp(m_wowRate + double(m_noise.bipolar()) * 0.01, 0.5, 1.5);
            for (int f = 0; f < 3; ++f) {
                m_flutterRate[f] = std::clamp(m_flutterRate[f] + double(m_noise.bipolar()) * 0.15, 5.0, 12.0);
                if (m_flutterPhase[f] > TwoPi) m_flutterPhase[f] -= TwoPi;
            }
            if (m_wowPhase > TwoPi) m_wowPhase -= TwoPi;
        }
        float l = hermite(m_delayL, m_write, offset, mask);
        // A tape head a hair off azimuth: the right track lags a few hundredths of a ms.
        float r = hermite(m_delayR, m_write, offset + m_azimuth * double(m_color * p.azimuthScale), mask);
        m_write = (m_write + 1) & mask;

        // Tape: the head bump, treble emphasised into saturation and back out (so loud
        // highs compress first), then the tape type's roll-off.
        if (m_color > 0.0001f) {
            float tl = m_headBump[0].process(m_tapeSubsonic[0].process(l)), tr = m_headBump[1].process(m_tapeSubsonic[1].process(r));
            tl = m_preEmphasis[0].process(tl); tr = m_preEmphasis[1].process(tr);
            tl = std::tanh(sat * tl) / sat; tr = std::tanh(sat * tr) / sat;
            tl = m_deEmphasis[0].process(tl); tr = m_deEmphasis[1].process(tr);
            l += (tl - l) * m_color; r += (tr - r) * m_color;
            // Dropouts: worn oxide briefly loses the treble (and a little level).
            if (m_dropoutStep == 0 && p.dropouts > 0 && m_noise.unit() < 0.15f * p.dropouts / float(fs)) {
                m_dropoutPhase = 0;
                m_dropoutStep = 1 / ((0.03 + 0.09 * double(m_noise.unit())) * fs);
                const float depth = 0.35f + 0.5f * m_noise.unit();
                m_dropoutDepth[0] = depth;
                m_dropoutDepth[1] = std::min(0.9f, depth * (0.6f + 0.8f * m_noise.unit()));
            }
            m_dropoutLow[0] += (l - m_dropoutLow[0]) * m_dropoutCoefficient;
            m_dropoutLow[1] += (r - m_dropoutLow[1]) * m_dropoutCoefficient;
            if (m_dropoutStep > 0) {
                const float shape = float(std::sin(std::numbers::pi * m_dropoutPhase));
                const float dip = shape * shape * m_color;
                l = m_dropoutLow[0] * (1 - 0.3f * m_dropoutDepth[0] * dip) + (l - m_dropoutLow[0]) * (1 - m_dropoutDepth[0] * dip);
                r = m_dropoutLow[1] * (1 - 0.3f * m_dropoutDepth[1] * dip) + (r - m_dropoutLow[1]) * (1 - m_dropoutDepth[1] * dip);
                m_dropoutPhase += m_dropoutStep;
                if (m_dropoutPhase >= 1) m_dropoutStep = 0;
            }
        }
        const float fl = m_tapeLowPass[0].process(l), fr = m_tapeLowPass[1].process(r);
        l += (fl - l) * m_color; r += (fr - r) * m_color;

        // Vinyl: bass cut to mono (as records are), a little crosstalk, a trace of
        // second-harmonic groove distortion, and the cartridge's tone.
        if (m_vinyl > 0.0001f) {
            const float mid = (l + r) * 0.5f, side = (l - r) * 0.5f;
            const float narrowed = m_sideHighPass.process(side) * width;
            float m = mid + grooveDistortion * mid * mid;
            const float blocked = m - m_grooveDC[0] + 0.9987f * m_grooveDC[1];   // block the distortion's DC
            m_grooveDC[0] = m; m_grooveDC[1] = blocked;
            m = m_cartridgeBass.process(blocked);
            float vl = m + narrowed, vr = m - narrowed;
            vl = m_cartridgeTop[0].process(m_cartridgePresence[0].process(vl));
            vr = m_cartridgeTop[1].process(m_cartridgePresence[1].process(vr));
            l += (vl - l) * m_vinyl; r += (vr - r) * m_vinyl;
        }

        // The history (stops while the record is held).
        if (!m_scratchActive) {
            m_historyL[m_historyWrite] = l; m_historyR[m_historyWrite] = r;
            m_historyWrite = (m_historyWrite + 1) & HistoryMask;
            if (m_historyCount < HistoryLength) ++m_historyCount;
        }
        // Print-through: the layer of tape wound against this one magnetised it a little,
        // so what played a second ago sounds again, faint and dull.
        if (p.printThrough > 0 && m_color > 0.0001f && m_historyCount > printDelay) {
            const int index = (m_historyWrite - 1 - printDelay) & HistoryMask;
            m_printLow[0] += (m_historyL[index] - m_printLow[0]) * m_printCoefficient;
            m_printLow[1] += (m_historyR[index] - m_printLow[1]) * m_printCoefficient;
            const float level = 0.04f * p.printThrough * m_color;
            l += m_printLow[0] * level; r += m_printLow[1] * level;
        }
        // 8-track: the next program faintly underneath, and the head drifting between tracks.
        if (p.crosstalk > 0 && m_color > 0.0001f && m_historyCount > crossDelay) {
            const int index = (m_historyWrite - 1 - crossDelay) & HistoryMask;
            const float bleed = m_crossLow.process(m_crossBand.process((m_historyL[index] + m_historyR[index]) * 0.5f));
            const float level = 0.03f * p.crosstalk * m_color;
            l += bleed * level; r += bleed * level * 0.8f;
        }
        if (p.trackWander > 0) {
            if (++m_wanderCounter >= 256) {
                m_wanderCounter = 0;
                m_wander = std::clamp(m_wander * 0.998 + double(m_noise.bipolar()) * 0.03, -1.0, 1.0);
            }
            const float g = 1 + 0.17f * p.trackWander * float(m_wander);
            l *= g; r *= g;
        }
        // Compact Disc: the converter, Mega Bass, undecoded emphasis, and errors.
        if (p.cdColor > 0) {
            if (p.cdConverter != CDConverter::Modern) {
                if (p.cdConverter == CDConverter::Philips14) {
                    // 14 bits without dither: a grainy quantisation in quiet passages.
                    const float step = 2.f / 16384;
                    l = std::round(l / step) * step; r = std::round(r / step) * step;
                }
                // A steep analogue brick-wall filter just under 20 kHz, ringing a little.
                l = m_cdFilter[2].process(m_cdFilter[0].process(l)); r = m_cdFilter[3].process(m_cdFilter[1].process(r));
            }
            if (p.cdPreEmphasis) { l = m_emphasis[0].process(l); r = m_emphasis[1].process(r); }
            if (p.cdMegaBass) {
                l = m_megaBass[0].process(l); r = m_megaBass[1].process(r);
                l = std::tanh(l * 0.9f) / 0.9f; r = std::tanh(r * 0.9f) / 0.9f;
            }
            if (m_cdError == CDError::None && p.cdScratches > 0 && m_envelope > 0.5f && m_historyCount > int(0.3 * fs)
                && m_noise.unit() < errorChance) {
                const float u = m_noise.unit();
                if (p.cdAntiSkip) {
                    m_cdError = CDError::Dropout;
                    m_errorTotal = int((0.01 + 0.03 * double(m_noise.unit())) * fs);
                } else if (u < 0.6f) {
                    // The laser jumps back a moment and repeats it.
                    m_cdError = CDError::Stutter;
                    m_stutterLength = std::max(64, int((0.04 + 0.11 * double(m_noise.unit())) * fs));
                    m_stutterStart = (m_historyWrite - 1 - m_stutterLength) & HistoryMask;
                    m_stutterPosition = 0;
                    m_errorTotal = m_stutterLength * (1 + int(m_noise.unit() * 3.99f));
                } else {
                    m_cdError = CDError::Glitch;
                    m_holdEvery = 6 + int(m_noise.unit() * 26);
                    m_holdCounter = 0;
                    m_errorTotal = int((0.03 + 0.06 * double(m_noise.unit())) * fs);
                    trigger(0.03f, 0.4f, m_noise.bipolar());
                }
                m_errorRemaining = m_errorTotal;
            }
            if (m_errorRemaining > 0) {
                switch (m_cdError) {
                case CDError::Stutter: {
                    const int index = (m_stutterStart + m_stutterPosition % m_stutterLength) & HistoryMask;
                    l = m_historyL[index]; r = m_historyR[index];
                    ++m_stutterPosition;
                    break;
                }
                case CDError::Glitch:
                    if (m_holdCounter == 0) { m_heldL = l; m_heldR = r; }
                    m_holdCounter = (m_holdCounter + 1) % m_holdEvery;
                    l = m_heldL; r = m_heldR;
                    break;
                case CDError::Dropout: {
                    // Out and back in over 2 ms each.
                    const float edge = float(std::min(m_errorTotal - m_errorRemaining, m_errorRemaining)) / float(0.002 * fs);
                    const float g = 1 - std::min(1.f, edge);
                    l *= g; r *= g;
                    break;
                }
                case CDError::None: break;
                }
                if (--m_errorRemaining == 0) m_cdError = CDError::None;
            }
        }
        if (p.noiseReduction != NoiseReduction::Off)
            m_musicLevel += (std::min(1.f, std::abs(l) + std::abs(r)) - m_musicLevel) * m_musicLevelCoefficient;

        // The record held by hand: play the recent past (or what's next) at the hand's speed.
        if (m_scratchActive || m_scratchGain > 0) {
            m_scratchGain = m_scratchActive ? std::min(1.f, m_scratchGain + m_scratchFadeStep) : std::max(0.f, m_scratchGain - m_scratchFadeStep);
            if (m_scratchActive) {
                // A critically damped spring, so the coarse steps of a mouse become a smooth speed.
                const double w = m_scratchOmega;
                m_scratchVelocity += w * w * (m_scratchTarget - m_scratchPosition) - 2 * w * m_scratchVelocity;
                m_scratchPosition = std::clamp(m_scratchPosition + m_scratchVelocity, m_scratchLimitBack, m_scratchLimitAhead + 1);
            } else {
                m_scratchVelocity *= 0.999;
            }
            const int base = int(std::floor(m_scratchPosition));
            const float frac = float(m_scratchPosition - base);
            float am, bm, a0, b0, a1, b1, a2, b2;
            scratchSample(base - 1, am, bm); scratchSample(base, a0, b0);
            scratchSample(base + 1, a1, b1); scratchSample(base + 2, a2, b2);
            float hl = hermite(am, a0, a1, a2, frac), hr = hermite(bm, b0, b1, b2, frac);

            const double speed = std::min(4.0, std::abs(m_scratchVelocity));
            if (--m_scratchCounter <= 0) {
                m_scratchCounter = 32;
                // Slow, the sound sinks and darkens (a tape head even more than a stylus);
                // fast, the cut-off falls so the sped-up music doesn't alias.
                const double cutoff = m_scratchTape ? (speed < 1 ? 120 + 11880 * std::pow(speed, 1.5) : 12000 / speed)
                                                    : (speed < 1 ? 300 + 15700 * speed : 16000 / speed);
                m_scratchToneCoefficient = float(1 - std::exp(-TwoPi * std::min(cutoff, 0.45 * fs) / fs));
            }
            // Output follows the speed: a still record is silent, a fast flick is louder.
            const float levelTarget = float(std::min(1.4, m_scratchTape ? std::pow(speed, 1.2) : speed));
            m_scratchLevel += (levelTarget - m_scratchLevel) * m_scratchLevelStep;
            const float c = m_scratchToneCoefficient;
            m_scratchTone[0] += (hl - m_scratchTone[0]) * c; m_scratchTone[1] += (m_scratchTone[0] - m_scratchTone[1]) * c;
            m_scratchTone[2] += (hr - m_scratchTone[2]) * c; m_scratchTone[3] += (m_scratchTone[2] - m_scratchTone[3]) * c;
            hl = m_scratchTone[1] * m_scratchLevel; hr = m_scratchTone[3] * m_scratchLevel;
            const float moving = float(std::min(1.5, speed));
            if (m_scratchTape) {
                // Tape rubbing past the head: hiss that comes and goes with the speed.
                const float rub = m_scratchRub.process(m_noise.gaussian()) * 0.006f * moving;
                hl += rub; hr += rub;
                hl = std::tanh(1.4f * hl) / 1.4f; hr = std::tanh(1.4f * hr) / 1.4f;
            } else {
                // The needle dragging in the groove: grit and crackle that grow with speed,
                // and a tick each time the hand reverses a fast stroke.
                const float grit = m_scratchGrit.process(m_noise.gaussian()) * 0.02f * moving;
                if (m_noise.unit() < float(speed * 90 / fs))
                    m_scratchCrackle = std::max(m_scratchCrackle, (0.01f + 0.05f * m_noise.unit()) * moving);
                const double direction = m_scratchVelocity > 0.02 ? 1.0 : m_scratchVelocity < -0.02 ? -1.0 : m_scratchDirection;
                if (direction != m_scratchDirection) {
                    if (m_scratchPeak > 0.6) m_scratchCrackle = std::max(m_scratchCrackle, float(0.03 * std::min(2.0, m_scratchPeak)));
                    m_scratchDirection = direction; m_scratchPeak = 0;
                }
                m_scratchPeak = std::max(m_scratchPeak, speed);
                const float crackle = m_scratchCrackle * m_noise.bipolar();
                m_scratchCrackle *= m_scratchCrackleDecay;
                hl += grit + crackle; hr += grit * 0.9f + crackle * 0.8f;
                // The mixer's channel pushed a little hard, as DJs do.
                hl = std::tanh(1.8f * hl) / 1.8f; hr = std::tanh(1.8f * hr) / 1.8f;
            }
            // A held record sits on one sample; block the DC so letting go never thumps.
            const float yl = hl - m_scratchDC[0] + 0.9995f * m_scratchDC[2], yr = hr - m_scratchDC[1] + 0.9995f * m_scratchDC[3];
            m_scratchDC[0] = hl; m_scratchDC[1] = hr; m_scratchDC[2] = yl; m_scratchDC[3] = yr;
            l += (yl - l) * m_scratchGain; r += (yr - r) * m_scratchGain;
        }

        // Noise beds (faded with playback) and one-shots and the transport (never faded).
        const float env = m_envelope;
        float nl = 0, nr = 0, ml = 0, mr = 0;
        if (env > 0) {
            if (m_surface > 0.0001f || m_dust > 0.0001f || p.runout) {
                m_rotation += rotationStep;
                if (m_rotation >= 1) {
                    m_rotation -= 1;
                    // Locked in the run-out groove: the stylus jumps back with a thump each turn.
                    if (p.runout) { thump(0.05f, 0.035); trigger(0.05f, 3, 0); }
                    // The same scratch, once every turn.
                    if (m_dust > 0.0001f) {
                        m_scratch = Click();
                        m_scratch.amplitude = 0.06f * std::sqrt(m_dust) * env;
                        m_scratch.decay = float(std::exp(-1 / (0.0012 * fs)));
                        m_scratch.left = 1; m_scratch.right = 0.7f;
                        m_scratchNoise = Noise(m_scratchSeed);
                    }
                }
            }
            if (m_surface > 0.0001f) {
                const float a = m_surface * std::sqrt(m_surface);
                // Rumble is mostly mono; drag swells a little with the record's eccentricity.
                const float rum = m_rumble.process(m_noise.gaussian()) * RumbleGain * a * p.rumbleScale;
                const float swell = 1 + 0.25f * float(std::sin(TwoPi * m_rotation));
                const float dl = m_dragLowPass[0].process(m_dragHighPass[0].process(m_noise.gaussian()));
                const float dr = m_dragLowPass[1].process(m_dragHighPass[1].process(m_noise.gaussian()));
                nl += rum + dl * DragGain * a * swell * surfaceBoost;
                nr += rum + dr * DragGain * a * swell * surfaceBoost;
            }
            if (p.crackle > 0 && m_vinyl > 0.0001f) {
                // Fine crackle: a constant fizz of tiny ticks, denser as it rises.
                float cl = 0, cr = 0;
                if (m_noise.unit() < crackleChance) {
                    const float u = m_noise.unit();
                    const float tick = (0.002f + 0.012f * u * u) * m_noise.bipolar();
                    const float pan = m_noise.unit();
                    cl = tick * (1 - 0.6f * pan); cr = tick * (0.4f + 0.6f * pan);
                }
                const float amount = std::sqrt(p.crackle) * m_vinyl * surfaceBoost;
                nl += m_crackleBand[0].process(cl) * 4 * amount;
                nr += m_crackleBand[1].process(cr) * 4 * amount;
            }
            if (p.transportNoise > 0 && m_color > 0.0001f) {
                // The capstan motor's whine, wavering a little, and the mechanism's rumble.
                m_motorWobble = std::clamp(m_motorWobble * 0.9995 + double(m_noise.bipolar()) * 0.0002, -0.02, 0.02);
                m_motorPhase += motorStep * (1 + m_motorWobble);
                if (m_motorPhase > TwoPi) m_motorPhase -= TwoPi;
                const float whine = float(std::sin(m_motorPhase) + 0.4 * std::sin(2 * m_motorPhase)) * 0.0012f;
                const float amount = p.transportNoise * m_color;
                nl += (whine + m_mechanismBand[0].process(m_noise.gaussian()) * 0.004f) * amount;
                nr += (whine * 0.8f + m_mechanismBand[1].process(m_noise.gaussian()) * 0.004f) * amount;
            }
            if (p.squeal > 0) {
                // The pinch roller or pressure pad chirping now and then.
                if (m_chirpLevel < 0.0001f && m_noise.unit() < chirpChance) {
                    m_chirpLevel = 1;
                    m_chirpPitch = 2200 + 1400 * double(m_noise.unit());
                    m_chirpDecay = float(std::exp(-1 / ((0.08 + 0.25 * double(m_noise.unit())) * fs)));
                }
                if (m_chirpLevel > 0.0001f) {
                    m_chirpPhase += TwoPi * m_chirpPitch * (1 + 0.01 * std::sin(m_chirpPhase * 0.0013)) / fs;
                    if (m_chirpPhase > TwoPi) m_chirpPhase -= TwoPi;
                    const float shape = m_chirpLevel * (1 - m_chirpLevel) * 4;
                    const float c = float(std::sin(m_chirpPhase)) * 0.006f * std::min(1.f, p.squeal) * shape;
                    nl += c; nr += c * 0.7f;
                    m_chirpLevel *= m_chirpDecay;
                }
            }
            if (p.cdDrive > 0 && p.cdColor > 0) {
                // The spindle's whine wavers with the disc's speed; the servo hisses.
                m_spindlePhase += spindleStep * (1 + 0.01 * std::sin(m_rotation * TwoPi));
                if (m_spindlePhase > TwoPi) m_spindlePhase -= TwoPi;
                m_rotation += 3.5 / fs;
                if (m_rotation >= 1) m_rotation -= 1;
                const float whine = float(std::sin(m_spindlePhase)) * 0.0007f;
                const float servo = m_servoBand.process(m_noise.gaussian()) * 0.0012f;
                nl += (whine + servo) * p.cdDrive; nr += (whine * 0.9f + servo) * p.cdDrive;
            }
            if (p.hum > 0) {
                // A ground loop: the mains note and its first harmonics, quietly.
                m_humPhase += humStep;
                if (m_humPhase > TwoPi) m_humPhase -= TwoPi;
                const float h = float(std::sin(m_humPhase) + 0.5 * std::sin(2 * m_humPhase) + 0.25 * std::sin(3 * m_humPhase)) * 0.006f * p.hum * p.hum;
                nl += h; nr += h;
            }
            if (m_dust > 0.0001f && m_noise.unit() < clickChance) {
                // Mostly faint ticks, occasionally a loud pop.
                const float u = m_noise.unit();
                const float amplitude = (0.006f + 0.45f * u * u * u * u) * (0.35f + 0.65f * m_dust) * env;
                trigger(amplitude, 0.5f + 2.5f * m_noise.unit(), m_noise.bipolar());
            }
            if (m_hiss > 0.0001f) {
                float a = m_hiss * std::sqrt(m_hiss) * HissGain * hissLevel(p.tapeType);
                if (p.noiseReduction != NoiseReduction::Off) {
                    // Quiet passages get the full reduction; loud ones let hiss back through
                    // under the music, so it breathes.
                    const float floor = hissFloor(p.noiseReduction);
                    a *= floor + (1 - floor) * std::min(1.f, m_musicLevel * 2.5f) * 0.7f;
                }
                nl += m_hissPresence[0].process(m_hissHighPass[0].process(m_noise.gaussian())) * a;
                nr += m_hissPresence[1].process(m_hissHighPass[1].process(m_noise.gaussian())) * a;
            }
        }
        for (Click &c : m_clicks) {
            if (c.amplitude <= 0.00001f) continue;
            const float s = render(c, m_noise);
            ml += s * c.left; mr += s * c.right;
        }
        if (m_scratch.amplitude > 0.00001f) {
            const float s = render(m_scratch, m_scratchNoise);
            ml += s * m_scratch.left; mr += s * m_scratch.right;
        }
        if (m_spinRemaining > 0) {
            // Spin-up: the motor's whine rising as the disc comes up to speed.
            const double t = 1 - double(m_spinRemaining) / m_spinLength;
            m_spinPhase += TwoPi * (120 + 1100 * t * t) / fs;
            if (m_spinPhase > TwoPi) m_spinPhase -= TwoPi;
            const float s = float(std::sin(m_spinPhase) + 0.3 * std::sin(2 * m_spinPhase)) * 0.006f * float(std::sin(std::numbers::pi * t));
            ml += s; mr += s;
            // Two focus ticks as the laser finds the disc.
            if (m_spinRemaining == m_spinLength / 2 || m_spinRemaining == m_spinLength / 2 - int(0.06 * fs)) trigger(0.012f, 0.5f, 0.2f);
            --m_spinRemaining;
        }
        if (m_seekRemaining > 0) {
            // The sled moving and the servo buzzing as the laser seeks.
            const float t = float(m_seekRemaining) / float(m_seekLength);
            const float buzz = m_seekBand.process(m_noise.gaussian()) * 0.012f * t * (1 - t) * 4;
            ml += buzz; mr += buzz * 0.85f;
            --m_seekRemaining;
        }
        if (m_thumpAmplitude > 0.00001f) {
            m_thumpPhase += float(TwoPi * 48 / fs);
            const float t = m_thumpAmplitude * std::sin(m_thumpPhase);
            m_thumpAmplitude *= m_thumpDecay;
            ml += t; mr += t;
        }
        if (m_flipRemaining > 0) {
            // Out over 20 ms, back in over the last 60 ms.
            const int done = m_flipLength - m_flipRemaining;
            const int fadeIn = int(0.06 * fs);
            const float g = done < int(0.02 * fs) ? 1 - float(done) / float(0.02 * fs)
                          : m_flipRemaining < fadeIn ? 1 - float(m_flipRemaining) / float(fadeIn) : 0.f;
            l *= g; r *= g;
            --m_flipRemaining;
        }
        outL = l + nl * env + ml;
        outR = r + nr * env + mr;
    }
}
}
