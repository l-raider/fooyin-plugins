/*
 * Fooyin BPM Analyzer Plugin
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

#pragma once

// Reads the reference tensors written by tools/beatthis/make_reference.py:
// "BTT1", uint32 ndim, uint32 dims[ndim], float32 little-endian data.

#include <QFile>
#include <QString>

#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace Fooyin::BpmAnalyzer::TestSupport {

struct RefTensor
{
    std::vector<std::size_t> dims;
    std::vector<float> values;
};

inline QString beatThisDataPath(const char* name)
{
    return QStringLiteral(BPMANALYZER_TEST_SOURCE_DIR "/data/beatthis/") + QString::fromLatin1(name);
}

inline std::optional<RefTensor> readRefTensor(const char* name)
{
    QFile file{beatThisDataPath(name)};
    if(!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QByteArray bytes = file.readAll();
    if(bytes.size() < 8 || !bytes.startsWith("BTT1")) {
        return {};
    }
    uint32_t ndim{0};
    std::memcpy(&ndim, bytes.constData() + 4, 4);
    const auto headerSize = static_cast<qsizetype>(8 + 4 * ndim);
    if(ndim > 8 || bytes.size() < headerSize) {
        return {};
    }
    RefTensor tensor;
    std::size_t count{1};
    for(uint32_t i{0}; i < ndim; ++i) {
        uint32_t dim{0};
        std::memcpy(&dim, bytes.constData() + 8 + 4 * i, 4);
        tensor.dims.push_back(dim);
        count *= dim;
    }
    if(static_cast<std::size_t>(bytes.size() - headerSize) != count * sizeof(float)) {
        return {};
    }
    tensor.values.resize(count);
    std::memcpy(tensor.values.data(), bytes.constData() + headerSize, count * sizeof(float));
    return tensor;
}

} // namespace Fooyin::BpmAnalyzer::TestSupport
