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

#pragma once

#include "spectrogram/spectrogramrenderer.h"

#include <QImage>
#include <QPointF>
#include <QTimer>
#include <QWidget>

#include <memory>
#include <optional>

namespace Fooyin::FakeBitrate {

/*!
 * Spek-style spectrogram display.
 *
 * Layout: header (title + description), frequency ruler (left), time ruler
 * (bottom), dB legend (right) and an optional averaged-spectrum strip.
 * Overlays (cutoff line, encoder reference lines, cursor readout) are painted
 * on top and never baked into the cached plot image.
 *
 * Mouse: wheel zooms time around the cursor, Ctrl+wheel zooms frequency,
 * dragging pans, double-click resets.
 */
class SpectrogramWidget : public QWidget
{
    Q_OBJECT

public:
    explicit SpectrogramWidget(QWidget* parent = nullptr);

    void setData(std::shared_ptr<const SpectrogramData> data);
    [[nodiscard]] const SpectrogramData* data() const;
    //! Call after columns were added to the data; repaints are coalesced.
    void notifyDataChanged();

    void setHeader(const QString& title, const QString& description);
    //! Shown centred when there is no data (e.g. "Select a track").
    void setMessage(const QString& message);
    void setCutoff(std::optional<double> hz, const QString& label);
    void setEncoderLinesVisible(bool visible);
    void setAverageStripVisible(bool visible);

    void setRenderOptions(const RenderOptions& options);
    [[nodiscard]] RenderOptions renderOptions() const;
    void setLevelRange(double minDb, double maxDb);
    void setPalette(PaletteKind palette);
    void setLogFrequency(bool logarithmic);

    //! Visible time/frequency range (zoom).
    void setViewRange(const ViewRange& range);
    [[nodiscard]] ViewRange viewRange() const;
    void resetView();

    //! Plot rectangle in widget coordinates.
    [[nodiscard]] QRectF plotRect() const;
    //! Time and frequency under a widget position, if inside the plot.
    [[nodiscard]] std::optional<QPointF> valueAt(const QPointF& position) const;

    //! Renders the whole widget (same code path as painting) for PNG export.
    [[nodiscard]] QImage renderImage(const QSize& size, qreal devicePixelRatio = 1.0) const;

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

signals:
    void viewRangeChanged(const Fooyin::FakeBitrate::ViewRange& range);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    [[nodiscard]] QRectF plotRectFor(const QRectF& bounds) const;
    void paintContents(QPainter& painter, const QRectF& bounds, qreal dpr, bool interactive) const;
    void paintAxes(QPainter& painter, const QRectF& plot) const;
    void paintLegend(QPainter& painter, const QRectF& plot) const;
    void paintAverageStrip(QPainter& painter, const QRectF& plot) const;
    void paintOverlays(QPainter& painter, const QRectF& plot) const;
    void paintReadout(QPainter& painter, const QRectF& plot) const;
    [[nodiscard]] const QImage& plotImage(const QSize& pixels) const;
    void invalidatePlot();
    [[nodiscard]] double yForHz(const QRectF& plot, double hz) const;
    [[nodiscard]] ViewRange clampRange(ViewRange range) const;

    std::shared_ptr<const SpectrogramData> m_data;
    RenderOptions m_options;
    QString m_title;
    QString m_description;
    QString m_message;
    std::optional<double> m_cutoffHz;
    QString m_cutoffLabel;
    bool m_encoderLines{false};
    bool m_averageStrip{true};

    mutable QImage m_plotCache;
    mutable bool m_plotDirty{true};
    mutable std::vector<float> m_averageCache;
    mutable int m_averageColumns{-1};
    QTimer m_repaintTimer;

    std::optional<QPointF> m_cursor;
    std::optional<QPointF> m_dragStart;
    ViewRange m_dragRange;
};

} // namespace Fooyin::FakeBitrate
