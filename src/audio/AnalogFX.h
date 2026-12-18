#pragma once
#include <array>
#include <cstdint>
#include <vector>

// AnalogFX.swift: the analog playback chain run on the audio thread. Wow and flutter
// (a modulated delay), tape saturation and roll-off, then vinyl rumble, surface drag,
// clicks and pops, the once-a-turn scratch tick and the needle drop, or tape hiss
// (Type I/II/IV contours) mixed on top. Every amount glides, so changes never click.
namespace AnalogFX {

enum class TapeType { TypeI, TypeII, TypeIV };

struct Parameters {
    float surfaceNoise = 0;     // vinyl rumble and surface drag, 0…1
    float dust = 0;             // clicks, pops and the scratch tick, 0…1
    double rotationSeconds = 1.8;   // 33⅓ RPM (1.33 s at 45)
    float hiss = 0;             // cassette hiss, 0…1
    TapeType tapeType = TapeType::TypeI;
    float wowFlutter = 0;       // 0…1
    float tapeColor = 0;        // saturation + 15 kHz roll-off (1 for cassettes)
    bool noiseOn = false;       // playing, or paused with auto-mute off
    double fadeSeconds = 0.5;
    bool active() const { return surfaceNoise > 0 || dust > 0 || hiss > 0 || wowFlutter > 0 || tapeColor > 0; }
};

struct Biquad {
    enum Kind { LowPass, HighPass, BandPass, Peaking };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set(Kind kind, double frequency, double q, double sampleRate, double db = 0);
    float process(float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

struct Noise {
    uint64_t state;
    explicit Noise(uint64_t seed) : state(seed ? seed : 0x9E3779B97F4A7C15ull) {}
    float unit() { state ^= state >> 12; state ^= state << 25; state ^= state >> 27; return float((state * 2685821657736338717ull) >> 40) / float(1 << 24); }
    float bipolar() { return unit() * 2 - 1; }
    float gaussian() { return bipolar() + bipolar() + bipolar(); }
};

class DSP {
public:
    explicit DSP(double sampleRate = 48000);
    void configure(double sampleRate);
    void apply(const Parameters &next);      // real-time safe
    const Parameters &parameters() const { return m_p; }
    // Interleaved stereo, in place.
    void process(float *stereo, int frames);
    float noiseEnvelope() const { return m_envelope; }

    static double wowDepth(float amount);
    static double flutterDepth(float amount);

private:
    struct Click { float amplitude = 0, decay = 0, left = 1, right = 1; bool first = true; };
    void trigger(float amplitude, float decayMs, float pan);
    float render(Click &c, Noise &n);
    void updateHissContour(TapeType t);
    static float hissLevel(TapeType t) { return t == TapeType::TypeI ? 1.f : t == TapeType::TypeII ? 0.55f : 0.42f; }
    static double hissPresenceDB(TapeType t) { return t == TapeType::TypeI ? 6 : t == TapeType::TypeII ? 2.5 : 1.5; }
    static float saturation(TapeType t) { return t == TapeType::TypeI ? 0.9f : t == TapeType::TypeII ? 0.7f : 0.5f; }

    double m_rate;
    Parameters m_p;
    float m_surface = 0, m_dust = 0, m_hiss = 0, m_wow = 0, m_color = 0;
    float m_envelope = 0, m_smoothing = 0;
    static constexpr int DelayLength = 4096;
    std::vector<float> m_delayL = std::vector<float>(DelayLength, 0.f), m_delayR = std::vector<float>(DelayLength, 0.f);
    int m_write = 0;
    float m_baseDelay = 0;
    double m_wowPhase = 0, m_wowRate = 0.9;
    std::array<double, 3> m_flutterPhase{0, 1.7, 4.1}, m_flutterRate{6.3, 8.9, 11.2};
    int m_modCounter = 0;
    std::array<Biquad, 2> m_tapeLowPass, m_hissHighPass, m_hissPresence, m_dragHighPass, m_dragLowPass;
    int m_hissType = -1;
    Biquad m_rumble;
    double m_rotation = 0;
    Noise m_noise{0x5EEDC0FFEE123457ull};
    std::array<Click, 12> m_clicks{};
    int m_nextClick = 0;
    uint64_t m_scratchSeed = 0xC1C400001234ABCDull;
    Noise m_scratchNoise{1};
    Click m_scratch;
    float m_thumpAmplitude = 0, m_thumpDecay = 0, m_thumpPhase = 0;
};
}
