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
#include "musicalkey.h"

#include <core/coresettings.h>

#include <QString>
#include <QThread>
#include <QVariant>

#include <algorithm>
#include <array>
#include <optional>
#include <span>

namespace Fooyin::KeyAnalyzer {

// Settings keys
constexpr auto SettingAlgorithm        = "KeyAnalyzer/Algorithm";
constexpr auto SettingSampleLength     = "KeyAnalyzer/SampleLength";
constexpr auto SettingSkipExisting     = "KeyAnalyzer/SkipExisting";
constexpr auto SettingNotation         = "KeyAnalyzer/Notation";
constexpr auto SettingConcurrencyAuto  = "KeyAnalyzer/ConcurrencyAuto";
constexpr auto SettingConcurrencyCount = "KeyAnalyzer/ConcurrencyCount";

constexpr KeyAlgorithm DefaultAlgorithm = KeyAlgorithm::KeyFinder;
constexpr KeyNotation DefaultNotation   = KeyNotation::Camelot;
//! Seconds analysed from the start of a track; 0 for the whole track.
constexpr int DefaultSampleLength     = 0;
constexpr int MaximumSampleLength     = 3600;
constexpr bool DefaultSkipExisting    = true;
constexpr int DefaultConcurrencyCount = 1;

//! The algorithms the settings offer, in the order shown.
inline std::span<const KeyAlgorithm> availableAlgorithms()
{
    static constexpr std::array Algorithms{KeyAlgorithm::KeyFinder, KeyAlgorithm::QueenMary};
    return Algorithms;
}

//! The notations the settings offer, in the order shown.
inline std::span<const KeyNotation> availableNotations()
{
    static constexpr std::array Notations{KeyNotation::Camelot, KeyNotation::OpenKey, KeyNotation::Traditional};
    return Notations;
}

//! Name of @p algorithm for the results tooltip and the CSV export (not translated).
inline QString algorithmName(KeyAlgorithm algorithm)
{
    switch(algorithm) {
        case KeyAlgorithm::KeyFinder:
            return QStringLiteral("libkeyfinder");
        case KeyAlgorithm::QueenMary:
            return QStringLiteral("Queen Mary");
    }
    return {};
}

//! The one of @p choices stored as @p value, or nullopt when there is none.
template <typename Enum>
std::optional<Enum> choiceFromValue(const QVariant& value, std::span<const Enum> choices)
{
    // Only plain integers: toInt() would read "1.5" or "true" as a choice.
    const int type = value.typeId();
    if(type != QMetaType::Int && type != QMetaType::UInt && type != QMetaType::LongLong
       && type != QMetaType::ULongLong && type != QMetaType::QString) {
        return {};
    }
    bool ok{false};
    const int number = value.toInt(&ok);
    const auto found = std::ranges::find(choices, number, [](Enum choice) { return static_cast<int>(choice); });
    if(!ok || found == choices.end()) {
        return {};
    }
    return *found;
}

//! Highest thread count the settings allow.
inline int maximumThreadCount()
{
    return std::max(1, QThread::idealThreadCount());
}

//! Single source of truth for the plugin's persisted settings.
struct KeyAnalyzerSettings
{
    KeyAlgorithm algorithm{DefaultAlgorithm};
    int sampleLength{DefaultSampleLength};
    bool skipExisting{DefaultSkipExisting};
    KeyNotation notation{DefaultNotation};
    bool concurrencyAuto{false};
    int concurrencyCount{DefaultConcurrencyCount};

    //! The stored settings; values that make no sense fall back to the nearest valid one or the default.
    static KeyAnalyzerSettings load()
    {
        const FySettings settings;
        const auto value = [&settings](const char* key, const QVariant& fallback = {}) {
            return settings.value(QLatin1String{key}, fallback);
        };
        KeyAnalyzerSettings result;
        result.algorithm = choiceFromValue(value(SettingAlgorithm), availableAlgorithms()).value_or(DefaultAlgorithm);
        result.sampleLength
            = std::clamp(value(SettingSampleLength, DefaultSampleLength).toInt(), 0, MaximumSampleLength);
        result.skipExisting     = value(SettingSkipExisting, DefaultSkipExisting).toBool();
        result.notation         = choiceFromValue(value(SettingNotation), availableNotations()).value_or(DefaultNotation);
        result.concurrencyAuto  = value(SettingConcurrencyAuto, false).toBool();
        result.concurrencyCount = std::clamp(value(SettingConcurrencyCount, DefaultConcurrencyCount).toInt(), 1,
                                             maximumThreadCount());
        return result;
    }

    //! Worker threads a scan uses.
    [[nodiscard]] int threadCount() const
    {
        return concurrencyAuto ? maximumThreadCount() : std::clamp(concurrencyCount, 1, maximumThreadCount());
    }

    void save() const
    {
        FySettings settings;
        settings.setValue(QLatin1String{SettingAlgorithm}, static_cast<int>(algorithm));
        settings.setValue(QLatin1String{SettingSampleLength}, sampleLength);
        settings.setValue(QLatin1String{SettingSkipExisting}, skipExisting);
        settings.setValue(QLatin1String{SettingNotation}, static_cast<int>(notation));
        settings.setValue(QLatin1String{SettingConcurrencyAuto}, concurrencyAuto);
        settings.setValue(QLatin1String{SettingConcurrencyCount}, concurrencyCount);
    }
};

} // namespace Fooyin::KeyAnalyzer
