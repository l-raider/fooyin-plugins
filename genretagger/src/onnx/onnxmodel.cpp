/*
 * Fooyin Genre Tagger Plugin
 * Copyright © 2026
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "onnxmodel.h"

#include "onnxruntimelibrary.h"

// The functions are looked up at run time; see onnxruntimelibrary.h.
#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>
#undef ORT_API_MANUAL_INIT

#include <QFile>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace Fooyin::GenreTagger {

namespace {

Ort::Env makeEnvironment()
{
    Ort::InitApi(&onnxRuntimeApi());
    return Ort::Env{ORT_LOGGING_LEVEL_ERROR, "genretagger"};
}

Ort::SessionOptions sessionOptions(int threads)
{
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(std::max(1, threads));
    options.SetInterOpNumThreads(1);
    options.SetGraphOptimizationLevel(ORT_ENABLE_ALL);
    // Idle threads sleep instead of polling for work, which would take the CPU
    // from playback and decoding.
    options.AddConfigEntry("session.intra_op.allow_spinning", "0");
    options.AddConfigEntry("session.inter_op.allow_spinning", "0");
    return options;
}

} // namespace

struct OnnxModel::Private
{
    Private(const QString& path, std::string input_, std::vector<std::string> outputs_, int threads)
        : environment{makeEnvironment()}
        , session{environment, QFile::encodeName(path).constData(), sessionOptions(threads)}
        , memory{Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault)}
        , input{std::move(input_)}
        , outputs{std::move(outputs_)}
    { }

    Ort::Env environment; //!< Shared by all models, and released with the last one
    Ort::Session session;
    Ort::MemoryInfo memory;
    std::string input;
    std::vector<std::string> outputs;
};

OnnxModel::OnnxModel(const QString& path, std::string input, std::vector<std::string> outputs, int threads)
    : p{std::make_unique<Private>(path, std::move(input), std::move(outputs), threads)}
{ }

OnnxModel::~OnnxModel()                               = default;
OnnxModel::OnnxModel(OnnxModel&&) noexcept            = default;
OnnxModel& OnnxModel::operator=(OnnxModel&&) noexcept = default;

std::vector<std::vector<float>> OnnxModel::run(std::span<const float> data, std::span<const int64_t> shape,
                                               std::span<const size_t> widths)
{
    // ONNX Runtime only reads the input, but its interface takes it as mutable.
    const auto tensor = Ort::Value::CreateTensor<float>(p->memory, const_cast<float*>(data.data()), data.size(),
                                                        shape.data(), shape.size());
    const char* input = p->input.c_str();
    std::vector<const char*> outputs;
    for(const auto& name : p->outputs) {
        outputs.push_back(name.c_str());
    }
    const auto values = p->session.Run(Ort::RunOptions{nullptr}, &input, &tensor, 1, outputs.data(), outputs.size());

    const auto rows = static_cast<size_t>(shape.front());
    std::vector<std::vector<float>> result;
    for(size_t i{0}; i < values.size(); ++i) {
        const auto count = values[i].GetTensorTypeAndShapeInfo().GetElementCount();
        if(count != rows * widths[i]) {
            throw std::runtime_error{"the model has an unexpected output size (" + p->outputs[i] + ")"};
        }
        const auto* first = values[i].GetTensorData<float>();
        result.emplace_back(first, first + count);
    }
    return result;
}

} // namespace Fooyin::GenreTagger
