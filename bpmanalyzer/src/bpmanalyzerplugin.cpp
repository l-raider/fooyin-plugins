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

#include "bpmanalyzerplugin.h"

#include "bpmanalyzerdefs.h"
#include "bpmanalyzerresults.h"
#include "bpmanalyzerplugin_settings.h"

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

namespace {

class BpmAnalyzerSettingsProvider : public Fooyin::PluginSettingsProvider
{
public:
    [[nodiscard]] QDialog* createSettings(QWidget* parent) override
    {
        return new Fooyin::BpmAnalyzer::BpmAnalyzerSettingsDialog(parent);
    }
};

} // namespace

namespace Fooyin::BpmAnalyzer {

void BpmAnalyzerPlugin::initialise(const CorePluginContext& context)
{
    m_audioLoader = context.audioLoader;
    m_library     = context.library;
}

void BpmAnalyzerPlugin::initialise(const GuiPluginContext& context)
{
    m_selectionController = context.trackSelection;

    setupContextMenu();
}

void BpmAnalyzerPlugin::setupContextMenu()
{
    auto* action = new QAction(tr("BPM Analyzer…"), this);
    action->setStatusTip(tr("Analyze BPM for selected tracks and optionally write to BPM tag"));

    QObject::connect(action, &QAction::triggered, this, [this]() {
        const TrackList tracks = m_selectionController->selectedTracks();
        if(tracks.empty())
            return;
        auto* dlg = new BpmAnalyzerResults(
            [library = m_library](const TrackList& toWrite) { return library->writeTrackMetadata(toWrite); },
            m_audioLoader, tracks,
                                           Utils::getMainWindow());
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
    });

    m_selectionController->registerTrackContextAction(
        this, TrackContextMenuArea::Track,
        Constants::Menus::Context::Utilities,
        "BpmAnalyzer.Analyze",
        tr("BPM Analyzer…"),
        [action](QMenu* menu, const TrackSelection& selection) {
            action->setEnabled(!selection.tracks.empty());
            menu->addAction(action);
        });
}

std::unique_ptr<PluginSettingsProvider> BpmAnalyzerPlugin::settingsProvider() const
{
    return std::make_unique<BpmAnalyzerSettingsProvider>();
}

} // namespace Fooyin::BpmAnalyzer

#include "moc_bpmanalyzerplugin.cpp"
