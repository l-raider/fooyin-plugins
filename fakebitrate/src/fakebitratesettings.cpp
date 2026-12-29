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

#include "fakebitratesettings.h"

#include "fakebitratedefs.h"

#include <core/coresettings.h>
#include <core/track.h>

#include <QSettings>
#include <QThread>

#include <algorithm>
#include <array>
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

namespace {

constexpr std::array ValidFftSizes{1024, 2048, 4096, 8192, 16384};

template <typename Enum>
Enum enumValue(const QSettings& settings, const char* key, Enum fallback, Enum last)
{
    const int raw = settings.value(QLatin1String{key}, std::to_underlying(fallback)).toInt();
    if(raw < 0 || raw > std::to_underlying(last)) {
        return fallback;
    }
    return static_cast<Enum>(raw);
}

QString nonEmptyString(const QSettings& settings, const char* key, const char* fallback)
{
    const QString value = settings.value(QLatin1String{key}).toString().trimmed();
    return value.isEmpty() ? QString::fromLatin1(fallback) : value;
}

} // namespace

FakeBitrateSettings::FakeBitrateSettings()
    : tagField{QString::fromLatin1(DefaultTagField)}
    , tagFormat{QString::fromLatin1(DefaultTagFormat)}
{ }

int FakeBitrateSettings::threadCount() const
{
    return concurrencyAuto ? std::max(1, QThread::idealThreadCount())
                           : std::clamp(concurrencyCount, 1, MaxConcurrency);
}

FakeBitrateSettings FakeBitrateSettings::load(const QSettings& settings)
{
    namespace K = SettingsKey;

    const FakeBitrateSettings defaults;
    FakeBitrateSettings result;

    result.mode        = enumValue(settings, K::AnalysisMode, defaults.mode, AnalysisMode::Sampled);
    result.sensitivity = enumValue(settings, K::Sensitivity, defaults.sensitivity, Sensitivity::Aggressive);
    result.checkLossy  = settings.value(QLatin1String{K::CheckLossy}, defaults.checkLossy).toBool();
    result.checkHiRes  = settings.value(QLatin1String{K::CheckHiRes}, defaults.checkHiRes).toBool();
    result.checkCodecGrid = settings.value(QLatin1String{K::CheckCodecGrid}, defaults.checkCodecGrid).toBool();
    result.useLossprint   = settings.value(QLatin1String{K::UseLossprint}, defaults.useLossprint).toBool();
    result.useLossprintLossy
        = settings.value(QLatin1String{K::UseLossprintLossy}, defaults.useLossprintLossy).toBool();
    result.concurrencyAuto
        = settings.value(QLatin1String{K::ConcurrencyAuto}, defaults.concurrencyAuto).toBool();
    result.concurrencyCount = std::clamp(
        settings.value(QLatin1String{K::ConcurrencyCount}, defaults.concurrencyCount).toInt(), 1, MaxConcurrency);
    result.tagField   = nonEmptyString(settings, K::TagField, DefaultTagField);
    if(!Track::isExtraTag(result.tagField)) {
        // Fooyin never writes built-in fields such as TITLE from extra tags.
        result.tagField = QString::fromLatin1(DefaultTagField);
    }
    result.tagFormat  = nonEmptyString(settings, K::TagFormat, DefaultTagFormat);
    result.skipTagged = settings.value(QLatin1String{K::SkipTagged}, defaults.skipTagged).toBool();

    const int fftSize = settings.value(QLatin1String{K::SpecFftSize}, defaults.specFftSize).toInt();
    result.specFftSize = std::ranges::contains(ValidFftSizes, fftSize) ? fftSize : defaults.specFftSize;
    result.specWindow  = enumValue(settings, K::SpecWindow, defaults.specWindow, SpectrogramWindow::BlackmanHarris);
    result.specPalette = enumValue(settings, K::SpecPalette, defaults.specPalette, PaletteKind::Mono);
    result.specChannel = enumValue(settings, K::SpecChannel, defaults.specChannel, SpectrogramChannel::Side);

    const int minDb = std::clamp(settings.value(QLatin1String{K::SpecMinDb}, defaults.specMinDb).toInt(), -200, -10);
    const int maxDb = std::clamp(settings.value(QLatin1String{K::SpecMaxDb}, defaults.specMaxDb).toInt(), minDb + 10, 20);
    result.specMinDb = minDb;
    result.specMaxDb = maxDb;
    result.specLogFrequency
        = settings.value(QLatin1String{K::SpecLogFrequency}, defaults.specLogFrequency).toBool();
    result.specEncoderLines
        = settings.value(QLatin1String{K::SpecEncoderLines}, defaults.specEncoderLines).toBool();

    return result;
}

void FakeBitrateSettings::save(QSettings& settings) const
{
    namespace K = SettingsKey;

    settings.setValue(QLatin1String{K::AnalysisMode}, std::to_underlying(mode));
    settings.setValue(QLatin1String{K::Sensitivity}, std::to_underlying(sensitivity));
    settings.setValue(QLatin1String{K::CheckLossy}, checkLossy);
    settings.setValue(QLatin1String{K::CheckHiRes}, checkHiRes);
    settings.setValue(QLatin1String{K::CheckCodecGrid}, checkCodecGrid);
    settings.setValue(QLatin1String{K::UseLossprint}, useLossprint);
    settings.setValue(QLatin1String{K::UseLossprintLossy}, useLossprintLossy);
    settings.setValue(QLatin1String{K::ConcurrencyAuto}, concurrencyAuto);
    settings.setValue(QLatin1String{K::ConcurrencyCount}, concurrencyCount);
    settings.setValue(QLatin1String{K::TagField}, tagField);
    settings.setValue(QLatin1String{K::TagFormat}, tagFormat);
    settings.setValue(QLatin1String{K::SkipTagged}, skipTagged);
    settings.setValue(QLatin1String{K::SpecFftSize}, specFftSize);
    settings.setValue(QLatin1String{K::SpecWindow}, std::to_underlying(specWindow));
    settings.setValue(QLatin1String{K::SpecPalette}, std::to_underlying(specPalette));
    settings.setValue(QLatin1String{K::SpecChannel}, std::to_underlying(specChannel));
    settings.setValue(QLatin1String{K::SpecMinDb}, specMinDb);
    settings.setValue(QLatin1String{K::SpecMaxDb}, specMaxDb);
    settings.setValue(QLatin1String{K::SpecLogFrequency}, specLogFrequency);
    settings.setValue(QLatin1String{K::SpecEncoderLines}, specEncoderLines);
}

FakeBitrateSettings FakeBitrateSettings::load()
{
    const FySettings settings;
    return load(settings);
}

void FakeBitrateSettings::save() const
{
    FySettings settings;
    save(settings);
}

} // namespace Fooyin::FakeBitrate
