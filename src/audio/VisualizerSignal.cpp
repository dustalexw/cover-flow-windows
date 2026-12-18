#include "VisualizerSignal.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
float approach(float old, float target, double dt, double attack, double release) {
    return old + (target - old) * float(1 - std::exp(-dt / (target > old ? attack : release)));
}
float finite(float v) { return std::isfinite(v) ? std::clamp(v, -1.f, 1.f) : 0.f; }

// In-place iterative radix-2 FFT.
void fft(std::vector<std::complex<float>> &a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const float ang = -2 * std::numbers::pi_v<float> / float(len);
        const std::complex<float> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w(1);
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
}

double VisualizerSignal::frequency(int boundary) { return 30 * std::pow(600.0, double(boundary) / BandCount); }

VisualizerSignal::VisualizerSignal()
    : m_left(FFTSize, 0), m_right(FFTSize, 0), m_window(FFTSize), m_l(FFTSize), m_r(FFTSize), m_magnitude(FFTSize / 2) {
    for (int i = 0; i < FFTSize; ++i) m_window[i] = 0.5f - 0.5f * std::cos(2 * std::numbers::pi_v<float> * i / FFTSize);
}

void VisualizerSignal::spectrum(const std::vector<float> &values, std::vector<std::complex<float>> &out) {
    for (int i = 0; i < FFTSize; ++i) out[i] = {values[(m_position + i) % FFTSize] * m_window[i], 0};
    fft(out);
}

void VisualizerSignal::update(const float *samples, int count, double elapsed, bool playing, int sampleRate, float response) {
    const double dt = std::clamp(std::isfinite(elapsed) ? elapsed : 1.0 / 60, 1.0 / 240, 0.1);
    m_rate = sampleRate > 0 ? sampleRate : 48000;
    if (!playing && m_wasPlaying) resetHistory();
    m_wasPlaying = playing;
    if (!playing || count <= 0) {
        m_quietTime += dt;
        // A display frame can land between audio callbacks: don't insert fake silence.
        if (!playing || m_quietTime > 0.12) decay(dt);
        return;
    }
    m_quietTime = 0;
    float power = 0;
    for (int i = 0; i < count; ++i) {
        const float l = finite(samples[2 * i]), r = finite(samples[2 * i + 1]);
        m_left[m_position] = l; m_right[m_position] = r;
        m_position = (m_position + 1) % FFTSize;
        power += (l * l + r * r) * 0.5f;
    }
    const float rms = std::sqrt(power / float(count));
    const float sensitivity = std::isfinite(response) ? std::clamp(response, 0.5f, 2.5f) : 1.25f;
    const float targetGain = std::clamp(0.18f / std::max(0.025f, rms), 1.f, 6.f);
    m_gain = approach(m_gain, targetGain, dt, 0.12, 0.5);
    const float audible = rms > 0.0003f ? 1 : 0;
    const float scale = m_gain * sensitivity * audible;
    spectrum(m_left, m_l);
    spectrum(m_right, m_r);
    const float normalization = 4.f / FFTSize;
    for (int i = 0; i < FFTSize / 2; ++i)
        m_magnitude[i] = std::sqrt((std::norm(m_l[i]) + std::norm(m_r[i])) * 0.5f) * normalization * scale;
    for (int band = 0; band < BandCount; ++band) {
        const int low = std::max(1, int(frequency(band) * FFTSize / m_rate));
        const int high = std::min(FFTSize / 2, std::max(low + 1, int(frequency(band + 1) * FFTSize / m_rate)));
        float peak = 0;
        for (int b = low; b < high; ++b) peak = std::max(peak, m_magnitude[b]);
        m_targets[band] = audible * std::clamp((20 * std::log10(std::max(0.00001f, peak)) + 66) / 60, 0.f, 1.f);
        bands[band] = approach(bands[band], m_targets[band], dt, 0.008, 0.13);
    }
    detectBeat(dt);
    bass = envelope(bass, 35, 220, dt);
    mid = envelope(mid, 220, 2500, dt);
    treble = envelope(treble, 2500, 16000, dt);
    level = approach(level, std::min(1.f, rms * scale * 3), dt, 0.01, 0.2);
    float energy = 0;
    for (float v : m_targets) energy += v;
    energy /= BandCount;
    onset = approach(onset, std::clamp((energy - m_lastEnergy) * 6, 0.f, 1.f), dt, 0.006, 0.12);
    m_lastEnergy = energy;
    updateWave(scale, dt);
}

float VisualizerSignal::envelope(float old, double lo, double hi, double dt) {
    float peak = 0;
    for (int b = 0; b < BandCount; ++b) if (frequency(b) >= lo && frequency(b) <= hi) peak = std::max(peak, m_targets[b]);
    return approach(old, peak, dt, 0.012, 0.16);
}

void VisualizerSignal::detectBeat(double dt) {
    static const int lowLimit = [] { for (int b = 0; b < BandCount; ++b) if (frequency(b) > 250) return b; return 16; }();
    float low = 0, all = 0;
    for (int b = 0; b < BandCount; ++b) {
        const float rise = std::max(0.f, m_targets[b] - m_previous[b]);
        all += rise;
        if (b < lowLimit) low += rise;
        m_previous[b] = m_targets[b];
    }
    low /= lowLimit;
    all /= BandCount;
    flux = approach(flux, std::min(1.f, all * 14), dt, 0.01, 0.15);
    const float k = float(1 - std::exp(-dt / 0.6));
    const float threshold = m_fluxMean + 1.6f * std::sqrt(std::max(0.f, m_fluxVariance));
    m_sinceBeat += dt;
    if (low > threshold && low > 0.02f && m_sinceBeat > 0.18) { beat = 1; ++beatCount; m_sinceBeat = 0; }
    else beat *= float(std::exp(-dt / 0.2));
    const float delta = low - m_fluxMean;
    m_fluxMean += k * delta;
    m_fluxVariance = (1 - k) * (m_fluxVariance + k * delta * delta);
}

void VisualizerSignal::updateWave(float scale, double dt) {
    auto sample = [&](int index) {
        const int i = ((index % FFTSize) + FFTSize) % FFTSize;
        return std::abs(m_left[i]) >= std::abs(m_right[i]) ? m_left[i] : m_right[i];
    };
    const int latest = m_position + FFTSize - WaveCount;
    int start = latest;
    for (int back = 1; back < FFTSize - WaveCount; ++back) {
        const int i = latest - back;
        if (sample(i - 1) < 0 && sample(i) >= 0) { start = i; break; }
    }
    const float ease = m_hasWave ? float(1 - std::exp(-dt / 0.02)) : 1;
    for (int i = 0; i < WaveCount; ++i) wave[i] += (std::tanh(sample(start + i) * scale * 1.8f) - wave[i]) * ease;
    m_hasWave = true;
}

void VisualizerSignal::resetHistory() {
    std::fill(m_left.begin(), m_left.end(), 0.f);
    std::fill(m_right.begin(), m_right.end(), 0.f);
    m_position = 0; m_gain = 1; m_lastEnergy = 0; m_hasWave = false;
    m_previous.fill(0);
    m_fluxMean = 0; m_fluxVariance = 0; m_sinceBeat = 1;
}

void VisualizerSignal::decay(double dt) {
    const float f = float(std::exp(-dt / 0.12));
    for (float &b : bands) b *= f;
    for (float &w : wave) w *= f;
    bass *= f; mid *= f; treble *= f; level *= f; onset *= f; beat *= f; flux *= f; m_lastEnergy *= f;
}
