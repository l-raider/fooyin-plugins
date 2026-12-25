/*
 * Fooyin Key Analyzer Plugin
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

#include "detectors/keydetector.h"
#include "keytags.h"
#include "musicalkey.h"

#include <core/track.h>

#include <QString>

#include <cstdint>
#include <optional>

namespace Fooyin::KeyAnalyzer {

struct KeyResult
{
    enum class Status : uint8_t
    {
        Analysed, ///< key is set
        Skipped,  ///< The track has a valid key and skipping is on
        Error     ///< Decoding or analysis failure
    };

    Track track;
    std::optional<MusicalKey> key;          ///< The detected or manually changed key
    KeyNotation notation{};                 ///< How the key is shown and written, fixed when the scan starts
    KeyTags stored;                         ///< Key fields the file has now
    Status status{Status::Analysed};
    QString errorString;                    ///< Populated when status == Error
    QString saveError;                      ///< Why the last attempt to save failed
    bool writable{true};                    ///< False when the source cannot store metadata
    bool withKeyField{false};               ///< An existing KEY field is updated too (see updatesKeyField())
    bool savedTag{false};                   ///< The stored key was written in this session
    std::optional<KeyAlgorithm> algorithm;  ///< The detector that analysed the track, unset when none ran
    KeyChange change{KeyChange::Add};       ///< What saving would do; kept up to date by the results model

    //! The key as shown and written, empty without one.
    [[nodiscard]] QString keyText() const
    {
        return key ? KeyAnalyzer::keyText(*key, notation) : QString{};
    }
};

} // namespace Fooyin::KeyAnalyzer
