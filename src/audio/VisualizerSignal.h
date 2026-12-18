#pragma once
#include <array>
#include <complex>
#include <vector>

// VisualizerSignal.swift: 2048-point FFT of the played audio into 64 log-spaced bands,
// bass/mid/treble envelopes, level, onset, spectral flux, beats (adaptive threshold
// on low-end flux) and a triggered waveform. Never touches playback gain.
class VisualizerSignal {
public:
    static constexpr int BandCount = 64;
    static constexpr int WaveCount = 512;
    static constexpr int FFTSize = 2048;

    VisualizerSignal();
    // interleaved stereo frames; elapsed = seconds since the last update.
    void update(const float *stereo, int frames, double elapsed, bool playing, int sampleRate, float response = 1.25f);

    std::array<float, BandCount> bands{};
    std::array<float, WaveCount> wave{};
    float bass = 0, mid = 0, treble = 0, level = 0, onset = 0, beat = 0, flux = 0;
    unsigned beatCount = 0;

    static double frequency(int boundary);   // 30 Hz × 600^(b/64)

private:
    void spectrum(const std::vector<float> &values, std::vector<std::complex<float>> &out);
    void detectBeat(double dt);
    void updateWave(float scale, double dt);
    void decay(double dt);
    void resetHistory();
    float envelope(float old, double lo, double hi, double dt);
    float bandFrequency(int band) const { return float(frequency(band)); }

    std::vector<float> m_left, m_right, m_window;
    std::vector<std::complex<float>> m_l, m_r;
    std::vector<float> m_magnitude;
    std::array<float, BandCount> m_targets{}, m_previous{};
    int m_position = 0;
    float m_gain = 1, m_lastEnergy = 0, m_fluxMean = 0, m_fluxVariance = 0;
    double m_sinceBeat = 1, m_quietTime = 0;
    bool m_wasPlaying = false, m_hasWave = false;
    int m_rate = 48000;
};
