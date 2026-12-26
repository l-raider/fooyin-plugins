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

#include <core/plugins/coreplugin.h>
#include <core/plugins/plugin.h>
#include <gui/plugins/guiplugin.h>
#include <gui/plugins/pluginconfigguiplugin.h>

#include <QList>
#include <QObject>
#include <QPointer>

#include <memory>

namespace Fooyin {
class AudioLoader;
class MusicLibrary;
class TrackSelectionController;
} // namespace Fooyin

namespace Fooyin::GenreTagger {

class GenreTaggerResults;
class ModelStore;

class GenreTaggerPlugin : public QObject,
                          public Plugin,
                          public CorePlugin,
                          public GuiPlugin,
                          public PluginConfigGuiPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOOYIN_PLUGIN_IID FILE "genretagger.json")
    Q_INTERFACES(Fooyin::Plugin Fooyin::CorePlugin Fooyin::GuiPlugin Fooyin::PluginConfigGuiPlugin)

public:
    GenreTaggerPlugin();
    ~GenreTaggerPlugin() override;

    void initialise(const CorePluginContext& context) override;
    void initialise(const GuiPluginContext& context) override;
    void shutdown() override;

    [[nodiscard]] std::unique_ptr<PluginSettingsProvider> settingsProvider() const override;

private:
    void setupContextMenu();
    void openResults();

    std::shared_ptr<AudioLoader> m_audioLoader;
    MusicLibrary* m_library{nullptr};
    TrackSelectionController* m_selectionController{nullptr};
    std::unique_ptr<ModelStore> m_models;
    QList<QPointer<GenreTaggerResults>> m_windows;
};

} // namespace Fooyin::GenreTagger
