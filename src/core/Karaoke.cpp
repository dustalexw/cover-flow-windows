#include "Karaoke.h"
#include "audio/Decoder.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <complex>

#include "pocketfft_hdronly.h"

namespace Karaoke {

namespace { constexpr double kPi = 3.14159265358979323846; }

// ---------- parameters ----------

bool MdxParameters::valid() const {
    return fft >= 2048 && fft <= 32768 && fft % 2 == 0 && dimT >= 4 && dimT <= 10
        && dimF >= 1 && dimF <= fft / 2 + 1 && chunk() > fft
        && std::isfinite(compensate) && compensate > 0 && compensate <= 4
        && (primaryStem == "Vocals" || primaryStem == "Instrumental");
}

QJsonObject MdxParameters::toJson() const {
    return {{"compensate", compensate}, {"mdx_dim_f_set", dimF}, {"mdx_dim_t_set", dimT},
            {"mdx_n_fft_scale_set", fft}, {"primary_stem", primaryStem}};
}

std::optional<MdxParameters> MdxParameters::fromJson(const QJsonObject &o) {
    for (const char *key : {"compensate", "mdx_dim_f_set", "mdx_dim_t_set", "mdx_n_fft_scale_set", "primary_stem"})
        if (!o.contains(QLatin1String(key))) return std::nullopt;
    MdxParameters p;
    p.compensate = o.value("compensate").toDouble();
    p.dimF = o.value("mdx_dim_f_set").toInt();
    p.dimT = o.value("mdx_dim_t_set").toInt();
    p.fft = o.value("mdx_n_fft_scale_set").toInt();
    p.primaryStem = o.value("primary_stem").toString();
    return p;
}

QString uvrHash(const QString &modelPath) {
    QFile f(modelPath);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const qint64 tail = 10'240'000;
    if (f.size() > tail) f.seek(f.size() - tail);
    QCryptographicHash md5(QCryptographicHash::Md5);
    md5.addData(&f);
    return QString::fromLatin1(md5.result().toHex());
}

QByteArray bundledCatalog() {
    QFile f(":/karaoke/mdx-model-data.json");
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

std::optional<MdxParameters> parametersFor(const QString &modelPath, const QByteArray &settingsJson, QString *error) {
    auto fail = [&](const QString &m) -> std::optional<MdxParameters> { if (error) *error = m; return std::nullopt; };
    const QByteArray json = settingsJson.isEmpty() ? bundledCatalog() : settingsJson;
    if (json.size() > 2 * 1024 * 1024) return fail("Choose UVR JSON settings smaller than 2 MB.");
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    std::optional<MdxParameters> p = MdxParameters::fromJson(root);
    if (!p) {
        const QJsonValue entry = root.value(uvrHash(modelPath));
        if (!entry.isObject())
            return fail(settingsJson.isEmpty()
                ? "Cover Flow doesn’t know this model. Add its matching UVR JSON settings too."
                : "This model needs its matching UVR JSON settings.");
        p = MdxParameters::fromJson(entry.toObject());
    }
    if (!p || !p->valid()) return fail("Choose matching UVR vocal/instrumental MDX settings.");
    return p;
}

// ---------- spectrum ----------

MdxSpectrum::MdxSpectrum(int fft, int frequency) : m_fft(fft), m_frequency(frequency), m_window(size_t(fft)) {
    for (int i = 0; i < fft; ++i) m_window[size_t(i)] = float(0.5 - 0.5 * std::cos(2 * kPi * i / fft));
}
MdxSpectrum::~MdxSpectrum() = default;

int MdxSpectrum::reflected(int index, int length) {
    if (length <= 1) return 0;
    const int period = 2 * (length - 1);
    const int value = ((index % period) + period) % period;
    return value < length ? value : period - value;
}

std::vector<float> MdxSpectrum::encode(const std::vector<float> &left, const std::vector<float> &right) const {
    const int frames = int(left.size());
    const int time = frames / Hop + 1;
    const size_t F = size_t(m_frequency), T = size_t(time);
    std::vector<float> result(4 * F * T, 0.f);
    std::vector<float> real(static_cast<size_t>(m_fft));
    std::vector<std::complex<float>> spectrum(size_t(m_fft / 2 + 1));
    const pocketfft::shape_t shape{size_t(m_fft)};
    const pocketfft::stride_t inStride{ptrdiff_t(sizeof(float))}, outStride{ptrdiff_t(sizeof(std::complex<float>))};
    const std::vector<float> *channels[2] = {&left, &right};
    for (size_t channel = 0; channel < 2; ++channel) {
        const std::vector<float> &audio = *channels[channel];
        for (int column = 0; column < time; ++column) {
            const int start = column * Hop - m_fft / 2;
            for (int i = 0; i < m_fft; ++i)
                real[size_t(i)] = audio[size_t(reflected(start + i, frames))] * m_window[size_t(i)];
            pocketfft::r2c(shape, inStride, outStride, 0, pocketfft::FORWARD, real.data(), spectrum.data(), 1.f);
            for (size_t bin = 0; bin < F; ++bin) {
                result[(channel * 2 * F + bin) * T + size_t(column)] = spectrum[bin].real();
                result[((channel * 2 + 1) * F + bin) * T + size_t(column)] = spectrum[bin].imag();
            }
        }
    }
    return result;
}

bool MdxSpectrum::decode(const std::vector<float> &spectrum, int frames, std::vector<float> &left, std::vector<float> &right) const {
    const int time = frames / Hop + 1;
    const size_t F = size_t(m_frequency), T = size_t(time);
    if (spectrum.size() != 4 * F * T) return false;
    left.assign(size_t(frames), 0.f);
    right.assign(size_t(frames), 0.f);
    std::vector<float> weights(size_t(frames), 0.f);
    std::vector<std::complex<float>> bins(size_t(m_fft / 2 + 1));
    std::vector<float> wave(static_cast<size_t>(m_fft));
    const pocketfft::shape_t shape{size_t(m_fft)};
    const pocketfft::stride_t inStride{ptrdiff_t(sizeof(std::complex<float>))}, outStride{ptrdiff_t(sizeof(float))};
    std::vector<float> *channels[2] = {&left, &right};
    for (int column = 0; column < time; ++column) {
        const int start = column * Hop - m_fft / 2;
        const int low = std::max(0, -start), high = std::min(m_fft, frames - start);
        for (int i = low; i < high; ++i) weights[size_t(start + i)] += m_window[size_t(i)] * m_window[size_t(i)];
        for (size_t channel = 0; channel < 2; ++channel) {
            std::fill(bins.begin(), bins.end(), std::complex<float>());
            for (size_t bin = 0; bin < F && bin < bins.size(); ++bin)
                bins[bin] = {spectrum[(channel * 2 * F + bin) * T + size_t(column)],
                             spectrum[((channel * 2 + 1) * F + bin) * T + size_t(column)]};
            // vDSP's complex inverse of a Hermitian-mirrored spectrum keeps only the
            // real part, which ignores the imaginary parts of DC and Nyquist too.
            bins[0] = {bins[0].real(), 0.f};
            bins.back() = {bins.back().real(), 0.f};
            pocketfft::c2r(shape, inStride, outStride, 0, pocketfft::BACKWARD, bins.data(), wave.data(), 1.f);
            std::vector<float> &out = *channels[channel];
            for (int i = low; i < high; ++i)
                out[size_t(start + i)] += wave[size_t(i)] * m_window[size_t(i)] / float(m_fft);
        }
    }
    for (int frame = 0; frame < frames; ++frame) {
        const float w = weights[size_t(frame)];
        if (!(w > 0)) return false;
        left[size_t(frame)] /= w;
        right[size_t(frame)] /= w;
    }
    return true;
}

// ---------- separation ----------

bool writeWav(const QString &path, const std::vector<float> &interleaved, int rate, QString *error) {
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { if (error) *error = f.errorString(); return false; }
    const quint32 data = quint32(interleaved.size() * sizeof(float));
    QByteArray header;
    auto u32 = [&](quint32 v) { char b[4]; qToLittleEndian(v, b); header.append(b, 4); };
    auto u16 = [&](quint16 v) { char b[2]; qToLittleEndian(v, b); header.append(b, 2); };
    header.append("RIFF"); u32(36 + data); header.append("WAVE");
    header.append("fmt "); u32(16); u16(3 /* IEEE float */); u16(2); u32(quint32(rate));
    u32(quint32(rate) * 8); u16(8); u16(32);
    header.append("data"); u32(data);
    f.write(header);
    // Little-endian floats on every platform Cover Flow builds for.
    f.write(reinterpret_cast<const char *>(interleaved.data()), qint64(data));
    if (!f.commit()) { if (error) *error = f.errorString(); return false; }
    return true;
}

bool separate(const QString &source, const QString &outputDir, const MdxParameters &p,
              const Runner &runner, const Progress &progress, QString *error) {
    auto fail = [&](const QString &m) { if (error) *error = m; return false; };
    auto notify = [&](const QString &stage, double f) { if (progress.notify) progress.notify(stage, f); };
    if (!p.valid()) return fail("Choose matching UVR vocal/instrumental MDX settings.");
    if (!runner) return fail("No karaoke model is loaded.");

    notify("Reading audio", 0);
    Decoder decoder(SampleRate);
    QString openError;
    if (!decoder.open(source, &openError)) return fail(openError);
    QByteArray pcm;
    while (decoder.read(pcm, 65536) > 0)
        if (progress.stop()) return fail("Cancelled");
    const int frames = int(pcm.size() / qsizetype(2 * sizeof(float)));
    if (frames <= 0) return fail("This track has no audio to prepare.");
    std::vector<float> left(static_cast<size_t>(frames)), right(static_cast<size_t>(frames));
    {
        const float *in = reinterpret_cast<const float *>(pcm.constData());
        for (int i = 0; i < frames; ++i) {
            left[size_t(i)] = in[2 * i];
            right[size_t(i)] = in[2 * i + 1];
            if (!std::isfinite(left[size_t(i)]) || !std::isfinite(right[size_t(i)]))
                return fail("The source contains invalid audio.");
        }
        pcm.clear();
        pcm.squeeze();
    }

    const MdxSpectrum spectral(p.fft, p.frequency());
    const int chunk = p.chunk(), trim = p.fft / 2, step = chunk / 2;
    const int generated = chunk - 2 * trim;
    const qint64 total = qint64(frames) + trim + generated + trim - frames % generated;
    const size_t F = size_t(p.frequency()), T = size_t(p.time());
    std::vector<float> results(4 * size_t(frames), 0.f), weights(size_t(frames), 0.f);
    std::vector<int> starts;
    for (int s = 0; s < frames + trim; s += step) starts.push_back(s);

    std::vector<float> waveL(static_cast<size_t>(chunk)), waveR(static_cast<size_t>(chunk)), negative, positive, negOut, primL, primR;
    for (size_t number = 0; number < starts.size(); ++number) {
        if (progress.stop()) return fail("Cancelled");
        const int start = starts[number];
        const int length = int(std::min<qint64>(chunk, total - start));
        const int low = std::max(start, trim);
        const int high = std::min(start + length, trim + frames);
        std::fill(waveL.begin(), waveL.end(), 0.f);
        std::fill(waveR.begin(), waveR.end(), 0.f);
        for (int original = low; original < high; ++original) {
            waveL[size_t(original - start)] = left[size_t(original - trim)];
            waveR[size_t(original - start)] = right[size_t(original - trim)];
        }
        std::vector<float> packed = spectral.encode(waveL, waveR);
        for (size_t plane = 0; plane < 4; ++plane)
            for (size_t bin = 0; bin < std::min<size_t>(3, F); ++bin)
                for (size_t t = 0; t < T; ++t) packed[(plane * F + bin) * T + t] = 0.f;
        // Run on the spectrum and its negation and keep the odd part, as UVR does.
        QString runError;
        if (!runner(packed, positive, &runError)) return fail(runError.isEmpty() ? "The model failed." : runError);
        negative.resize(packed.size());
        std::transform(packed.begin(), packed.end(), negative.begin(), [](float v) { return -v; });
        if (!runner(negative, negOut, &runError)) return fail(runError.isEmpty() ? "The model failed." : runError);
        if (positive.size() != packed.size() || negOut.size() != packed.size()) return fail("Invalid MDX output size.");
        for (size_t i = 0; i < positive.size(); ++i) {
            positive[i] = (positive[i] - negOut[i]) * 0.5f;
            if (!std::isfinite(positive[i])) return fail("Model produced non-finite audio.");
        }
        if (!spectral.decode(positive, chunk, primL, primR)) return fail("Incorrect model output dimensions.");
        const float compensate = float(p.compensate);
        const bool vocalsFirst = p.primaryStem == "Vocals";
        for (int original = low; original < high; ++original) {
            const int local = original - start, destination = original - trim;
            const float weight = length > 2 ? float(0.5 - 0.5 * std::cos(2 * kPi * local / (length - 1))) : 1.f;
            const float pl = primL[size_t(local)] * compensate, pr = primR[size_t(local)] * compensate;
            const float cl = waveL[size_t(local)] - pl, cr = waveR[size_t(local)] - pr;
            const float stems[2][2] = {{vocalsFirst ? pl : cl, vocalsFirst ? pr : cr}, {vocalsFirst ? cl : pl, vocalsFirst ? cr : pr}};
            weights[size_t(destination)] += weight;
            for (size_t stem = 0; stem < 2; ++stem)
                for (size_t channel = 0; channel < 2; ++channel)
                    results[(stem * 2 + channel) * size_t(frames) + size_t(destination)] += stems[stem][channel] * weight;
        }
        notify("Separating vocals", double(number + 1) / double(starts.size()));
    }

    notify("Saving prepared audio", 1);
    float peak = 0;
    for (int i = 0; i < frames; ++i) {
        if (!(weights[size_t(i)] > 0)) return fail("Some frames were not processed.");
        for (size_t plane = 0; plane < 4; ++plane) {
            const float v = results[plane * size_t(frames) + size_t(i)] / weights[size_t(i)];
            if (!std::isfinite(v)) return fail("Invalid reconstructed audio.");
            peak = std::max(peak, std::abs(v));
        }
    }
    const float gain = std::min(1.f, 0.98f / std::max(0.98f, peak));
    QDir().mkpath(outputDir);
    std::vector<float> interleaved(2 * size_t(frames));
    for (size_t stem = 0; stem < 2; ++stem) {
        if (progress.stop()) return fail("Cancelled");
        for (size_t i = 0; i < size_t(frames); ++i)
            for (size_t channel = 0; channel < 2; ++channel)
                interleaved[2 * i + channel] = results[(stem * 2 + channel) * size_t(frames) + i] / weights[i] * gain;
        if (!writeWav(QDir(outputDir).filePath(stem == 0 ? "vocals.wav" : "instrumental.wav"), interleaved, SampleRate, error))
            return false;
    }
    return true;
}

// ---------- live mix ----------

namespace {
std::atomic<float> g_instrumental{1.f}, g_vocals{0.f};
}
void Mix::set(float instrumental, float vocals) { g_instrumental = instrumental; g_vocals = vocals; }
float Mix::instrumental() { return g_instrumental.load(); }
float Mix::vocals() { return g_vocals.load(); }

} // namespace Karaoke
