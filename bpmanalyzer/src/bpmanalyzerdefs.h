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

#include "detectors/tempodetector.h"

#include <core/coresettings.h>

#include <QString>
#include <QVariant>
#include <QThread>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>

namespace Fooyin::BpmAnalyzer {

// Standard tag field written to track metadata
constexpr auto BpmTagField = "BPM";

// Settings keys
constexpr auto SettingAnalysisSampleLength = "BpmAnalyzer/SampleLength";
constexpr auto SettingSkipExisting         = "BpmAnalyzer/SkipExisting";
constexpr auto SettingBpmPrecision         = "BpmAnalyzer/Precision";
constexpr auto SettingConcurrencyAuto      = "BpmAnalyzer/ConcurrencyAuto";
constexpr auto SettingConcurrencyCount     = "BpmAnalyzer/ConcurrencyCount";
constexpr auto SettingAlgorithm            = "BpmAnalyzer/Algorithm";

// Defaults
constexpr int DefaultSampleLength      = 60;  // seconds
constexpr int DefaultConcurrencyCount  = 1;
constexpr int DefaultBpmPrecision      = 0;   // Integer
//! The most accurate detector in the measurement (README, "How the tempo is found").
constexpr BpmAlgorithm DefaultAlgorithm = BpmAlgorithm::BeatThis;
//! Beat This! peaks at about 70 MB per analysis; this keeps a scan near 560 MB.
constexpr int MaxBeatThisThreads = 8;

//! Tempos outside this range are reported as failed detections. 220 keeps
//! quicksteps (195-215 BPM in Ballroom), which Beat This! finds.
constexpr double MinReportedBpm = 40.0;
constexpr double MaxReportedBpm = 220.0;

//! The algorithms the settings offer, in the order shown.
inline std::span<const BpmAlgorithm> availableAlgorithms()
{
    static constexpr std::array Algorithms{BpmAlgorithm::BeatThis, BpmAlgorithm::QueenMary, BpmAlgorithm::SoundTouch};
    return Algorithms;
}

//! Name of @p algorithm for the results tooltip and the CSV export (not translated).
inline QString algorithmName(BpmAlgorithm algorithm)
{
    switch(algorithm) {
        case BpmAlgorithm::SoundTouch:
            return QStringLiteral("SoundTouch");
        case BpmAlgorithm::QueenMary:
            return QStringLiteral("Queen Mary");
        case BpmAlgorithm::BeatThis:
            return QStringLiteral("Beat This!");
    }
    return {};
}

//! @p value as an algorithm, or nullopt when it names none of availableAlgorithms().
inline std::optional<BpmAlgorithm> algorithmFromValue(const QVariant& value)
{
    // Only plain integers: toInt() would read "1.5" or "true" as a choice.
    const int type = value.typeId();
    if(type != QMetaType::Int && type != QMetaType::UInt && type != QMetaType::LongLong
       && type != QMetaType::ULongLong && type != QMetaType::QString) {
        return {};
    }
    bool ok{false};
    const int number = value.toInt(&ok);
    if(!ok) {
        return {};
    }
    for(const BpmAlgorithm algorithm : availableAlgorithms()) {
        if(static_cast<int>(algorithm) == number) {
            return algorithm;
        }
    }
    return {};
}

//! Single source of truth for the plugin's persisted settings.
struct BpmAnalyzerSettings
{
    int sampleLength{DefaultSampleLength};
    bool skipExisting{false};
    int bpmPrecision{DefaultBpmPrecision};
    bool concurrencyAuto{false};
    int concurrencyCount{DefaultConcurrencyCount};
    BpmAlgorithm algorithm{DefaultAlgorithm};

    static BpmAnalyzerSettings load()
    {
        FySettings settings;
        BpmAnalyzerSettings result;
        result.sampleLength = std::clamp(
            settings.value(QLatin1String{SettingAnalysisSampleLength},
                           DefaultSampleLength).toInt(),
            1, 600);
        result.skipExisting = settings.value(QLatin1String{SettingSkipExisting}, false).toBool();
        // An out-of-range stored value (hand-edited or from another version)
        // falls back to the default, which is also what the dialog shows.
        result.bpmPrecision = settings.value(QLatin1String{SettingBpmPrecision},
                                             DefaultBpmPrecision).toInt();
        if(result.bpmPrecision < 0 || result.bpmPrecision > 2) {
            result.bpmPrecision = DefaultBpmPrecision;
        }
        result.concurrencyAuto = settings.value(QLatin1String{SettingConcurrencyAuto}, false).toBool();
        result.concurrencyCount = settings.value(QLatin1String{SettingConcurrencyCount},
                                                 DefaultConcurrencyCount).toInt();
        // Unknown values (hand-edited, or an algorithm a later version added)
        // fall back to the default.
        result.algorithm = algorithmFromValue(settings.value(QLatin1String{SettingAlgorithm}))
                               .value_or(DefaultAlgorithm);
        return result;
    }

    //! Worker threads a scan uses.
    [[nodiscard]] int threadCount() const
    {
        const int threads
            = concurrencyAuto ? std::max(1, QThread::idealThreadCount()) : std::max(1, concurrencyCount);
        return algorithm == BpmAlgorithm::BeatThis ? std::min(threads, MaxBeatThisThreads) : threads;
    }

    void save() const
    {
        FySettings settings;
        settings.setValue(QLatin1String{SettingAnalysisSampleLength}, sampleLength);
        settings.setValue(QLatin1String{SettingSkipExisting}, skipExisting);
        settings.setValue(QLatin1String{SettingBpmPrecision}, bpmPrecision);
        settings.setValue(QLatin1String{SettingConcurrencyAuto}, concurrencyAuto);
        settings.setValue(QLatin1String{SettingConcurrencyCount}, concurrencyCount);
        settings.setValue(QLatin1String{SettingAlgorithm}, static_cast<int>(algorithm));
    }
};

//! Formats a BPM value with the configured precision (0, 1 or 2 decimals).
inline QString formatBpmValue(float bpm, int precision)
{
    switch(precision) {
        case 1:
            return QString::number(static_cast<double>(bpm), 'f', 1);
        case 2:
            return QString::number(static_cast<double>(bpm), 'f', 2);
        default:
            return QString::number(static_cast<int>(std::round(bpm)));
    }
}

} // namespace Fooyin::BpmAnalyzer
