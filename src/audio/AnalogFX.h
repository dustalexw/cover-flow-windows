#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

// AnalogFX.swift: the physical-media playback chain run on the audio thread.
//  - Vinyl: rumble, surface drag, clicks and pops, fine crackle, the once-a-turn scratch
//    tick, warp, mono bass, groove wear, the cartridge's tone, 78 shellac, needle drop,
//    inner-groove distortion and the locked run-out groove.
//  - Cassette: wow and flutter, head bump, saturation, roll-off, dropouts, azimuth,
//    tape age, print-through, Dolby B/C breathing, the capstan motor, auto-reverse.
//  - 8-track: hissier and wobblier, the next program bleeding through, the head
//    wandering between tracks, pinch-roller squeal and the ka-chunk of a program change.
//  - Compact Disc: tray, spin-up, laser seeks, spindle whine, skips on a scratched disc
//    (stutters, concealment glitches or anti-skip dropouts), 14-bit and early converters,
//    undecoded pre-emphasis and Mega Bass.
//  - Ground-loop hum on any of them, and scratching: the record (or tape) held by hand.
// Every amount glides, so changes never click.
namespace AnalogFX {

enum class Media { CD, Vinyl, Cassette, EightTrack };
enum class TapeType { TypeI, TypeII, TypeIV };
enum class Cartridge { MovingMagnet, MovingCoil, Ceramic };
enum class NoiseReduction { Off, DolbyB, DolbyC };
enum class CDConverter { Modern, Early, Philips14 };

Media mediaFromString(const std::string &s);   // "vinyl", "cassette", "eightTrack", else CD

struct Parameters {
    float surfaceNoise = 0;     // vinyl rumble and surface drag, 0…
    float dust = 0;             // clicks, pops and the scratch tick, 0…
    double rotationSeconds = 1.8;   // 33⅓ RPM (1.33 s at 45, 0.77 s at 78)
    float hiss = 0;             // tape hiss
    TapeType tapeType = TapeType::TypeI;
    float wowFlutter = 0;
    float tapeColor = 0;        // tape saturation and roll-off (1 for tapes)
    float vinylColor = 0;       // the sound of a record on a turntable (1 for vinyl)
    bool noiseOn = false;       // playing (or scratching), or paused with auto-mute off
    double fadeSeconds = 0.5;
    bool scratching = false;

    // Finer control; each scale is 1 for the standard sound.
    float rumbleScale = 1;
    float crackle = 0;
    float warpScale = 1;
    float grooveWear = 1;
    float trebleWear = 0;
    float stereoWidth = 0.94f;
    Cartridge cartridge = Cartridge::MovingMagnet;
    bool shellac = false;
    bool needleDrop = true;
    float flutterScale = 1;
    float saturationScale = 1;
    float dropouts = 0;
    float azimuthScale = 1;
    float tapeAge = 0;
    float printThrough = 0;
    NoiseReduction noiseReduction = NoiseReduction::Off;
    float hum = 0;
    double humFrequency = 60;

    // Immersion.
    double transportRate = 1;   // playback runs this much faster after this unit
    float innerGroove = 0;      // already scaled by how far through the side
    bool runout = false;        // locked in the run-out groove
    float transportNoise = 0;   // capstan motor and mechanism
    int sideFlips = 0;          // bumped when the cassette turns over
    // 8-track.
    float crosstalk = 0;
    float trackWander = 0;
    float squeal = 0;
    int programChanges = 0;     // bumped on each program change
    // Compact Disc.
    float cdColor = 0;
    float cdDrive = 0;
    float cdScratches = 0;
    bool cdAntiSkip = false;
    CDConverter cdConverter = CDConverter::Modern;
    bool cdMegaBass = false;
    bool cdPreEmphasis = false;
    int cdSpinUps = 0, cdTrayLoads = 0, cdSeeks = 0;

    bool active() const {
        return surfaceNoise > 0 || dust > 0 || hiss > 0 || wowFlutter > 0 || tapeColor > 0 || vinylColor > 0 || cdColor > 0;
    }
};

// Every setting under analog.* (AnalogSettings in the Mac app), with its default.
struct Settings {
    static constexpr double SliderMax = 2.0;   // sound sliders go to 200 %
    bool enabled = true;
    double surfaceNoise = 0.25, dust = 0.15;
    std::string speed = "33";                  // the turntable: "33", "45", "78"
    double hiss = 0.20, wowFlutter = 0.10;
    TapeType tapeType = TapeType::TypeI;
    bool autoMute = true;
    double fadeSeconds = 0.5;
    double rumble = 0.5, crackle = 0, warp = 0.35, grooveWear = 0.25, stereoWidth = 0.94;
    Cartridge cartridge = Cartridge::MovingMagnet;
    bool needleDrop = true;
    double flutter = 0.5, saturation = 0.5, dropouts = 0.10, azimuth = 0.3, tapeAge = 0, printThrough = 0;
    NoiseReduction noiseReduction = NoiseReduction::Off;
    double hum = 0, humFrequency = 60;
    double intensity = 1.5;                    // every noise, click and wobble, 0…3
    bool autoSpeed = true;                     // play each record at the speed it was cut at
    double pitch = 0, pitchRange = 0.08;       // the pitch fader, ±range
    bool motor = true;                         // spin-up when a record starts
    double motorSeconds = 0.8;
    double innerGroove = 0.3;
    bool runout = true;
    double transportNoise = 0.2;
    bool autoReverse = true;
    double eightHiss = 0.35, eightWow = 0.25, crosstalk = 0.3, trackWander = 0.3, squeal = 0.1;
    bool programChange = true;
    bool cdEnabled = true;
    double cdDrive = 0.15, cdScratches = 0;
    bool cdAntiSkip = false;
    CDConverter cdConverter = CDConverter::Modern;
    bool cdMegaBass = false, cdPreEmphasis = false, cdMechanics = true;

    static double rpm(const std::string &speed) { return speed == "45" ? 45 : speed == "78" ? 78 : 100.0 / 3; }
    // How fast playback runs (1 normal) for this media and record.
    double transportRate(Media media, const std::string &recordSpeed) const;
};

// What the player is doing, for make().
struct Context {
    bool playing = false;
    bool scratching = false;
    std::string recordSpeed;       // the speed the record was cut at (empty: the turntable's)
    double sidePosition = 0;       // how far through the record side, 0…1
    bool runningOut = false;       // in the run-out groove after the last track
    int sideFlips = 0, programChanges = 0, cdSpinUps = 0, cdTrayLoads = 0, cdSeeks = 0;
};

Parameters make(const Settings &s, Media media, const Context &c);

// Presets that write several sliders at once (VinylCondition / CassetteCondition / CDCondition).
struct Preset { const char *id; const char *label; std::vector<std::pair<const char *, double>> values; };
const std::vector<Preset> &vinylConditions();
const std::vector<Preset> &cassetteConditions();
const std::vector<Preset> &cdConditions();

struct Biquad {
    enum Kind { LowPass, HighPass, BandPass, Peaking };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    Biquad() = default;
    Biquad(Kind kind, double frequency, double q, double sampleRate, double db = 0) { set(kind, frequency, q, sampleRate, db); }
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

// Where the hand holds the record (or the tape).
struct ScratchControl {
    bool active = false;
    double offsetSeconds = 0;   // from where it was grabbed; negative is back
    bool tape = false;          // scrub tape past a head instead of a stylus in a groove
    double fromSpeed = 0;       // 1 when grabbed while playing: the hand brakes it
};

class DSP {
public:
    explicit DSP(double sampleRate = 48000);
    void configure(double sampleRate);
    void apply(const Parameters &next);      // real-time safe
    const Parameters &parameters() const { return m_p; }
    // Interleaved stereo, in place. `future` is decoded music just after the grab
    // (interleaved, `futureFrames` long), so a held record can be pushed forward.
    void process(float *stereo, int frames, const float *future = nullptr, int futureFrames = 0);
    float noiseEnvelope() const { return m_envelope; }
    void setScratch(const ScratchControl &control, int futureFrames = 0);
    bool scratchActive() const { return m_scratchActive; }
    bool busy() const { return m_p.active() || m_envelope > 0 || m_scratchActive || m_scratchGain > 0 || m_flipRemaining > 0; }

    static double wowDepth(float amount);
    static double flutterDepth(float amount);
    static constexpr double WarpDepth = 0.0007;

private:
    struct Click { float amplitude = 0, decay = 0, left = 1, right = 1; bool first = true; };
    enum class CDError { None, Stutter, Glitch, Dropout };
    void trigger(float amplitude, float decayMs, float pan);
    void thump(float amplitude, double seconds);
    float render(Click &c, Noise &n);
    void updateHissContour(TapeType t);
    void updateTone(const Parameters &p);
    void scratchSample(int i, float &l, float &r) const;
    static float hissLevel(TapeType t) { return t == TapeType::TypeI ? 1.f : t == TapeType::TypeII ? 0.55f : 0.42f; }
    static double hissPresenceDB(TapeType t) { return t == TapeType::TypeI ? 6 : t == TapeType::TypeII ? 2.5 : 1.5; }
    static double rollOff(TapeType t) { return t == TapeType::TypeI ? 11000 : t == TapeType::TypeII ? 14000 : 16500; }
    static float saturation(TapeType t) { return t == TapeType::TypeI ? 0.9f : t == TapeType::TypeII ? 0.7f : 0.5f; }

    double m_rate = 48000;
    Parameters m_p;
    float m_surface = 0, m_dust = 0, m_hiss = 0, m_wow = 0, m_color = 0, m_vinyl = 0;
    float m_envelope = 0, m_smoothing = 0;

    // Tape.
    std::array<Biquad, 2> m_headBump, m_tapeSubsonic, m_preEmphasis, m_deEmphasis;
    int m_rollOffType = -1; float m_rollOffAge = -1;
    double m_azimuth = 0;
    double m_dropoutPhase = 0, m_dropoutStep = 0;
    float m_dropoutDepth[2] = {0, 0}, m_dropoutLow[2] = {0, 0}, m_dropoutCoefficient = 0;
    // Vinyl.
    Biquad m_cartridgeBass, m_sideHighPass;
    std::array<Biquad, 2> m_cartridgePresence, m_cartridgeTop, m_crackleBand;
    int m_toneCartridge = -1; float m_toneWear = -1; int m_toneShellac = -1;
    double m_humPhase = 0;
    double m_motorPhase = 0, m_motorWobble = 0;
    std::array<Biquad, 2> m_mechanismBand;
    int m_flipRemaining = 0, m_flipLength = 1;
    // 8-track.
    Biquad m_crossBand, m_crossLow;
    double m_wander = 0; int m_wanderCounter = 0;
    float m_chirpLevel = 0, m_chirpDecay = 0; double m_chirpPhase = 0, m_chirpPitch = 2800;
    // CD.
    std::array<Biquad, 4> m_cdFilter;
    std::array<Biquad, 2> m_megaBass, m_emphasis;
    double m_spindlePhase = 0; Biquad m_servoBand;
    int m_spinRemaining = 0, m_spinLength = 1; double m_spinPhase = 0;
    int m_seekRemaining = 0, m_seekLength = 1; Biquad m_seekBand;
    CDError m_cdError = CDError::None;
    int m_errorRemaining = 0, m_errorTotal = 0;
    int m_stutterStart = 0, m_stutterLength = 1, m_stutterPosition = 0;
    int m_holdEvery = 8, m_holdCounter = 0; float m_heldL = 0, m_heldR = 0;
    float m_printLow[2] = {0, 0}, m_printCoefficient = 0;
    float m_musicLevel = 0, m_musicLevelCoefficient = 0;
    float m_grooveDC[2] = {0, 0};
    double m_warpPhase = 0;

    // Wow and flutter delay line.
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

    // The last ~11 s of music: scratching, print-through, 8-track crosstalk, CD stutters.
public:
    static constexpr int HistoryLength = 1 << 19;
private:
    static constexpr int HistoryMask = HistoryLength - 1;
    std::vector<float> m_historyL = std::vector<float>(HistoryLength, 0.f), m_historyR = std::vector<float>(HistoryLength, 0.f);
    int m_historyWrite = 0, m_historyCount = 0;
    bool m_scratchActive = false, m_scratchTape = false;
    double m_scratchTarget = 0, m_scratchPosition = 0, m_scratchVelocity = 0, m_scratchOmega = 0;
    double m_scratchLimitBack = 0, m_scratchLimitAhead = 0;
    int m_scratchGrab = 0;
    const float *m_future = nullptr; int m_futureFrames = 0;
    float m_scratchGain = 0, m_scratchFadeStep = 0;
    float m_scratchLevel = 0, m_scratchLevelStep = 0;
    float m_scratchTone[4] = {0, 0, 0, 0}, m_scratchToneCoefficient = 1;
    int m_scratchCounter = 0;
    Biquad m_scratchGrit, m_scratchRub;
    float m_scratchCrackle = 0, m_scratchCrackleDecay = 0;
    double m_scratchDirection = 0, m_scratchPeak = 0;
    float m_scratchDC[4] = {0, 0, 0, 0};
};
}
