#include "Karaoke.h"

#ifdef COVERFLOW_HAS_ONNX
#include <onnxruntime_cxx_api.h>
#include <QThread>
#include <array>
#include <mutex>
#endif

namespace Karaoke {

#ifdef COVERFLOW_HAS_ONNX

namespace {
Ort::Env &environment() {
    static Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "CoverFlow");
    return env;
}

// One MDX network (CFMDXRuntime.mm on the iPad, CPU execution here).
struct OnnxModel {
    Ort::Session session{nullptr};
    std::string input, output;
    std::array<int64_t, 4> shape{};
    size_t count = 0;
    std::mutex lock;
};
}

bool onnxAvailable() { return true; }

Runner onnxRunner(const QString &modelPath, const MdxParameters &p, QString *error) {
    try {
        auto model = std::make_shared<OnnxModel>();
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(std::max(1, QThread::idealThreadCount()));
        options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        for (const char *batch : {"batch_size", "batch", "batch_dim"})
            Ort::ThrowOnError(Ort::GetApi().AddFreeDimensionOverrideByName(options, batch, 1));
#ifdef _WIN32
        const std::wstring path = modelPath.toStdWString();
#else
        const std::string path = modelPath.toStdString();
#endif
        model->session = Ort::Session(environment(), path.c_str(), options);
        if (model->session.GetInputCount() != 1 || model->session.GetOutputCount() != 1)
            throw std::runtime_error("Choose a single-input, single-output MDX model.");
        Ort::AllocatorWithDefaultOptions allocator;
        model->input = model->session.GetInputNameAllocated(0, allocator).get();
        model->output = model->session.GetOutputNameAllocated(0, allocator).get();
        model->shape = {1, 4, p.frequency(), p.time()};
        model->count = size_t(4) * size_t(p.frequency()) * size_t(p.time());
        for (const auto &info : {model->session.GetInputTypeInfo(0), model->session.GetOutputTypeInfo(0)}) {
            const auto tensor = info.GetTensorTypeAndShapeInfo();
            const auto dimensions = tensor.GetShape();
            if (tensor.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || dimensions.size() != 4)
                throw std::runtime_error("The model must process float32 stereo spectra.");
            for (size_t i = 0; i < 4; ++i)
                if (dimensions[i] >= 0 && dimensions[i] != model->shape[i])
                    throw std::runtime_error("The model dimensions do not match its UVR settings.");
        }
        return [model](const std::vector<float> &input, std::vector<float> &output, QString *error) {
            try {
                std::lock_guard guard(model->lock);
                if (input.size() != model->count) throw std::runtime_error("Incorrect MDX input size.");
                auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
                auto tensor = Ort::Value::CreateTensor<float>(memory, const_cast<float *>(input.data()), model->count,
                                                              model->shape.data(), 4);
                const char *in = model->input.c_str(), *out = model->output.c_str();
                auto outputs = model->session.Run(Ort::RunOptions{nullptr}, &in, &tensor, 1, &out, 1);
                const auto info = outputs[0].GetTensorTypeAndShapeInfo();
                const auto dimensions = info.GetShape();
                if (dimensions.size() != 4 || !std::equal(dimensions.begin(), dimensions.end(), model->shape.begin())
                    || info.GetElementCount() != model->count || info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT)
                    throw std::runtime_error("The model returned invalid spectra.");
                const float *data = outputs[0].GetTensorData<float>();
                output.assign(data, data + model->count);
                return true;
            } catch (const std::exception &e) {
                if (error) *error = QString::fromUtf8(e.what());
                return false;
            }
        };
    } catch (const std::exception &e) {
        if (error) *error = QString::fromUtf8(e.what());
        return {};
    }
}

#else

bool onnxAvailable() { return false; }
Runner onnxRunner(const QString &, const MdxParameters &, QString *error) {
    if (error) *error = "This build of Cover Flow was made without ONNX Runtime, so it can’t run karaoke models.";
    return {};
}

#endif

} // namespace Karaoke
