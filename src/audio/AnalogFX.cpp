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

float hermite(const std::vector<float> &buf, int write, double offset, int mask) {
    const int whole = int(offset);
    const float frac = float(offset - whole);
    const int i0 = (write - whole) & mask;
    const float xm1 = buf[(i0 + 1) & mask], x0 = buf[i0], x1 = buf[(i0 - 1) & mask], x2 = buf[(i0 - 2) & mask];
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2 * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * frac + c2) * frac + c1) * frac + x0;
}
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

void DSP::configure(double sampleRate) {
    m_rate = sampleRate;
    m_smoothing = float(1 - std::exp(-1 / (0.05 * sampleRate)));
    m_baseDelay = float(0.004 * sampleRate);
    std::fill(m_delayL.begin(), m_delayL.end(), 0.f);
    std::fill(m_delayR.begin(), m_delayR.end(), 0.f);
    m_write = 0;
    for (auto &b : m_tapeLowPass) b.set(Biquad::LowPass, 15000, 0.6, sampleRate);
    for (auto &b : m_hissHighPass) b.set(Biquad::HighPass, 1800, 0.6, sampleRate);
    m_hissType = -1;
    updateHissContour(m_p.tapeType);
    m_rumble.set(Biquad::BandPass, 30, 0.9, sampleRate);
    for (auto &b : m_dragHighPass) b.set(Biquad::HighPass, 350, 0.7, sampleRate);
    for (auto &b : m_dragLowPass) b.set(Biquad::LowPass, 5000, 0.7, sampleRate);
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

void DSP::apply(const Parameters &next) {
    const bool wasOn = m_p.noiseOn;
    m_p = next;
    updateHissContour(next.tapeType);
    // Needle drop when a record starts playing.
    if (next.noiseOn && !wasOn && (next.surfaceNoise > 0 || next.dust > 0)) {
        m_thumpAmplitude = 0.04f + 0.08f * std::max(next.surfaceNoise, next.dust);
        m_thumpDecay = float(std::exp(-1 / (0.03 * m_rate)));
        m_thumpPhase = 0;
        trigger(0.05f + 0.1f * next.dust, 2.5f, 0);
    }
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

void DSP::process(float *io, int frames) {
    const Parameters p = m_p;
    const float k = m_smoothing;
    const float fadeStep = float(1 / (std::max(0.02, p.noiseOn ? std::min(p.fadeSeconds, 0.25) : p.fadeSeconds) * m_rate));
    const float envelopeTarget = p.noiseOn ? 1.f : 0.f;
    const float clickChance = ClicksPerSecondAtFull * p.dust / float(m_rate);
    const double rotationStep = 1 / (p.rotationSeconds * m_rate);
    const int mask = DelayLength - 1;
    const float sat = saturation(p.tapeType);
    const double fs = m_rate;
    for (int i = 0; i < frames; ++i) {
        float &left = io[2 * i], &right = io[2 * i + 1];
        m_surface += (p.surfaceNoise - m_surface) * k;
        m_dust += (p.dust - m_dust) * k;
        m_hiss += (p.hiss - m_hiss) * k;
        m_wow += (p.wowFlutter - m_wow) * k;
        m_color += (p.tapeColor - m_color) * k;
        if (m_envelope < envelopeTarget) m_envelope = std::min(envelopeTarget, m_envelope + fadeStep);
        else if (m_envelope > envelopeTarget) m_envelope = std::max(envelopeTarget, m_envelope - fadeStep);

        // Wow and flutter: pitch deviation A·sin(φ) needs a delay of (A/ω)·cos(φ).
        m_delayL[m_write] = left;
        m_delayR[m_write] = right;
        double offset = m_baseDelay;
        if (m_wow > 0.0001f) {
            const double wd = wowDepth(m_wow), fd = flutterDepth(m_wow);
            offset += fs * wd / (TwoPi * m_wowRate) * std::cos(m_wowPhase);
            offset += fs * fd * (0.5 / (TwoPi * m_flutterRate[0]) * std::cos(m_flutterPhase[0])
                                 + 0.3 / (TwoPi * m_flutterRate[1]) * std::cos(m_flutterPhase[1])
                                 + 0.2 / (TwoPi * m_flutterRate[2]) * std::cos(m_flutterPhase[2]));
        }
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
        float r = hermite(m_delayR, m_write, offset, mask);
        m_write = (m_write + 1) & mask;

        // Tape: soft saturation of the peaks, then a gentle roll-off above 15 kHz.
        if (m_color > 0.0001f) {
            const float sl = std::tanh(sat * l) / sat, sr = std::tanh(sat * r) / sat;
            l += (sl - l) * m_color; r += (sr - r) * m_color;
        }
        const float fl = m_tapeLowPass[0].process(l), fr = m_tapeLowPass[1].process(r);
        l += (fl - l) * m_color; r += (fr - r) * m_color;

        // Noise beds (faded with playback) and one-shots (never faded).
        const float env = m_envelope;
        float nl = 0, nr = 0, ml = 0, mr = 0;
        if (env > 0) {
            if (m_surface > 0.0001f || m_dust > 0.0001f) {
                m_rotation += rotationStep;
                if (m_rotation >= 1) {
                    m_rotation -= 1;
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
                const float rum = m_rumble.process(m_noise.gaussian()) * RumbleGain * a;
                const float swell = 1 + 0.25f * float(std::sin(TwoPi * m_rotation));
                const float dl = m_dragLowPass[0].process(m_dragHighPass[0].process(m_noise.gaussian()));
                const float dr = m_dragLowPass[1].process(m_dragHighPass[1].process(m_noise.gaussian()));
                nl += rum + dl * DragGain * a * swell;
                nr += rum + dr * DragGain * a * swell;
            }
            if (m_dust > 0.0001f && m_noise.unit() < clickChance) {
                // Mostly faint ticks, occasionally a loud pop.
                const float u = m_noise.unit();
                const float amplitude = (0.006f + 0.45f * u * u * u * u) * (0.35f + 0.65f * m_dust) * env;
                trigger(amplitude, 0.5f + 2.5f * m_noise.unit(), m_noise.bipolar());
            }
            if (m_hiss > 0.0001f) {
                const float a = m_hiss * std::sqrt(m_hiss) * HissGain * hissLevel(p.tapeType);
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
        if (m_thumpAmplitude > 0.00001f) {
            m_thumpPhase += float(TwoPi * 48 / fs);
            const float t = m_thumpAmplitude * std::sin(m_thumpPhase);
            m_thumpAmplitude *= m_thumpDecay;
            ml += t; mr += t;
        }
        left = l + nl * env + ml;
        right = r + nr * env + mr;
    }
}
}
