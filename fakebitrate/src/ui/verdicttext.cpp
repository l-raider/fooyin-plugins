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

#include "verdicttext.h"

#include "spectrogram/axes.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QPainter>
#include <QPixmap>

#include <array>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("FakeBitrate", text);
}

QString percent(double fraction)
{
    return QString::number(static_cast<int>(std::lround(fraction * 100.0)));
}

QString decibels(double db)
{
    return QString::number(db, 'f', 1);
}

QString ratio(double value)
{
    return QString::number(value, 'f', 1);
}

QString khz(double hz)
{
    return QString::number(hz / 1000.0, 'f', 1);
}

} // namespace

QString displayFileName(const Track& track)
{
    const QString name = QFileInfo{track.filepath()}.fileName();
    return name.isEmpty() ? track.filename() : name;
}

QString verdictText(LosslessVerdict verdict)
{
    switch(verdict) {
        case LosslessVerdict::Genuine:         return tr("Genuine");
        case LosslessVerdict::BandLimited:     return tr("Band-limited");
        case LosslessVerdict::Uncertain:       return tr("Uncertain");
        case LosslessVerdict::LikelyTranscode: return tr("Likely transcode");
        case LosslessVerdict::FakeBitrate:     return tr("Fake bitrate");
        case LosslessVerdict::ConsistentLossy: return tr("Consistent");
        case LosslessVerdict::Inconclusive:    return tr("Inconclusive");
        case LosslessVerdict::NotChecked:      return tr("Not checked");
    }
    std::unreachable();
}

QString hiresText(HiResVerdict verdict)
{
    switch(verdict) {
        case HiResVerdict::NotApplicable:      return {};
        case HiResVerdict::Genuine:            return tr("Hi-res");
        case HiResVerdict::Upsampled:          return tr("Upsampled");
        case HiResVerdict::PaddedBitDepth:     return tr("Padded bit depth");
        case HiResVerdict::UpsampledAndPadded: return tr("Upsampled + padded");
        case HiResVerdict::Limited:            return tr("Limited hi-res");
    }
    std::unreachable();
}

Severity verdictSeverity(LosslessVerdict verdict, HiResVerdict hires)
{
    const bool fakeHiRes = hires == HiResVerdict::Upsampled || hires == HiResVerdict::PaddedBitDepth
                        || hires == HiResVerdict::UpsampledAndPadded;
    switch(verdict) {
        case LosslessVerdict::LikelyTranscode:
        case LosslessVerdict::FakeBitrate:
            return Severity::Critical;
        case LosslessVerdict::Uncertain:
            return Severity::Warning;
        case LosslessVerdict::Inconclusive:
        case LosslessVerdict::NotChecked:
            // The hi-res check stands on its own when the lossless one could not judge.
            return fakeHiRes ? Severity::Serious : Severity::Neutral;
        case LosslessVerdict::Genuine:
        case LosslessVerdict::BandLimited:
        case LosslessVerdict::ConsistentLossy:
            break;
    }
    return fakeHiRes ? Severity::Serious : Severity::Good;
}

QColor severityColour(Severity severity)
{
    switch(severity) {
        case Severity::Good:     return QColor{0x3f, 0xae, 0x6a};
        case Severity::Warning:  return QColor{0xd9, 0xa3, 0x3a};
        case Severity::Serious:  return QColor{0xe0, 0x74, 0x2e};
        case Severity::Critical: return QColor{0xe0, 0x52, 0x4d};
        case Severity::Neutral:  return QColor{0x8a, 0x8d, 0x93};
    }
    std::unreachable();
}

QIcon severityIcon(Severity severity)
{
    static std::array<QIcon, 5> cache;
    QIcon& icon = cache[std::to_underlying(severity)];
    if(!icon.isNull()) {
        return icon;
    }

    static constexpr std::array<const char*, 5> Glyphs{"✔", "?", "↑", "✖", "–"};
    for(const int size : {16, 32}) {
        QPixmap pixmap{size, size};
        pixmap.fill(Qt::transparent);
        QPainter painter{&pixmap};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(severityColour(severity));
        painter.drawEllipse(QRectF{1.0, 1.0, size - 2.0, size - 2.0});
        QFont font = painter.font();
        font.setPixelSize(size * 11 / 16);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(QColor{0x11, 0x11, 0x11});
        painter.drawText(QRectF{0.0, 0.0, static_cast<qreal>(size), static_cast<qreal>(size)}, Qt::AlignCenter,
                         QString::fromUtf8(Glyphs[std::to_underlying(severity)]));
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

QString combinedVerdictText(const TrackResult& result)
{
    switch(result.status) {
        case TrackResult::Status::Skipped:
            return tr("Skipped");
        case TrackResult::Status::Error:
            return tr("Error");
        case TrackResult::Status::Cancelled:
            return tr("Cancelled");
        case TrackResult::Status::Analysed:
            break;
    }
    QString text          = verdictText(result.analysis.verdict);
    const auto hires      = result.analysis.hires;
    if(hires != HiResVerdict::NotApplicable && hires != HiResVerdict::Genuine) {
        text += u" · "_s + hiresText(hires);
    }
    return text;
}

QString reasonText(const Reason& reason)
{
    switch(reason.kind) {
        case ReasonKind::TooShort:
            return tr("Only %1 s of audio could be analysed (at least 10 s are needed).").arg(reason.a, 0, 'f', 1);
        case ReasonKind::TooQuiet:
            return tr("The track is too quiet to analyse.");
        case ReasonKind::LittleHfContent:
            return tr("There is little content above %1 kHz, so the source may simply be band-limited.").arg(khz(reason.a));
        case ReasonKind::FullBand:
            return tr("Content extends to %1 kHz (full band).").arg(khz(reason.a));
        case ReasonKind::NoWall:
            return tr("No lowpass wall: the steepest drop is %1 dB.").arg(decibels(reason.a));
        case ReasonKind::WallFound:
            return tr("The spectrum drops by %1 dB at %2.").arg(decibels(reason.b), formatFrequency(reason.a));
        case ReasonKind::GentleSlope:
            return tr("The drop is gradual (%1 dB per 500 Hz), which is typical of a mastering roll-off.")
                .arg(decibels(reason.a));
        case ReasonKind::DigitalSilenceAbove:
            return tr("Near-digital silence above the cutoff (%1 dB, threshold %2 dB).").arg(decibels(reason.a), decibels(reason.b));
        case ReasonKind::ContentAboveWall:
            return tr("The level above the cutoff (%1 dB) is higher than digital silence (%2 dB), unlike most lossy "
                      "encodes.")
                .arg(decibels(reason.a), decibels(reason.b));
        case ReasonKind::ConsistentSegments:
            return tr("The cutoff is present in %1% of %2 loud passages.").arg(percent(reason.a)).arg(reason.b);
        case ReasonKind::InconsistentSegments:
            return tr("The cutoff appears in only %1% of %2 loud passages.").arg(percent(reason.a)).arg(reason.b);
        case ReasonKind::MatchesEncoder:
            return tr("The cutoff matches the lowpass of %1.").arg(QString::fromStdString(reason.text));
        case ReasonKind::NoEncoderMatch:
            return tr("The cutoff does not match a known encoder lowpass.");
        case ReasonKind::NearNyquist:
            return tr("The cutoff is close to Nyquist, where mastering filters also cut off, so a codec frame grid "
                      "is required as well.");
        case ReasonKind::LossyCutoffExpected:
            return reason.a <= 0.0 ? tr("No lowpass; consistent with the declared bitrate.")
                                   : tr("The cutoff at %1 is consistent with the declared bitrate.").arg(formatFrequency(reason.a));
        case ReasonKind::LossyCutoffTooLow:
            return reason.c > 0.0
                     ? tr("The cutoff at %1 is far below the %2 expected for this bitrate; probably re-encoded from about "
                          "%3 kbps.")
                           .arg(formatFrequency(reason.a), formatFrequency(reason.b))
                           .arg(static_cast<int>(reason.c))
                     : tr("The cutoff at %1 is far below the %2 expected for this bitrate.")
                           .arg(formatFrequency(reason.a), formatFrequency(reason.b));
        case ReasonKind::Upsampled:
            return tr("Upsampled from %1 kHz: content ends at %2.")
                .arg(QString::number(reason.a / 1000.0, 'g', 4), formatFrequency(reason.b));
        case ReasonKind::PaddedBits:
            return tr("Only %1 of %2 bits are used (padded bit depth).").arg(reason.a).arg(reason.b);
        case ReasonKind::LimitedHiRes:
            return tr("Content ends at %1, although the sample rate allows up to %2. This is not proof of upsampling: "
                      "the recording may simply have little ultrasonic content.")
                .arg(formatFrequency(reason.a), formatFrequency(reason.b));
        case ReasonKind::PartialBits:
            return tr("%1 of %2 bits are used, for example because the master has a lower bit depth.")
                .arg(reason.a)
                .arg(reason.b);
        case ReasonKind::CodecGrid:
            return reason.b > 0.0
                     ? tr("%1 frame grid found: the audio still carries the encoder's zeroed coefficients (%2× the "
                          "normal level).")
                           .arg(QString::fromStdString(reason.text), ratio(reason.a))
                     : tr("Possible %1 frame grid (%2× the normal level of zeroed coefficients).")
                           .arg(QString::fromStdString(reason.text), ratio(reason.a));
        case ReasonKind::NoCodecGrid:
            return tr("No MP3, AAC or Vorbis frame grid (%1×; genuine audio reads about 1.3×).").arg(ratio(reason.a));
        case ReasonKind::ClassifierBitrate:
            return reason.c > 0.0
                     ? tr("lossprint estimates the audio at about %1 kbps, far below the declared %2 kbps; probably "
                          "re-encoded from a lower bitrate.")
                           .arg(std::lround(reason.a))
                           .arg(std::lround(reason.b))
                     : tr("lossprint estimates the audio at about %1 kbps, consistent with the declared %2 kbps.")
                           .arg(std::lround(reason.a))
                           .arg(std::lround(reason.b));
        case ReasonKind::NoCodecTraces:
            return tr("No MP3 or AAC traces below the %1 lowpass: a band-limited master, or a transcode whose traces "
                      "were lost.")
                .arg(formatFrequency(reason.a));
        case ReasonKind::BitrateContradictsCutoff:
            return tr("lossprint reads the audio at about %1 kbps, close to the declared %2 kbps: the low cutoff may "
                      "come from a band-limited master rather than a re-encode.")
                .arg(std::lround(reason.a))
                .arg(std::lround(reason.b));
        case ReasonKind::Classifier: {
            const QString probability = reason.a >= 0.9995 ? u">99.9%"_s
                                      : reason.a < 0.0005  ? u"<0.1%"_s
                                                           : QString::number(reason.a * 100.0, 'f', 1) + u'%';
            if(reason.c >= 2.0) {
                return tr("lossprint classifier: %1 transcode (%2 probability, about %3 kbps).")
                    .arg(QString::fromStdString(reason.text), probability)
                    .arg(std::lround(reason.b));
            }
            if(reason.c >= 1.0) {
                return tr("lossprint classifier suggests a %1 transcode (%2 probability).")
                    .arg(QString::fromStdString(reason.text), probability);
            }
            return tr("lossprint classifier finds no transcode (%1 probability).").arg(probability);
        }
        case ReasonKind::QuantizerSteps: {
            const QString shares = tr("%1% of frequency bands at the encoder's alignment, %2% elsewhere")
                                       .arg(std::lround(reason.a * 100.0))
                                       .arg(std::lround(reason.b * 100.0));
            return reason.c > 0.0
                     ? tr("%1 quantizer steps found: the coefficients still sit on the encoder's quantization levels "
                          "(%2).")
                           .arg(QString::fromStdString(reason.text), shares)
                     : tr("Possible %1 quantizer steps (%2).").arg(QString::fromStdString(reason.text), shares);
        }
    }
    std::unreachable();
}

QStringList reasonTexts(const AnalysisResult& analysis)
{
    QStringList texts;
    for(const auto& reason : analysis.reasons) {
        texts.append(reasonText(reason));
    }
    return texts;
}

QString verdictTooltip(const TrackResult& result)
{
    if(result.status == TrackResult::Status::Error || result.status == TrackResult::Status::Cancelled) {
        return u"<b>%1</b><br>%2"_s.arg(combinedVerdictText(result), result.error.toHtmlEscaped());
    }
    if(result.status == TrackResult::Status::Skipped) {
        return u"<b>%1</b><br>%2"_s.arg(tr("Skipped"), tr("Already tagged: %1").arg(result.storedTag.toHtmlEscaped()));
    }

    const auto& analysis = result.analysis;
    QString html         = u"<b>%1</b>"_s.arg(combinedVerdictText(result).toHtmlEscaped());
    if(analysis.confidence > 0) {
        html += u" &nbsp;<span style='color:gray'>%1</span>"_s.arg(tr("confidence %1%").arg(analysis.confidence));
    }
    const QStringList reasons = reasonTexts(analysis);
    if(!reasons.isEmpty()) {
        html += u"<ul style='margin-left:-20px'>"_s;
        for(const auto& reason : reasons) {
            html += u"<li>%1</li>"_s.arg(reason.toHtmlEscaped());
        }
        html += u"</ul>"_s;
    }
    return html;
}

QString cutoffLabel(const AnalysisResult& analysis)
{
    if(!analysis.cutoffHz) {
        return {};
    }
    QString label = tr("cutoff %1").arg(formatFrequency(*analysis.cutoffHz));
    if(analysis.wall) {
        label += u" · "_s + tr("−%1 dB wall").arg(static_cast<int>(std::lround(analysis.wall->contrastDb)));
    }
    if(!analysis.sourceEstimate.empty()) {
        label += u" · ≈"_s + QString::fromStdString(analysis.sourceEstimate);
    }
    return label;
}

QString formatTagValue(const QString& format, const TrackResult& result)
{
    const auto& analysis = result.analysis;
    const QString verdict = verdictText(analysis.verdict);
    // Inconclusive results never measured a cutoff; leave it blank as the table does.
    const bool judged = analysis.verdict != LosslessVerdict::Inconclusive
                     && analysis.verdict != LosslessVerdict::NotChecked;
    const QString cutoff = !judged            ? QString{}
                         : analysis.cutoffHz ? formatFrequency(*analysis.cutoffHz)
                                             : tr("full band");
    QString source        = QString::fromStdString(analysis.sourceEstimate);
    if(analysis.verdict == LosslessVerdict::FakeBitrate && analysis.estimatedKbps) {
        source = tr("%1 kbps").arg(*analysis.estimatedKbps);
    }
    const QString hires = hiresText(analysis.hires);

    QString summary = verdict;
    QStringList details;
    if(analysis.verdict == LosslessVerdict::LikelyTranscode || analysis.verdict == LosslessVerdict::FakeBitrate
       || analysis.verdict == LosslessVerdict::Uncertain) {
        if(analysis.cutoffHz) {
            details.append(cutoff);
        }
        if(!source.isEmpty()) {
            details.append(u"≈"_s + source);
        }
    }
    if(!details.isEmpty()) {
        summary += u" ("_s + details.join(u", "_s) + u')';
    }
    if(analysis.hires != HiResVerdict::NotApplicable && analysis.hires != HiResVerdict::Genuine) {
        summary += u"; "_s + hires;
        if(analysis.upsampledFrom) {
            summary += u' ' + tr("from %1 kHz").arg(QString::number(*analysis.upsampledFrom / 1000.0, 'g', 4));
        }
    }

    QString value = format;
    value.replace(u"%summary%"_s, summary);
    value.replace(u"%verdict%"_s, verdict);
    value.replace(u"%cutoff%"_s, cutoff);
    value.replace(u"%source%"_s, source);
    value.replace(u"%confidence%"_s, QString::number(analysis.confidence));
    value.replace(u"%hires%"_s, hires);
    return value.trimmed();
}

} // namespace Fooyin::FakeBitrate
