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

#include "rules/fieldchange.h"
#include "rules/moods.h"

#include <core/coresettings.h>

#include <QByteArray>
#include <QString>
#include <QThread>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cmath>

namespace Fooyin::GenreTagger {

// Settings keys
constexpr PerField<const char*> SettingWriteField{"GenreTagger/WriteGenre", "GenreTagger/WriteStyle",
                                                  "GenreTagger/WriteMood"};
constexpr PerField<const char*> SettingLimit{"GenreTagger/MaximumGenres", "GenreTagger/MaximumStyles",
                                             "GenreTagger/MaximumMoods"};
constexpr PerField<const char*> SettingOverwrite{"GenreTagger/OverwriteGenre", "GenreTagger/OverwriteStyle",
                                                 "GenreTagger/OverwriteMood"};
constexpr auto SettingBroaderGenres    = "GenreTagger/BroaderGenres";
constexpr auto SettingStyleMinimum     = "GenreTagger/MinimumStyleScore";
constexpr auto SettingMoodMinimum      = "GenreTagger/MinimumMoodScore"; ///< Followed by the name of the mood
constexpr auto SettingExistingTags     = "GenreTagger/ExistingTags";
constexpr auto SettingConcurrencyAuto  = "GenreTagger/ConcurrencyAuto";
constexpr auto SettingConcurrencyCount = "GenreTagger/ConcurrencyCount";

constexpr PerField<int> DefaultLimit{2, 4, 2};
constexpr PerField<int> MaximumLimit{5, 10, 5};
//! The minimum scores the settings allow, on the models' scale from 0 to 1.
constexpr double LowestMinimum  = 0.01;
constexpr double HighestMinimum = 0.99;

using MoodMinimums = std::array<float, BasicMoods.size()>;

/*!
 * Default minimum score of a genre or style. On MTG-Jamendo more than half of
 * the styles above it are right, and 94% of the tracks get one.
 */
constexpr float StyleMinimum = 0.1F;

//! Highest thread count the settings allow.
inline int maximumThreadCount()
{
    return std::max(1, QThread::idealThreadCount());
}

inline MoodMinimums defaultMoodMinimums()
{
    MoodMinimums minimums{};
    std::ranges::transform(BasicMoods, minimums.begin(), &MoodModel::minimum);
    return minimums;
}

//! Single source of truth for the plugin's persisted settings.
struct GenreTaggerSettings
{
    PerField<bool> fields{true, true, true}; ///< Which tags to fill
    PerField<int> limits{DefaultLimit};      ///< The most values per tag
    bool broaderGenres{false};               ///< House instead of Deep House; the style keeps the exact name
    float styleMinimum{StyleMinimum};        ///< Lowest score for a genre or style to be used
    MoodMinimums moodMinimums{defaultMoodMinimums()};
    PerField<bool> overwrite;                        ///< Replace existing tags, whatever existingTags says
    ExistingTags existingTags{ExistingTags::FillIn}; ///< Never Replace; see existingTagsMode()
    bool concurrencyAuto{true};
    int concurrencyCount{maximumThreadCount()};

    //! The stored settings; values that make no sense fall back to the nearest valid one or the default.
    static GenreTaggerSettings load()
    {
        const FySettings settings;
        const auto value = [&settings](const char* key, const QVariant& fallback) {
            return settings.value(QLatin1String{key}, fallback);
        };
        GenreTaggerSettings result;
        for(const Field field : AllFields) {
            result.fields[field] = value(SettingWriteField[field], true).toBool();
            result.limits[field]
                = std::clamp(value(SettingLimit[field], DefaultLimit[field]).toInt(), 1, MaximumLimit[field]);
            result.overwrite[field] = value(SettingOverwrite[field], false).toBool();
        }
        const auto minimum = [&value](const QByteArray& key, float fallback) {
            bool ok{false};
            const double stored = value(key.constData(), fallback).toDouble(&ok);
            return ok && std::isfinite(stored)
                     ? static_cast<float>(std::clamp(stored, LowestMinimum, HighestMinimum))
                     : fallback;
        };
        result.broaderGenres = value(SettingBroaderGenres, false).toBool();
        result.styleMinimum  = minimum(SettingStyleMinimum, StyleMinimum);
        for(size_t i{0}; i < BasicMoods.size(); ++i) {
            result.moodMinimums.at(i) = minimum(moodMinimumKey(i), BasicMoods.at(i).minimum);
        }
        const int existing = value(SettingExistingTags, 0).toInt();
        if(existing == static_cast<int>(ExistingTags::SkipWithGenre)
           || existing == static_cast<int>(ExistingTags::Add)) {
            result.existingTags = static_cast<ExistingTags>(existing);
        }
        result.concurrencyAuto  = value(SettingConcurrencyAuto, true).toBool();
        result.concurrencyCount = std::clamp(value(SettingConcurrencyCount, maximumThreadCount()).toInt(), 1,
                                             maximumThreadCount());
        return result;
    }

    void save() const
    {
        FySettings settings;
        for(const Field field : AllFields) {
            settings.setValue(QLatin1String{SettingWriteField[field]}, fields[field]);
            settings.setValue(QLatin1String{SettingLimit[field]}, limits[field]);
            settings.setValue(QLatin1String{SettingOverwrite[field]}, overwrite[field]);
        }
        settings.setValue(QLatin1String{SettingBroaderGenres}, broaderGenres);
        settings.setValue(QLatin1String{SettingStyleMinimum}, styleMinimum);
        for(size_t i{0}; i < BasicMoods.size(); ++i) {
            settings.setValue(QLatin1String{moodMinimumKey(i)}, moodMinimums.at(i));
        }
        settings.setValue(QLatin1String{SettingExistingTags}, static_cast<int>(existingTags));
        settings.setValue(QLatin1String{SettingConcurrencyAuto}, concurrencyAuto);
        settings.setValue(QLatin1String{SettingConcurrencyCount}, concurrencyCount);
    }

    //! Threads the model uses.
    [[nodiscard]] int threadCount() const
    {
        return concurrencyAuto ? maximumThreadCount() : std::clamp(concurrencyCount, 1, maximumThreadCount());
    }

    //! What a scan does with tags that are there already.
    [[nodiscard]] PerField<ExistingTags> existingTagsMode() const
    {
        PerField<ExistingTags> mode;
        for(const Field field : AllFields) {
            mode[field] = overwrite[field] ? ExistingTags::Replace : existingTags;
        }
        return mode;
    }

    static QByteArray moodMinimumKey(size_t mood)
    {
        return QByteArray{SettingMoodMinimum} + BasicMoods.at(mood).name;
    }
};

} // namespace Fooyin::GenreTagger
