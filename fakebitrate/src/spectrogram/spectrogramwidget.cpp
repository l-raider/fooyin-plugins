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

#include "spectrogramwidget.h"

#include "analysis/encodertable.h"
#include "spectrogram/axes.h"
#include "spectrogram/palette.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <ranges>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {

namespace {

// Layout (logical pixels), after Spek.
constexpr qreal LeftPad       = 64.0;
constexpr qreal HeaderHeight  = 46.0;
constexpr qreal TopPadNoHead  = 10.0;
constexpr qreal BottomPad     = 30.0;
constexpr qreal LegendGap     = 10.0;
constexpr qreal LegendWidth   = 10.0;
constexpr qreal LegendLabels  = 54.0;
constexpr qreal StripGap      = 8.0;
constexpr qreal StripWidth    = 120.0;
constexpr qreal TickLength    = 4.0;
constexpr qreal MinTickSpacing = 34.0;

constexpr double StripMinDb = -140.0;
constexpr double StripMaxDb = 0.0;
constexpr double ZoomStep   = 1.25;
constexpr double MinSpanHz  = 500.0;
constexpr double MinSpanSec = 0.25;
constexpr int RepaintDelayMs = 80;

const QColor Background{0x10, 0x11, 0x14};
const QColor TextColour{0xd6, 0xd6, 0xd6};
const QColor MutedText{0x9a, 0x9d, 0xa3};
const QColor FrameColour{0x5a, 0x5d, 0x63};
const QColor Accent{0x22, 0xd3, 0xee};

//! Short reference lines shown with "Encoder lines".
constexpr std::array ReferenceLabels{
    std::pair{std::string_view{"MP3 128k"}, "MP3 128k"},   std::pair{std::string_view{"MP3 192k"}, "MP3 192k"},
    std::pair{std::string_view{"MP3 256k"}, "MP3 256k"},   std::pair{std::string_view{"MP3 320k"}, "MP3 320k"},
    std::pair{std::string_view{"AAC 128k (FFmpeg)"}, "AAC 128k"}, std::pair{std::string_view{"Vorbis q4"}, "Vorbis q4"},
    std::pair{std::string_view{"Opus"}, "Opus"},
};

std::optional<int> edgeForLabel(std::string_view label)
{
    const auto it = std::ranges::find(EncoderProfiles, label, &EncoderProfile::label);
    return it != EncoderProfiles.end() ? std::optional{it->edgeHz} : std::nullopt;
}

} // namespace

SpectrogramWidget::SpectrogramWidget(QWidget* parent)
    : QWidget{parent}
{
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::StrongFocus);
    m_repaintTimer.setSingleShot(true);
    m_repaintTimer.setInterval(RepaintDelayMs);
    QObject::connect(&m_repaintTimer, &QTimer::timeout, this, qOverload<>(&QWidget::update));
}

void SpectrogramWidget::setData(std::shared_ptr<const SpectrogramData> data)
{
    m_data = std::move(data);
    m_averageColumns = -1;
    resetView();
}

const SpectrogramData* SpectrogramWidget::data() const
{
    return m_data.get();
}

void SpectrogramWidget::notifyDataChanged()
{
    m_plotDirty = true;
    if(!m_repaintTimer.isActive()) {
        m_repaintTimer.start();
    }
}

void SpectrogramWidget::setHeader(const QString& title, const QString& description)
{
    m_title       = title;
    m_description = description;
    update();
}

void SpectrogramWidget::setMessage(const QString& message)
{
    m_message = message;
    update();
}

void SpectrogramWidget::setCutoff(std::optional<double> hz, const QString& label)
{
    m_cutoffHz    = hz;
    m_cutoffLabel = label;
    update();
}

void SpectrogramWidget::setEncoderLinesVisible(bool visible)
{
    m_encoderLines = visible;
    update();
}

void SpectrogramWidget::setAverageStripVisible(bool visible)
{
    m_averageStrip = visible;
    invalidatePlot();
}

void SpectrogramWidget::setRenderOptions(const RenderOptions& options)
{
    m_options       = options;
    m_options.range = clampRange(options.range);
    invalidatePlot();
}

RenderOptions SpectrogramWidget::renderOptions() const
{
    return m_options;
}

void SpectrogramWidget::setLevelRange(double minDb, double maxDb)
{
    m_options.minDb = minDb;
    m_options.maxDb = std::max(maxDb, minDb + 1.0);
    invalidatePlot();
}

void SpectrogramWidget::setPalette(PaletteKind palette)
{
    m_options.palette = palette;
    invalidatePlot();
}

void SpectrogramWidget::setLogFrequency(bool logarithmic)
{
    m_options.logFrequency = logarithmic;
    invalidatePlot();
}

void SpectrogramWidget::setViewRange(const ViewRange& range)
{
    const ViewRange clamped = clampRange(range);
    if(clamped == m_options.range) {
        return;
    }
    m_options.range = clamped;
    invalidatePlot();
    emit viewRangeChanged(m_options.range);
}

ViewRange SpectrogramWidget::viewRange() const
{
    return m_options.range;
}

void SpectrogramWidget::resetView()
{
    m_options.range = m_data && m_data->isValid() ? fullRange(*m_data) : ViewRange{};
    invalidatePlot();
    emit viewRangeChanged(m_options.range);
}

ViewRange SpectrogramWidget::clampRange(ViewRange range) const
{
    if(!m_data || !m_data->isValid()) {
        return range;
    }
    const ViewRange full   = fullRange(*m_data);
    const double minSpan   = std::min(full.endSeconds, std::max(MinSpanSec, 4.0 * full.endSeconds / m_data->columns()));
    const double span      = std::clamp(range.endSeconds - range.startSeconds, minSpan, full.endSeconds);
    range.startSeconds     = std::clamp(range.startSeconds, 0.0, full.endSeconds - span);
    range.endSeconds       = range.startSeconds + span;
    const double hzSpan    = std::clamp(range.hiHz - range.loHz, std::min(MinSpanHz, full.hiHz), full.hiHz);
    range.loHz             = std::clamp(range.loHz, 0.0, full.hiHz - hzSpan);
    range.hiHz             = range.loHz + hzSpan;
    return range;
}

void SpectrogramWidget::invalidatePlot()
{
    m_plotDirty = true;
    update();
}

QRectF SpectrogramWidget::plotRectFor(const QRectF& bounds) const
{
    const qreal top   = m_title.isEmpty() ? TopPadNoHead : HeaderHeight;
    const qreal right = LegendGap + LegendWidth + LegendLabels + (m_averageStrip ? StripGap + StripWidth : 0.0);
    return bounds.adjusted(LeftPad, top, -right, -BottomPad);
}

QRectF SpectrogramWidget::plotRect() const
{
    return plotRectFor(QRectF{rect()});
}

double SpectrogramWidget::yForHz(const QRectF& plot, double hz) const
{
    const FrequencyScale scale{m_options.range.loHz, m_options.range.hiHz, m_options.logFrequency};
    return plot.bottom() - scale.toPosition(hz) * plot.height();
}

std::optional<QPointF> SpectrogramWidget::valueAt(const QPointF& position) const
{
    const QRectF plot = plotRect();
    if(!m_data || !m_data->isValid() || !plot.contains(position)) {
        return {};
    }
    const FrequencyScale scale{m_options.range.loHz, m_options.range.hiHz, m_options.logFrequency};
    const double t  = std::lerp(m_options.range.startSeconds, m_options.range.endSeconds,
                                (position.x() - plot.left()) / plot.width());
    const double hz = scale.toHz((plot.bottom() - position.y()) / plot.height());
    return QPointF{t, hz};
}

const QImage& SpectrogramWidget::plotImage(const QSize& pixels) const
{
    if(m_plotDirty || m_plotCache.size() != pixels) {
        m_plotCache = m_data ? renderSpectrogram(*m_data, m_options, pixels) : QImage{};
        m_plotDirty = false;
    }
    return m_plotCache;
}

QImage SpectrogramWidget::renderImage(const QSize& size, qreal devicePixelRatio) const
{
    QImage image{size * devicePixelRatio, QImage::Format_ARGB32_Premultiplied};
    image.setDevicePixelRatio(devicePixelRatio);
    QPainter painter{&image};
    paintContents(painter, QRectF{QPointF{0, 0}, QSizeF{size}}, devicePixelRatio, false);
    return image;
}

void SpectrogramWidget::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter{this};
    paintContents(painter, QRectF{rect()}, devicePixelRatioF(), true);
}

void SpectrogramWidget::paintContents(QPainter& painter, const QRectF& bounds, qreal dpr, bool interactive) const
{
    painter.fillRect(bounds, Background);
    const QRectF plot = plotRectFor(bounds);

    // ---- Header ----
    if(!m_title.isEmpty()) {
        QFont titleFont = painter.font();
        titleFont.setBold(true);
        painter.setFont(titleFont);
        painter.setPen(TextColour);
        const QRectF titleRect{plot.left(), bounds.top() + 6.0, bounds.width() - plot.left() - 8.0, 18.0};
        painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                         painter.fontMetrics().elidedText(m_title, Qt::ElideMiddle, static_cast<int>(titleRect.width())));
        titleFont.setBold(false);
        painter.setFont(titleFont);
        painter.setPen(MutedText);
        painter.drawText(QRectF{plot.left(), bounds.top() + 24.0, titleRect.width(), 16.0},
                         Qt::AlignLeft | Qt::AlignVCenter, m_description);
    }

    if(plot.width() < 10.0 || plot.height() < 10.0) {
        return;
    }

    // ---- Plot ----
    const bool hasData = m_data && m_data->isValid();
    if(hasData) {
        const QSize pixels{static_cast<int>(std::lround(plot.width() * dpr)), static_cast<int>(std::lround(plot.height() * dpr))};
        QImage image = interactive ? plotImage(pixels) : renderSpectrogram(*m_data, m_options, pixels);
        image.setDevicePixelRatio(dpr);
        painter.drawImage(plot.topLeft(), image);
    }
    else {
        painter.fillRect(plot, Qt::black);
    }
    if(!m_message.isEmpty() && (!hasData || m_data->readyColumns() == 0)) {
        painter.setPen(MutedText);
        painter.drawText(plot, Qt::AlignCenter | Qt::TextWordWrap, m_message);
    }

    painter.setPen(FrameColour);
    painter.drawRect(plot);

    if(!hasData) {
        return;
    }

    paintAxes(painter, plot);
    paintLegend(painter, plot);
    if(m_averageStrip) {
        paintAverageStrip(painter, plot);
    }
    paintOverlays(painter, plot);
    if(interactive) {
        paintReadout(painter, plot);
    }
}

void SpectrogramWidget::paintAxes(QPainter& painter, const QRectF& plot) const
{
    QFont small = painter.font();
    small.setPointSizeF(std::max(7.0, small.pointSizeF() - 1.0));
    painter.setFont(small);
    painter.setPen(TextColour);

    const FrequencyScale scale{m_options.range.loHz, m_options.range.hiHz, m_options.logFrequency};
    for(const auto& tick : frequencyTicks(scale, plot.height(), MinTickSpacing * 0.7)) {
        const double y = yForHz(plot, tick.value);
        painter.drawLine(QPointF{plot.left() - TickLength, y}, QPointF{plot.left(), y});
        painter.drawText(QRectF{0.0, y - 8.0, plot.left() - TickLength - 3.0, 16.0}, Qt::AlignRight | Qt::AlignVCenter,
                         tick.label);
    }

    const auto& range = m_options.range;
    for(const auto& tick : timeTicks(range.startSeconds, range.endSeconds, plot.width(), MinTickSpacing * 2.0)) {
        const double x = plot.left() + (tick.value - range.startSeconds) / (range.endSeconds - range.startSeconds) * plot.width();
        painter.drawLine(QPointF{x, plot.bottom()}, QPointF{x, plot.bottom() + TickLength});
        painter.drawText(QRectF{x - 40.0, plot.bottom() + TickLength + 1.0, 80.0, 16.0}, Qt::AlignHCenter | Qt::AlignTop,
                         tick.label);
    }
}

void SpectrogramWidget::paintLegend(QPainter& painter, const QRectF& plot) const
{
    const QRectF bar{plot.right() + LegendGap, plot.top(), LegendWidth, plot.height()};
    const PaletteLut lut = paletteLut(m_options.palette);
    const int rows       = std::max(1, static_cast<int>(bar.height()));
    for(int row{0}; row < rows; ++row) {
        const double level = 1.0 - static_cast<double>(row) / std::max(1, rows - 1);
        painter.setPen(QColor::fromRgb(lut[static_cast<std::size_t>(std::lround(level * (PaletteSize - 1)))]));
        painter.drawLine(QPointF{bar.left(), bar.top() + row}, QPointF{bar.right(), bar.top() + row});
    }
    painter.setPen(FrameColour);
    painter.drawRect(bar);

    painter.setPen(TextColour);
    for(const auto& tick : decibelTicks(m_options.minDb, m_options.maxDb, plot.height(), MinTickSpacing)) {
        const double y = plot.bottom() - (tick.value - m_options.minDb) / (m_options.maxDb - m_options.minDb) * plot.height();
        painter.drawLine(QPointF{bar.right(), y}, QPointF{bar.right() + TickLength, y});
        painter.drawText(QRectF{bar.right() + TickLength + 2.0, y - 8.0, LegendLabels - TickLength, 16.0},
                         Qt::AlignLeft | Qt::AlignVCenter, tick.label);
    }
}

void SpectrogramWidget::paintAverageStrip(QPainter& painter, const QRectF& plot) const
{
    const QRectF strip{plot.right() + LegendGap + LegendWidth + LegendLabels + StripGap, plot.top(), StripWidth,
                       plot.height()};
    painter.fillRect(strip, QColor{0x0b, 0x0c, 0x0e});

    if(m_averageColumns != m_data->readyColumns()) {
        m_averageCache   = m_data->averageSpectrumDb();
        m_averageColumns = m_data->readyColumns();
    }

    const auto xForDb = [&](double db) {
        return strip.left() + (std::clamp(db, StripMinDb, StripMaxDb) - StripMinDb) / (StripMaxDb - StripMinDb) * strip.width();
    };

    painter.setPen(QColor{0x2a, 0x2c, 0x31});
    for(const double db : {-120.0, -80.0, -40.0}) {
        painter.drawLine(QPointF{xForDb(db), strip.top()}, QPointF{xForDb(db), strip.bottom()});
    }

    const FrequencyScale scale{m_options.range.loHz, m_options.range.hiHz, m_options.logFrequency};
    QPainterPath path;
    const int rows = static_cast<int>(strip.height());
    for(int row{0}; row <= rows; ++row) {
        const double hz  = scale.toHz(1.0 - static_cast<double>(row) / std::max(1, rows));
        const auto bin   = std::clamp(static_cast<int>(std::lround(hz / m_data->binHz())), 0, m_data->bins() - 1);
        const QPointF pt{xForDb(m_averageCache[static_cast<std::size_t>(bin)]), strip.top() + row};
        row == 0 ? path.moveTo(pt) : path.lineTo(pt);
    }
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen{Accent, 1.2});
    painter.drawPath(path);
    painter.setRenderHint(QPainter::Antialiasing, false);

    painter.setPen(FrameColour);
    painter.drawRect(strip);
    painter.setPen(MutedText);
    painter.drawText(QRectF{strip.left(), plot.bottom() + TickLength + 1.0, strip.width(), 16.0},
                     Qt::AlignHCenter | Qt::AlignTop, tr("avg dB"));
}

void SpectrogramWidget::paintOverlays(QPainter& painter, const QRectF& plot) const
{
    const auto inRange = [&](double hz) { return hz > m_options.range.loHz && hz < m_options.range.hiHz; };
    painter.save();
    painter.setClipRect(plot);

    if(m_encoderLines) {
        // Lines sorted by frequency; each label goes into the right-most slot
        // that does not overlap a label already placed.
        std::vector<std::pair<int, QString>> lines;
        for(const auto& [profileLabel, shortLabel] : ReferenceLabels) {
            if(const auto edge = edgeForLabel(profileLabel); edge && inRange(*edge)) {
                lines.emplace_back(*edge, QString::fromLatin1(shortLabel));
            }
        }
        std::ranges::sort(lines, std::greater{}, &std::pair<int, QString>::first);

        std::vector<QRectF> placed;
        const qreal labelHeight = 13.0;
        for(const auto& [edge, text] : lines) {
            const double y = yForHz(plot, edge);
            painter.setPen(QPen{QColor{255, 255, 255, 110}, 1.0, Qt::DotLine});
            painter.drawLine(QPointF{plot.left(), y}, QPointF{plot.right(), y});

            const qreal width = painter.fontMetrics().horizontalAdvance(text) + 8.0;
            QRectF box{plot.right() - 4.0 - width, y - labelHeight - 1.0, width, labelHeight};
            while(std::ranges::any_of(placed, [&](const QRectF& other) { return other.intersects(box.adjusted(-2, 0, 2, 0)); })
                  && box.left() > plot.left() + width) {
                box.moveRight(std::ranges::min(placed | std::views::filter([&](const QRectF& other) {
                                                   return other.intersects(box.adjusted(-2, 0, 2, 0));
                                               }) | std::views::transform(&QRectF::left))
                              - 6.0);
            }
            placed.push_back(box);
            painter.fillRect(box, QColor{0, 0, 0, 170});
            painter.setPen(QColor{255, 255, 255, 210});
            painter.drawText(box, Qt::AlignCenter, text);
        }
    }

    if(m_cutoffHz && inRange(*m_cutoffHz)) {
        const double y = yForHz(plot, *m_cutoffHz);
        painter.setPen(QPen{Accent, 2.0, Qt::DashLine});
        painter.drawLine(QPointF{plot.left(), y}, QPointF{plot.right(), y});
        if(!m_cutoffLabel.isEmpty()) {
            QFont bold = painter.font();
            bold.setBold(true);
            painter.setFont(bold);
            const qreal width = painter.fontMetrics().horizontalAdvance(m_cutoffLabel) + 12.0;
            const QRectF box{plot.left() + 6.0, std::max(plot.top() + 2.0, y - 20.0), width, 17.0};
            painter.fillRect(box, QColor{0, 0, 0, 190});
            painter.setPen(Accent);
            painter.drawText(box, Qt::AlignCenter, m_cutoffLabel);
        }
    }
    painter.restore();
}

void SpectrogramWidget::paintReadout(QPainter& painter, const QRectF& plot) const
{
    if(!m_cursor) {
        return;
    }
    const auto value = valueAt(*m_cursor);
    if(!value) {
        return;
    }

    const double t      = value->x();
    const double hz     = value->y();
    const int column    = static_cast<int>(t / m_data->durationSeconds() * m_data->columns());
    const int bin       = static_cast<int>(std::lround(hz / m_data->binHz()));
    const bool ready    = column < m_data->readyColumns();
    const QString level = ready ? u"%1 dB"_s.arg(m_data->dbAt(column, bin), 0, 'f', 1) : QString{u"–"_s};
    const QString text  = u"%1   %2   %3"_s.arg(formatTime(t), formatFrequency(hz), level);

    const qreal width = painter.fontMetrics().horizontalAdvance(text) + 14.0;
    QRectF box{m_cursor->x() + 14.0, m_cursor->y() - 24.0, width, 20.0};
    if(box.right() > plot.right()) {
        box.moveRight(m_cursor->x() - 14.0);
    }
    if(box.top() < plot.top()) {
        box.moveTop(m_cursor->y() + 12.0);
    }

    painter.setPen(QPen{QColor{255, 255, 255, 70}, 1.0});
    painter.drawLine(QPointF{plot.left(), m_cursor->y()}, QPointF{plot.right(), m_cursor->y()});
    painter.drawLine(QPointF{m_cursor->x(), plot.top()}, QPointF{m_cursor->x(), plot.bottom()});
    painter.fillRect(box, QColor{0, 0, 0, 205});
    painter.setPen(QColor{0x80, 0x80, 0x80});
    painter.drawRect(box);
    painter.setPen(Qt::white);
    painter.drawText(box, Qt::AlignCenter, text);
}

void SpectrogramWidget::resizeEvent(QResizeEvent* event)
{
    m_plotDirty = true;
    QWidget::resizeEvent(event);
}

void SpectrogramWidget::mouseMoveEvent(QMouseEvent* event)
{
    m_cursor = event->position();
    if(m_dragStart && m_data && m_data->isValid()) {
        const QRectF plot  = plotRect();
        const QPointF diff = event->position() - *m_dragStart;
        ViewRange range    = m_dragRange;
        const double dt    = -diff.x() / plot.width() * (range.endSeconds - range.startSeconds);
        const double dHz   = diff.y() / plot.height() * (range.hiHz - range.loHz);
        range.startSeconds += dt;
        range.endSeconds += dt;
        range.loHz += dHz;
        range.hiHz += dHz;
        setViewRange(range);
    }
    update();
}

void SpectrogramWidget::mousePressEvent(QMouseEvent* event)
{
    if(event->button() == Qt::LeftButton && plotRect().contains(event->position())) {
        m_dragStart = event->position();
        m_dragRange = m_options.range;
        setCursor(Qt::ClosedHandCursor);
    }
    QWidget::mousePressEvent(event);
}

void SpectrogramWidget::mouseReleaseEvent(QMouseEvent* event)
{
    m_dragStart.reset();
    unsetCursor();
    QWidget::mouseReleaseEvent(event);
}

void SpectrogramWidget::mouseDoubleClickEvent(QMouseEvent* event)
{
    resetView();
    QWidget::mouseDoubleClickEvent(event);
}

void SpectrogramWidget::wheelEvent(QWheelEvent* event)
{
    const auto value = valueAt(event->position());
    if(!value || event->angleDelta().y() == 0) {
        QWidget::wheelEvent(event);
        return;
    }

    const double factor = event->angleDelta().y() > 0 ? 1.0 / ZoomStep : ZoomStep;
    ViewRange range     = m_options.range;
    if(event->modifiers().testFlag(Qt::ControlModifier)) {
        const double hz = value->y();
        range.loHz      = hz - (hz - range.loHz) * factor;
        range.hiHz      = hz + (range.hiHz - hz) * factor;
    }
    else {
        const double t     = value->x();
        range.startSeconds = t - (t - range.startSeconds) * factor;
        range.endSeconds   = t + (range.endSeconds - t) * factor;
    }
    setViewRange(range);
    event->accept();
}

void SpectrogramWidget::leaveEvent(QEvent* event)
{
    m_cursor.reset();
    update();
    QWidget::leaveEvent(event);
}

QSize SpectrogramWidget::sizeHint() const
{
    return {900, 420};
}

QSize SpectrogramWidget::minimumSizeHint() const
{
    return {420, 200};
}

} // namespace Fooyin::FakeBitrate

#include "moc_spectrogramwidget.cpp"
