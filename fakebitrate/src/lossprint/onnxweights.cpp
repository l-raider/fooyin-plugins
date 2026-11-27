/*
 * Fooyin Fake Bitrate Detector Plugin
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

#include "onnxweights.h"

#include <bit>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>

namespace Fooyin::FakeBitrate::Lossprint {

namespace {

constexpr uint32_t WireVarint  = 0;
constexpr uint32_t Wire64      = 1;
constexpr uint32_t WireLength  = 2;
constexpr uint32_t Wire32      = 5;
constexpr int32_t OnnxFloat    = 1;  // TensorProto.DataType.FLOAT
constexpr uint32_t ModelGraph  = 7;
constexpr uint32_t GraphInit   = 5;
constexpr uint32_t TensorDims  = 1;
constexpr uint32_t TensorType  = 2;
constexpr uint32_t TensorFloat = 4;
constexpr uint32_t TensorName  = 8;
constexpr uint32_t TensorRaw   = 9;

//! Sequential reader over one protobuf message.
class Reader
{
public:
    explicit Reader(std::span<const std::byte> data)
        : m_data{data}
    { }

    [[nodiscard]] bool atEnd() const
    {
        return m_pos >= m_data.size();
    }

    std::optional<uint64_t> varint()
    {
        uint64_t value{0};
        for(int shift{0}; shift < 64; shift += 7) {
            if(atEnd()) {
                return {};
            }
            const auto byte = std::to_integer<uint64_t>(m_data[m_pos++]);
            value |= (byte & 0x7FU) << shift;
            if((byte & 0x80U) == 0) {
                return value;
            }
        }
        return {};
    }

    std::optional<std::span<const std::byte>> bytes(std::size_t count)
    {
        if(count > m_data.size() - m_pos) {
            return {};
        }
        const auto out = m_data.subspan(m_pos, count);
        m_pos += count;
        return out;
    }

    std::optional<std::span<const std::byte>> lengthDelimited()
    {
        const auto length = varint();
        return length ? bytes(static_cast<std::size_t>(*length)) : std::nullopt;
    }

    //! Skips a field of @p wire type; false when the type is unknown or truncated.
    bool skip(uint32_t wire)
    {
        switch(wire) {
            case WireVarint:
                return varint().has_value();
            case Wire64:
                return bytes(8).has_value();
            case WireLength:
                return lengthDelimited().has_value();
            case Wire32:
                return bytes(4).has_value();
            default:
                return false;
        }
    }

    /*!
     * Calls @p onField(number, wire) for every field; the callback consumes
     * the value and returns false on malformed input.
     */
    bool fields(const std::function<bool(uint32_t, uint32_t)>& onField)
    {
        while(!atEnd()) {
            const auto key = varint();
            if(!key) {
                return false;
            }
            const auto number = static_cast<uint32_t>(*key >> 3);
            const auto wire   = static_cast<uint32_t>(*key & 7U);
            if(!onField(number, wire)) {
                return false;
            }
        }
        return true;
    }

private:
    std::span<const std::byte> m_data;
    std::size_t m_pos{0};
};

//! Fails on a length that is not a whole number of floats.
bool appendFloats(std::span<const std::byte> raw, std::vector<float>& out)
{
    if(raw.size() % sizeof(float) != 0) {
        return false;
    }
    const std::size_t count = raw.size() / sizeof(float);
    const std::size_t first = out.size();
    out.resize(first + count);
    std::memcpy(out.data() + first, raw.data(), count * sizeof(float));
    if constexpr(std::endian::native == std::endian::big) {
        for(std::size_t i{first}; i < out.size(); ++i) {
            out[i] = std::bit_cast<float>(std::byteswap(std::bit_cast<uint32_t>(out[i])));
        }
    }
    return true;
}

struct ParsedTensor
{
    std::string name;
    Tensor tensor;
    int32_t type{0};
};

std::optional<ParsedTensor> parseTensor(std::span<const std::byte> message)
{
    ParsedTensor parsed;
    Reader reader{message};
    const bool ok = reader.fields([&](uint32_t number, uint32_t wire) {
        if(number == TensorDims && wire == WireVarint) {
            const auto dim = reader.varint();
            parsed.tensor.dims.push_back(static_cast<int64_t>(dim.value_or(0)));
            return dim.has_value();
        }
        if(number == TensorDims && wire == WireLength) {  // packed
            const auto packed = reader.lengthDelimited();
            if(!packed) {
                return false;
            }
            Reader dims{*packed};
            while(!dims.atEnd()) {
                const auto dim = dims.varint();
                if(!dim) {
                    return false;
                }
                parsed.tensor.dims.push_back(static_cast<int64_t>(*dim));
            }
            return true;
        }
        if(number == TensorType && wire == WireVarint) {
            const auto type = reader.varint();
            parsed.type     = static_cast<int32_t>(type.value_or(0));
            return type.has_value();
        }
        if(number == TensorName && wire == WireLength) {
            const auto name = reader.lengthDelimited();
            if(name) {
                parsed.name.assign(reinterpret_cast<const char*>(name->data()), name->size());
            }
            return name.has_value();
        }
        if((number == TensorRaw || number == TensorFloat) && wire == WireLength) {
            const auto raw = reader.lengthDelimited();
            return raw && appendFloats(*raw, parsed.tensor.values);
        }
        if(number == TensorFloat && wire == Wire32) {  // unpacked float_data
            const auto raw = reader.bytes(4);
            return raw && appendFloats(*raw, parsed.tensor.values);
        }
        return reader.skip(wire);
    });
    if(!ok) {
        return {};
    }
    return parsed;
}

} // namespace

std::size_t Tensor::elementCount() const
{
    std::size_t product{1};
    for(const int64_t dim : dims) {
        if(dim < 0 || __builtin_mul_overflow(product, static_cast<std::size_t>(dim), &product)) {
            return std::numeric_limits<std::size_t>::max();
        }
    }
    return product;
}

std::expected<std::map<std::string, Tensor>, std::string> readOnnxInitializers(std::span<const std::byte> model)
{
    std::optional<std::span<const std::byte>> graph;
    Reader top{model};
    const bool topOk = top.fields([&](uint32_t number, uint32_t wire) {
        if(number == ModelGraph && wire == WireLength) {
            graph = top.lengthDelimited();
            return graph.has_value();
        }
        return top.skip(wire);
    });
    if(!topOk || !graph) {
        return std::unexpected{std::string{"not an ONNX model"}};
    }

    std::map<std::string, Tensor> tensors;
    std::string error;
    Reader reader{*graph};
    const bool graphOk = reader.fields([&](uint32_t number, uint32_t wire) {
        if(number != GraphInit || wire != WireLength) {
            return reader.skip(wire);
        }
        const auto message = reader.lengthDelimited();
        if(!message) {
            return false;
        }
        auto parsed = parseTensor(*message);
        if(!parsed) {
            return false;
        }
        if(parsed->type != OnnxFloat || parsed->tensor.values.size() != parsed->tensor.elementCount()) {
            error = "initializer " + parsed->name + " is not a complete float32 tensor";
            return false;
        }
        tensors.insert_or_assign(std::move(parsed->name), std::move(parsed->tensor));
        return true;
    });
    if(!graphOk) {
        return std::unexpected{error.empty() ? std::string{"malformed ONNX graph"} : error};
    }
    return tensors;
}

} // namespace Fooyin::FakeBitrate::Lossprint
