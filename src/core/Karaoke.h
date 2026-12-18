#pragma once
#include <QString>
#include <QJsonObject>
#include <QByteArray>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// Karaoke: vocal removal with a user-supplied UVR MDX-Net ONNX model, ported from the
// iPad's NativeKaraoke.swift + MDXSpectrum.swift. A track is "prepared" once into
// vocals.wav and instrumental.wav (stereo 44.1 kHz float); playback then mixes those.
namespace Karaoke {

constexpr int SampleRate = 44100;

// UVR's per-model settings (mdx_model_data.json entries).
struct MdxParameters {
    double compensate = 1;
    int dimF = 0;          // mdx_dim_f_set: frequency bins the model sees
    int dimT = 0;          // mdx_dim_t_set: log2 of time columns
    int fft = 0;           // mdx_n_fft_scale_set
    QString primaryStem;   // "Vocals" or "Instrumental"

    int frequency() const { return dimF; }
    int time() const { return 1 << dimT; }
    int chunk() const { return 1024 * (time() - 1); }
    bool valid() const;
    QJsonObject toJson() const;
    static std::optional<MdxParameters> fromJson(const QJsonObject &o);
    bool operator==(const MdxParameters &o) const {
        return compensate == o.compensate && dimF == o.dimF && dimT == o.dimT && fft == o.fft && primaryStem == o.primaryStem;
    }
};

// UVR identifies a model by the MD5 of its last 10 MB (the whole file if smaller).
QString uvrHash(const QString &modelPath);
// Settings for `modelPath`: `settingsJson` may be one flat entry or a UVR catalog keyed
// by uvrHash; with no file, the bundled catalog of known two-stem models is used.
std::optional<MdxParameters> parametersFor(const QString &modelPath, const QByteArray &settingsJson, QString *error);
QByteArray bundledCatalog();

// STFT with the same stereo packing ([1, 4, F, T]: L re, L im, R re, R im), Hann
// window, centring and reflection padding as UVR's torch.stft/istft.
class MdxSpectrum {
public:
    MdxSpectrum(int fft, int frequency);
    ~MdxSpectrum();
    static constexpr int Hop = 1024;
    // audio: planar [2][frames]. Returns 4 * F * (frames / Hop + 1) floats.
    std::vector<float> encode(const std::vector<float> &left, const std::vector<float> &right) const;
    // Inverse; false when the spectrum has the wrong size.
    bool decode(const std::vector<float> &spectrum, int frames, std::vector<float> &left, std::vector<float> &right) const;
    static int reflected(int index, int length);
private:
    int m_fft, m_frequency;
    std::vector<float> m_window;
};

// Runs the network on one [1, 4, F, T] spectrum. Returns false (with *error) on failure.
using Runner = std::function<bool(const std::vector<float> &input, std::vector<float> &output, QString *error)>;

struct Progress {
    std::function<void(const QString &stage, double fraction)> notify;
    const std::atomic_bool *cancelled = nullptr;
    bool stop() const { return cancelled && cancelled->load(); }
};

// Separates `source` (any FFmpeg-readable file) into `outputDir`/vocals.wav and
// instrumental.wav. Returns false with *error (or "Cancelled") on failure.
bool separate(const QString &source, const QString &outputDir, const MdxParameters &p,
              const Runner &runner, const Progress &progress, QString *error);

// ONNX Runtime runner for an MDX model, or nullptr with *error (no ONNX Runtime in this
// build, a model with the wrong shape, ...).
Runner onnxRunner(const QString &modelPath, const MdxParameters &p, QString *error);
bool onnxAvailable();

// 32-bit float stereo WAV.
bool writeWav(const QString &path, const std::vector<float> &interleaved, int rate, QString *error);

// Live stem mix for playback (read by Decoder in stem mode).
struct Mix {
    static void set(float instrumental, float vocals);
    static float instrumental();
    static float vocals();
};

} // namespace Karaoke
