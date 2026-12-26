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

#include "genretaggerplugin.h"

#include "genretaggerplugin_settings.h"
#include "genretaggerresults.h"
#include "models/modelstore.h"

#include <core/engine/audioloader.h>
#include <core/library/musiclibrary.h>
#include <core/network/networkaccessmanager.h>
#include <core/plugins/coreplugincontext.h>
#include <gui/guiconstants.h>
#include <gui/plugins/guiplugincontext.h>
#include <gui/plugins/pluginsettingsprovider.h>
#include <gui/trackselectioncontroller.h>
#include <utils/fypaths.h>
#include <utils/utils.h>

#include <QAction>
#include <QMainWindow>
#include <QMenu>

#include <utility>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

class GenreTaggerSettingsProvider : public PluginSettingsProvider
{
public:
    explicit GenreTaggerSettingsProvider(ModelStore* models)
        : m_models{models}
    { }

    [[nodiscard]] QDialog* createSettings(QWidget* parent) override
    {
        return new GenreTaggerSettingsDialog(m_models, parent);
    }

private:
    ModelStore* m_models;
};

} // namespace

GenreTaggerPlugin::GenreTaggerPlugin()  = default;
GenreTaggerPlugin::~GenreTaggerPlugin() = default;

void GenreTaggerPlugin::initialise(const CorePluginContext& context)
{
    m_audioLoader = context.audioLoader;
    m_library     = context.library;
    // Fooyin's network class, so that its proxy settings apply.
    m_models = std::make_unique<ModelStore>(Utils::sharePath(u"genretagger/models"_s), context.networkAccess);
}

void GenreTaggerPlugin::initialise(const GuiPluginContext& context)
{
    m_selectionController = context.trackSelection;

    setupContextMenu();
}

void GenreTaggerPlugin::setupContextMenu()
{
    auto* action = new QAction(tr("Genre Tagger…"), this);
    action->setStatusTip(tr("Suggest genre, style and mood for the selected tracks and optionally write them to their tags"));
    QObject::connect(action, &QAction::triggered, this, &GenreTaggerPlugin::openResults);

    m_selectionController->registerTrackContextAction(
        this, TrackContextMenuArea::Track,
        Constants::Menus::Context::Utilities,
        "GenreTagger.Analyze",
        tr("Genre Tagger…"),
        [action](QMenu* menu, const TrackSelection& selection) {
            action->setEnabled(!selection.tracks.empty());
            menu->addAction(action);
        });
}

void GenreTaggerPlugin::openResults()
{
    const TrackList tracks = m_selectionController->selectedTracks();
    if(tracks.empty()) {
        return;
    }
    TagAccess tags{
        .write         = [library = m_library](const Track& track) { return library->writeTrackMetadata({track}); },
        .currentRecord = [library = m_library](const Track& track) { return library->trackForId(track.id()); },
        .readFile      = [loader = m_audioLoader](const Track& track) {
            // A new track, so that a tag missing in the file is missing here too.
            Track file{track.filepath(), track.subsong()};
            return loader->readTrackMetadata(file) ? file : Track{};
        },
    };
    auto* dialog = new GenreTaggerResults(std::move(tags), m_audioLoader, m_models.get(), tracks, Utils::getMainWindow());
    QObject::connect(m_library, &MusicLibrary::tracksMetadataChanged, dialog,
                     &GenreTaggerResults::onTracksMetadataChanged);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    m_windows.removeAll(nullptr);
    m_windows.append(dialog);
}

void GenreTaggerPlugin::shutdown()
{
    // Fooyin unloads this code next, so nothing may be left running.
    for(const auto& window : std::as_const(m_windows)) {
        delete window;
    }
    m_windows.clear();
    m_models.reset();
}

std::unique_ptr<PluginSettingsProvider> GenreTaggerPlugin::settingsProvider() const
{
    return std::make_unique<GenreTaggerSettingsProvider>(m_models.get());
}

} // namespace Fooyin::GenreTagger

#include "moc_genretaggerplugin.cpp"
