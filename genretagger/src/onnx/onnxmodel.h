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

#pragma once

#include <QString>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Fooyin::GenreTagger {

/*!
 * A neural network in an ONNX file, run on the CPU.
 *
 * Every function throws std::exception on failure. run() must not be called
 * from two threads at once.
 */
class OnnxModel
{
public:
    //! Loads @p path. @p threads is how many threads one run may use.
    OnnxModel(const QString& path, std::string input, std::vector<std::string> outputs, int threads);
    ~OnnxModel();

    OnnxModel(OnnxModel&&) noexcept;
    OnnxModel& operator=(OnnxModel&&) noexcept;

    /*!
     * Runs the model on @p data of @p shape, whose first dimension counts the
     * rows. Returns the values of each output, row by row; @p widths are the
     * values per row each output must have.
     */
    [[nodiscard]] std::vector<std::vector<float>> run(std::span<const float> data, std::span<const int64_t> shape,
                                                      std::span<const size_t> widths);

private:
    struct Private;
    std::unique_ptr<Private> p;
};

} // namespace Fooyin::GenreTagger
