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
constexpr auto SettingStrictness       = "GenreTagger/Strictness";
constexpr auto SettingExistingTags     = "GenreTagger/ExistingTags";
constexpr auto SettingConcurrencyAuto  = "GenreTagger/ConcurrencyAuto";
constexpr auto SettingConcurrencyCount = "GenreTagger/ConcurrencyCount";

constexpr PerField<int> DefaultLimit{2, 4, 2};
constexpr PerField<int> MaximumLimit{5, 10, 5};
//! Strictness goes from -MaximumStrictness (looser) to MaximumStrictness (stricter).
constexpr int MaximumStrictness = 2;

/*!
 * Minimum score of a genre or style with the normal strictness. On MTG-Jamendo
 * more than half of the styles above it are right, and 94% of the tracks get one.
 */
constexpr float StyleMinimum = 0.1F;

//! Highest thread count the settings allow.
inline int maximumThreadCount()
{
    return std::max(1, QThread::idealThreadCount());
}

//! @p minimum for another strictness; always above 0 and below 1.
inline float adjustedMinimum(float minimum, int strictness)
{
    // On the scale the models work on internally, where scores near 0 and 1 are spread out.
    constexpr float Step = 0.5F;
    const float logit    = std::log(minimum / (1.0F - minimum)) + Step * static_cast<float>(strictness);
    return 1.0F / (1.0F + std::exp(-logit));
}

//! Single source of truth for the plugin's persisted settings.
struct GenreTaggerSettings
{
    PerField<bool> fields{true, true, true}; ///< Which tags to fill
    PerField<int> limits{DefaultLimit};      ///< The most values per tag
    int strictness{0};
    ExistingTags existingTags{ExistingTags::FillIn};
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
        }
        result.strictness = std::clamp(value(SettingStrictness, 0).toInt(), -MaximumStrictness, MaximumStrictness);
        const int existing = value(SettingExistingTags, 0).toInt();
        if(existing > 0 && existing <= static_cast<int>(ExistingTags::Add)) {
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
        }
        settings.setValue(QLatin1String{SettingStrictness}, strictness);
        settings.setValue(QLatin1String{SettingExistingTags}, static_cast<int>(existingTags));
        settings.setValue(QLatin1String{SettingConcurrencyAuto}, concurrencyAuto);
        settings.setValue(QLatin1String{SettingConcurrencyCount}, concurrencyCount);
    }

    //! Threads the model uses.
    [[nodiscard]] int threadCount() const
    {
        return concurrencyAuto ? maximumThreadCount() : std::clamp(concurrencyCount, 1, maximumThreadCount());
    }

    [[nodiscard]] float styleMinimum() const
    {
        return adjustedMinimum(StyleMinimum, strictness);
    }

    [[nodiscard]] std::array<float, BasicMoods.size()> moodMinimums() const
    {
        std::array<float, BasicMoods.size()> minimums{};
        std::ranges::transform(BasicMoods, minimums.begin(), [this](const MoodModel& mood) {
            return adjustedMinimum(mood.minimum, strictness);
        });
        return minimums;
    }
};

} // namespace Fooyin::GenreTagger
