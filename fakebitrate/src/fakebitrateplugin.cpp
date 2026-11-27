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

#include "fakebitrateplugin.h"

#include "spectrogram/spectrogramviewer.h"
#include "ui/resultsdialog.h"
#include "ui/settingsdialog.h"

#include <core/library/musiclibrary.h>
#include <core/plugins/coreplugincontext.h>
#include <gui/guiconstants.h>
#include <gui/plugins/guiplugincontext.h>
#include <gui/plugins/pluginsettingsprovider.h>
#include <gui/trackselectioncontroller.h>
#include <utils/utils.h>

#include <QAction>
#include <QMainWindow>
#include <QMenu>
#include <QTimer>

namespace {

class FakeBitrateSettingsProvider : public Fooyin::PluginSettingsProvider
{
public:
    [[nodiscard]] QDialog* createSettings(QWidget* parent) override
    {
        return new Fooyin::FakeBitrate::SettingsDialog(parent);
    }
};

//! Spectrogram windows opened at once from a multi-selection.
constexpr std::size_t MaxViewerWindows = 5;

} // namespace

namespace Fooyin::FakeBitrate {

void FakeBitratePlugin::initialise(const CorePluginContext& context)
{
    m_audioLoader = context.audioLoader;
    m_library     = context.library;
}

void FakeBitratePlugin::initialise(const GuiPluginContext& context)
{
    m_selectionController = context.trackSelection;
    setupContextMenu();
}

void FakeBitratePlugin::setupContextMenu()
{
    auto* detect = new QAction(tr("Fake Bitrate Detector…"), this);
    detect->setStatusTip(tr("Detect transcoded, upsampled or bit-padded audio in the selected tracks"));
    QObject::connect(detect, &QAction::triggered, this, [this]() {
        const TrackList tracks = m_selectionController->selectedTracks();
        if(tracks.empty()) {
            return;
        }
        MetadataWriter writer = [library = m_library](const TrackList& toWrite) {
            return library->writeTrackMetadata(toWrite);
        };
        auto* dialog = new ResultsDialog(m_audioLoader, std::move(writer), tracks, Utils::getMainWindow());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->show();
        QTimer::singleShot(0, dialog, &ResultsDialog::startScan);
    });

    auto* spectrogram = new QAction(tr("Spectrogram…"), this);
    spectrogram->setStatusTip(tr("Show a Spek-style spectrogram of the selected track"));
    QObject::connect(spectrogram, &QAction::triggered, this, [this]() {
        const TrackList tracks = m_selectionController->selectedTracks();
        for(std::size_t i{0}; i < std::min(tracks.size(), MaxViewerWindows); ++i) {
            auto* viewer = new SpectrogramViewer(m_audioLoader, tracks[i], {}, Utils::getMainWindow());
            viewer->setAttribute(Qt::WA_DeleteOnClose);
            viewer->show();
        }
    });

    m_selectionController->registerTrackContextAction(
        this, TrackContextMenuArea::Track, Constants::Menus::Context::Utilities, "FakeBitrate.Detect",
        tr("Fake Bitrate Detector…"), [detect](QMenu* menu, const TrackSelection& selection) {
            detect->setEnabled(!selection.tracks.empty());
            menu->addAction(detect);
        });
    m_selectionController->registerTrackContextAction(
        this, TrackContextMenuArea::Track, Constants::Menus::Context::Utilities, "FakeBitrate.Spectrogram",
        tr("Spectrogram…"), [spectrogram](QMenu* menu, const TrackSelection& selection) {
            spectrogram->setEnabled(!selection.tracks.empty());
            menu->addAction(spectrogram);
        });
}

std::unique_ptr<PluginSettingsProvider> FakeBitratePlugin::settingsProvider() const
{
    return std::make_unique<FakeBitrateSettingsProvider>();
}

} // namespace Fooyin::FakeBitrate

#include "moc_fakebitrateplugin.cpp"
