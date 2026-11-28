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

#include "signalgen.h"
#include "spectrogram/spectrogramcontroller.h"
#include "spectrogram/spectrogramgenerator.h"
#include "spectrogram/spectrogramviewer.h"
#include "spectrogram/spectrogramwidget.h"
#include "testdecoder.h"

#include <gtest/gtest.h>

#include <QComboBox>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace Fooyin::FakeBitrate {
namespace {

using namespace TestSupport;

constexpr int Rate = 44100;

std::shared_ptr<SpectrogramData> loudBelow(double cutoffHz, int columns = 40)
{
    auto data = std::make_shared<SpectrogramData>(Rate, 512, columns, 20.0);
    std::vector<uint8_t> packed(static_cast<std::size_t>(columns * data->bins()));
    for(int c{0}; c < columns; ++c) {
        for(int b{0}; b < data->bins(); ++b) {
            packed[static_cast<std::size_t>(c * data->bins() + b)]
                = SpectrogramData::quantise(b * data->binHz() < cutoffHz ? -20.0 : -170.0);
        }
    }
    data->setColumns(0, packed);
    return data;
}

class WidgetTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_widget.resize(900, 420);
        m_widget.setData(loudBelow(16000.0));
        m_widget.setHeader(u"Track.flac"_s, u"FLAC 16/44.1"_s);
        m_widget.show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(&m_widget));
    }

    SpectrogramWidget m_widget;
};

TEST_F(WidgetTest, DefaultsToFullRange)
{
    const ViewRange range = m_widget.viewRange();
    EXPECT_DOUBLE_EQ(range.startSeconds, 0.0);
    EXPECT_DOUBLE_EQ(range.endSeconds, 20.0);
    EXPECT_DOUBLE_EQ(range.hiHz, Rate / 2.0);
    EXPECT_NE(m_widget.data(), nullptr);
    EXPECT_GT(m_widget.sizeHint().width(), m_widget.minimumSizeHint().width());
}

TEST_F(WidgetTest, ValueAtMapsPlotCoordinates)
{
    const QRectF plot = m_widget.plotRect();
    const auto topLeft = m_widget.valueAt(plot.topLeft() + QPointF{0.5, 0.5});
    ASSERT_TRUE(topLeft.has_value());
    EXPECT_NEAR(topLeft->x(), 0.0, 0.1);
    EXPECT_NEAR(topLeft->y(), Rate / 2.0, 100.0);
    const auto centre = m_widget.valueAt(plot.center());
    ASSERT_TRUE(centre.has_value());
    EXPECT_NEAR(centre->x(), 10.0, 0.1);
    EXPECT_FALSE(m_widget.valueAt(QPointF{1.0, 1.0}).has_value());
}

TEST_F(WidgetTest, RenderedImageShowsWallAndCutoffOverlay)
{
    m_widget.setCutoff(16000.0, u"cutoff 16.00 kHz"_s);
    m_widget.setEncoderLinesVisible(true);
    m_widget.setPalette(PaletteKind::Mono);
    const QImage image = m_widget.renderImage(m_widget.size());
    ASSERT_EQ(image.size(), m_widget.size());

    const QRectF plot = m_widget.plotRect();
    const int x       = static_cast<int>(plot.left() + plot.width() * 0.6);
    const auto yFor   = [&](double hz) { return static_cast<int>(plot.bottom() - hz / (Rate / 2.0) * plot.height()); };
    // Above the wall: black; below: grey (-20 dB in -120..0 → 83 %).
    EXPECT_EQ(qRed(image.pixel(x, yFor(20000.0))), 0);
    EXPECT_GT(qRed(image.pixel(x, yFor(8000.0))), 150);
    // Cutoff overlay line is drawn in the accent colour.
    bool foundAccent{false};
    for(int dy{-2}; dy <= 2 && !foundAccent; ++dy) {
        const QColor c = image.pixelColor(x, yFor(16000.0) + dy);
        foundAccent    = c.blue() > 180 && c.green() > 150 && c.red() < 100;
    }
    EXPECT_TRUE(foundAccent);

    // HiDPI export doubles the pixel size.
    EXPECT_EQ(m_widget.renderImage(QSize{400, 300}, 2.0).size(), QSize(800, 600));
}

TEST_F(WidgetTest, WheelZoomsAroundCursorAndDoubleClickResets)
{
    QSignalSpy changed{&m_widget, &SpectrogramWidget::viewRangeChanged};
    const QPointF centre = m_widget.plotRect().center();
    QWheelEvent zoomIn{centre, m_widget.mapToGlobal(centre), {}, QPoint{0, 120}, Qt::NoButton, Qt::NoModifier,
                       Qt::NoScrollPhase, false};
    QApplication::sendEvent(&m_widget, &zoomIn);
    ViewRange range = m_widget.viewRange();
    EXPECT_LT(range.endSeconds - range.startSeconds, 20.0);
    EXPECT_NEAR((range.startSeconds + range.endSeconds) / 2.0, 10.0, 0.5);
    EXPECT_EQ(changed.count(), 1);

    QWheelEvent zoomFreq{centre, m_widget.mapToGlobal(centre), {}, QPoint{0, 120}, Qt::NoButton, Qt::ControlModifier,
                         Qt::NoScrollPhase, false};
    QApplication::sendEvent(&m_widget, &zoomFreq);
    EXPECT_LT(m_widget.viewRange().hiHz - m_widget.viewRange().loHz, Rate / 2.0);

    QTest::mouseDClick(&m_widget, Qt::LeftButton, {}, centre.toPoint());
    range = m_widget.viewRange();
    EXPECT_DOUBLE_EQ(range.endSeconds - range.startSeconds, 20.0);
}

TEST_F(WidgetTest, DragPansWhenZoomed)
{
    m_widget.setViewRange({.startSeconds = 5.0, .endSeconds = 10.0, .loHz = 0.0, .hiHz = Rate / 2.0});
    const QPoint centre = m_widget.plotRect().center().toPoint();
    QTest::mousePress(&m_widget, Qt::LeftButton, {}, centre);
    QMouseEvent move{QEvent::MouseMove, QPointF{centre} + QPointF{-100.0, 0.0},
                     m_widget.mapToGlobal(QPointF{centre} + QPointF{-100.0, 0.0}), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier};
    QApplication::sendEvent(&m_widget, &move);
    QTest::mouseRelease(&m_widget, Qt::LeftButton, {}, centre + QPoint{-100, 0});
    EXPECT_GT(m_widget.viewRange().startSeconds, 5.0);
}

TEST_F(WidgetTest, ZoomIsClamped)
{
    m_widget.setViewRange({.startSeconds = -50.0, .endSeconds = 500.0, .loHz = -10.0, .hiHz = 99999.0});
    const ViewRange range = m_widget.viewRange();
    EXPECT_DOUBLE_EQ(range.startSeconds, 0.0);
    EXPECT_DOUBLE_EQ(range.endSeconds, 20.0);
    EXPECT_DOUBLE_EQ(range.loHz, 0.0);

    m_widget.setViewRange({.startSeconds = 3.0, .endSeconds = 3.0001, .loHz = 100.0, .hiHz = 101.0});
    EXPECT_GE(m_widget.viewRange().endSeconds - m_widget.viewRange().startSeconds, 0.25);
    EXPECT_GE(m_widget.viewRange().hiHz - m_widget.viewRange().loHz, 500.0);
}

TEST_F(WidgetTest, PaintsWithReadoutLogScaleAndProgress)
{
    m_widget.setLogFrequency(true);
    m_widget.setLevelRange(-100.0, -10.0);
    m_widget.setAverageStripVisible(false);
    QTest::mouseMove(&m_widget, m_widget.plotRect().center().toPoint());
    m_widget.repaint();
    QTest::mouseMove(&m_widget, m_widget.plotRect().topRight().toPoint() + QPoint{-3, 3});
    m_widget.repaint();
    QEvent leave{QEvent::Leave};
    QApplication::sendEvent(&m_widget, &leave);
    m_widget.notifyDataChanged();
    m_widget.repaint();
    const RenderOptions options = m_widget.renderOptions();
    EXPECT_TRUE(options.logFrequency);
    EXPECT_DOUBLE_EQ(options.maxDb, -10.0);
}

TEST(SpectrogramWidgetEmpty, ShowsMessage)
{
    SpectrogramWidget widget;
    widget.resize(500, 300);
    widget.setMessage(u"Select a track"_s);
    const QImage image = widget.renderImage(widget.size());
    EXPECT_FALSE(image.isNull());
    EXPECT_FALSE(widget.valueAt(QPointF{200, 150}).has_value());
    widget.resize(30, 30);  // too small for a plot
    EXPECT_FALSE(widget.renderImage(widget.size()).isNull());
}

// ---- Generator, controller and viewer against the raw test decoder ----

class GeneratorTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        s_dir = std::make_unique<QTemporaryDir>();
        const auto pcm = toS16(Gen::toStereo(Gen::shapedNoise(Rate, 12.0, Gen::brickwall(16620.0), 77)));
        s_path         = s_dir->filePath(u"wall.fbraw"_s);
        ASSERT_TRUE(writeRawFile<int16_t>(s_path, Rate, 2, SampleFormat::S16, pcm));
    }
    static void TearDownTestSuite()
    {
        s_dir.reset();
    }

    static inline std::unique_ptr<QTemporaryDir> s_dir;
    static inline QString s_path;
};

TEST_F(GeneratorTest, GeneratesColumnsAndAnalysis)
{
    SpectrogramGenerator generator{makeTestLoader()};
    QSignalSpy started{&generator, &SpectrogramGenerator::started};
    QSignalSpy columns{&generator, &SpectrogramGenerator::columnsReady};
    QSignalSpy finished{&generator, &SpectrogramGenerator::finished};

    const uint64_t request
        = generator.generate(makeTrack(s_path, 12000), SpectrogramParams{.fftSize = 1024, .columns = 300}, {});
    EXPECT_EQ(generator.currentRequest(), request);
    ASSERT_TRUE(finished.wait(30000));
    ASSERT_EQ(started.count(), 1);
    EXPECT_EQ(started.first().at(3).toInt(), 300);

    qsizetype bytes{0};
    for(const auto& args : columns) {
        bytes += args.at(2).toByteArray().size();
    }
    EXPECT_EQ(bytes, 300 * 513);

    const auto error    = finished.first().at(1).toString();
    const auto analysis = finished.first().at(2).value<AnalysisResult>();
    EXPECT_TRUE(error.isEmpty());
    EXPECT_EQ(analysis.verdict, LosslessVerdict::Uncertain);  // brick-walled noise: a wall without codec traces
    EXPECT_TRUE(analysis.cutoffHz.has_value());
}

TEST_F(GeneratorTest, ErrorsAreReported)
{
    SpectrogramGenerator generator{makeTestLoader()};
    QSignalSpy finished{&generator, &SpectrogramGenerator::finished};
    generator.generate(makeTrack(s_dir->filePath(u"missing.fbraw"_s), 1000), {}, {});
    ASSERT_TRUE(finished.wait(10000));
    EXPECT_FALSE(finished.first().at(1).toString().isEmpty());

    generator.generate(makeTrack(s_path, 0), {}, {});  // unknown duration
    ASSERT_TRUE(finished.wait(10000));
    EXPECT_FALSE(finished.last().at(1).toString().isEmpty());
}

TEST_F(GeneratorTest, NewRequestCancelsPrevious)
{
    SpectrogramGenerator generator{makeTestLoader()};
    QSignalSpy finished{&generator, &SpectrogramGenerator::finished};
    const auto first  = generator.generate(makeTrack(s_path, 12000), {}, {});
    const auto second = generator.generate(makeTrack(s_path, 12000), SpectrogramParams{.fftSize = 2048}, {});
    EXPECT_GT(second, first);
    ASSERT_TRUE(QTest::qWaitFor([&]() {
        return std::ranges::any_of(finished, [&](const QList<QVariant>& args) { return args.at(0).toULongLong() == second; });
    }, 30000));
    generator.waitForDone();
}

TEST_F(GeneratorTest, ControllerStreamsIntoWidgetAndCaches)
{
    SpectrogramWidget widget;
    widget.resize(600, 300);
    SpectrogramController controller{makeTestLoader(), &widget};
    QSignalSpy done{&controller, &SpectrogramController::generationFinished};
    QSignalSpy analysisReady{&controller, &SpectrogramController::analysisReady};

    const SpectrogramParams params{.fftSize = 1024, .columns = 200};
    controller.show(makeTrack(s_path, 12000), params, {});
    EXPECT_TRUE(controller.isGenerating());
    ASSERT_TRUE(done.wait(30000));
    EXPECT_FALSE(controller.isGenerating());
    ASSERT_NE(widget.data(), nullptr);
    EXPECT_EQ(widget.data()->readyColumns(), 200);
    EXPECT_EQ(analysisReady.count(), 1);
    ASSERT_TRUE(controller.currentAnalysis().has_value());
    EXPECT_TRUE(controller.currentAnalysis()->cutoffHz.has_value());

    // Same track again: served from the current data, no new request.
    const auto request = controller.generator()->currentRequest();
    controller.show(makeTrack(s_path, 12000), params, {});
    EXPECT_EQ(controller.generator()->currentRequest(), request);

    // Different params, then back: the first result comes from the cache.
    controller.show(makeTrack(s_path, 12000), SpectrogramParams{.fftSize = 2048, .columns = 100}, {});
    ASSERT_TRUE(done.wait(30000));
    const auto afterSecond = controller.generator()->currentRequest();
    AnalysisResult known;
    known.cutoffHz = 12345.0;
    controller.show(makeTrack(s_path, 12000), params, AnalysisOptions{}, known);
    EXPECT_EQ(controller.generator()->currentRequest(), afterSecond);
    EXPECT_EQ(controller.currentAnalysis()->cutoffHz, 12345.0);

    controller.clear(u"Nothing selected"_s);
    EXPECT_EQ(widget.data(), nullptr);
    EXPECT_FALSE(controller.currentAnalysis().has_value());
}

// A cache hit cancels the running request, but its already-queued signals
// still carry the controller's current request id and are applied.
TEST_F(GeneratorTest, CacheHitIgnoresSignalsOfTheCancelledRequest)
{
    SpectrogramWidget widget;
    widget.resize(600, 300);
    SpectrogramController controller{makeTestLoader(), &widget};
    QSignalSpy done{&controller, &SpectrogramController::generationFinished};

    const SpectrogramParams cached{.fftSize = 1024, .columns = 200};
    const SpectrogramParams other{.fftSize = 2048, .columns = 100};
    controller.show(makeTrack(s_path, 12000), cached, {});
    ASSERT_TRUE(done.wait(30000));
    ASSERT_EQ(widget.data()->fftSize(), 1024);

    // Start a second spectrogram and let the worker finish without
    // delivering its queued signals, then go back to the cached one.
    controller.show(makeTrack(s_path, 12000), other, {});
    controller.generator()->waitForDone();
    controller.show(makeTrack(s_path, 12000), cached, {});
    ASSERT_NE(widget.data(), nullptr);
    EXPECT_EQ(widget.data()->fftSize(), 1024);
    EXPECT_FALSE(controller.isGenerating());

    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    ASSERT_NE(widget.data(), nullptr);
    EXPECT_EQ(widget.data()->fftSize(), 1024) << "the cancelled 2048-point request replaced the cached spectrogram";
    EXPECT_FALSE(controller.isGenerating());

    // The stale finished() also cached the wrong data under the cached key.
    controller.show(makeTrack(s_path, 12000), other, {});
    ASSERT_TRUE(done.wait(30000));
    controller.show(makeTrack(s_path, 12000), cached, {});
    ASSERT_NE(widget.data(), nullptr);
    EXPECT_EQ(widget.data()->fftSize(), 1024) << "the cache maps the 1024-point key to 2048-point data";
}

TEST_F(GeneratorTest, ClearIgnoresSignalsOfTheCancelledRequest)
{
    SpectrogramWidget widget;
    widget.resize(600, 300);
    SpectrogramController controller{makeTestLoader(), &widget};

    controller.show(makeTrack(s_path, 12000), SpectrogramParams{.fftSize = 1024, .columns = 200}, {});
    controller.generator()->waitForDone();
    controller.clear(u"Select a track"_s);
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    EXPECT_EQ(widget.data(), nullptr) << "a cleared controller showed the cancelled request's spectrogram";
    EXPECT_FALSE(controller.currentAnalysis().has_value());
}

// The cache stores the analysis and overlays its cutoff, but
// currentAnalysis() (the viewer's header verdict) forgets it.
TEST_F(GeneratorTest, CacheHitKeepsTheCachedAnalysis)
{
    SpectrogramWidget widget;
    widget.resize(600, 300);
    SpectrogramController controller{makeTestLoader(), &widget};
    QSignalSpy done{&controller, &SpectrogramController::generationFinished};

    const SpectrogramParams first{.fftSize = 1024, .columns = 200};
    controller.show(makeTrack(s_path, 12000), first, {});
    ASSERT_TRUE(done.wait(30000));
    ASSERT_TRUE(controller.currentAnalysis().has_value());
    const auto verdict = controller.currentAnalysis()->verdict;

    controller.show(makeTrack(s_path, 12000), SpectrogramParams{.fftSize = 2048, .columns = 100}, {});
    ASSERT_TRUE(done.wait(30000));
    controller.show(makeTrack(s_path, 12000), first, {});  // served from the cache
    ASSERT_TRUE(controller.currentAnalysis().has_value());
    EXPECT_EQ(controller.currentAnalysis()->verdict, verdict);
}

// The results dialog reloads the settings for every scan but keeps its
// controller: a skipped track shown again after the options changed must
// not get the analysis made under the old options.
TEST_F(GeneratorTest, AnalysisFollowsTheAnalysisOptions)
{
    SpectrogramWidget widget;
    widget.resize(600, 300);
    SpectrogramController controller{makeTestLoader(), &widget};
    QSignalSpy done{&controller, &SpectrogramController::generationFinished};
    const auto showAndWait = [&](const SpectrogramParams& params, const AnalysisOptions& options) {
        controller.show(makeTrack(s_path, 12000), params, options);
        if(controller.isGenerating()) {
            ASSERT_TRUE(done.wait(30000));
        }
    };

    AnalysisOptions noGrid;
    noGrid.checkCodecGrid = false;
    const SpectrogramParams first{.fftSize = 1024, .columns = 200};
    const SpectrogramParams other{.fftSize = 2048, .columns = 100};

    showAndWait(first, AnalysisOptions{});
    ASSERT_TRUE(controller.currentAnalysis().has_value());
    ASSERT_TRUE(controller.currentAnalysis()->gridRatio.has_value());

    // Back to a cached spectrogram, other options.
    showAndWait(other, AnalysisOptions{});
    showAndWait(first, noGrid);
    ASSERT_TRUE(controller.currentAnalysis().has_value());
    EXPECT_FALSE(controller.currentAnalysis()->gridRatio.has_value())
        << "the cache returned an analysis made with the codec grid enabled";

    // The spectrogram on display, other options.
    showAndWait(first, AnalysisOptions{});
    ASSERT_TRUE(controller.currentAnalysis().has_value());
    EXPECT_TRUE(controller.currentAnalysis()->gridRatio.has_value())
        << "the displayed spectrogram kept an analysis made with the codec grid disabled";
}

TEST_F(GeneratorTest, ControllerReportsErrors)
{
    SpectrogramWidget widget;
    SpectrogramController controller{makeTestLoader(), &widget};
    QSignalSpy done{&controller, &SpectrogramController::generationFinished};
    controller.show(makeTrack(s_dir->filePath(u"missing.fbraw"_s), 1000), {}, {});
    ASSERT_TRUE(done.wait(10000));
    EXPECT_FALSE(done.first().at(0).toString().isEmpty());
    EXPECT_EQ(widget.data(), nullptr);
}

TEST_F(GeneratorTest, ViewerGeneratesExportsAndRegenerates)
{
    SpectrogramViewer viewer{makeTestLoader(), makeTrack(s_path, 12000)};
    viewer.show();
    QSignalSpy done{viewer.controller(), &SpectrogramController::generationFinished};
    ASSERT_TRUE(done.wait(30000));
    ASSERT_NE(viewer.spectrogram()->data(), nullptr);

    const QString png = s_dir->filePath(u"export.png"_s);
    ASSERT_TRUE(viewer.exportPng(png));
    EXPECT_FALSE(QImage{png}.isNull());

    // Changing the FFT size regenerates; palette only re-renders.
    const auto boxes = viewer.findChildren<QComboBox*>();
    ASSERT_EQ(boxes.size(), 4);
    // Settings persist between tests: pick an FFT size different from the current one.
    const int fftIndex = boxes[1]->currentIndex() == 0 ? 1 : 0;
    boxes[1]->setCurrentIndex(fftIndex);
    ASSERT_TRUE(done.wait(30000));
    EXPECT_EQ(viewer.spectrogram()->data()->fftSize(), boxes[1]->itemData(fftIndex).toInt());
    boxes[3]->setCurrentIndex(2);  // Magma
    EXPECT_EQ(viewer.spectrogram()->renderOptions().palette, PaletteKind::Magma);

    // Esc closes the window.
    QTest::keyClick(&viewer, Qt::Key_Escape);
    EXPECT_FALSE(viewer.isVisible());
}

} // namespace
} // namespace Fooyin::FakeBitrate
