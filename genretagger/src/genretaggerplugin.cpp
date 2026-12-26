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
#include "models/modelstore.h"

#include <core/network/networkaccessmanager.h>
#include <core/plugins/coreplugincontext.h>
#include <gui/plugins/pluginsettingsprovider.h>
#include <utils/fypaths.h>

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
    // Fooyin's network class, so that its proxy settings apply.
    m_models = std::make_unique<ModelStore>(Utils::sharePath(u"genretagger/models"_s), context.networkAccess);
}

void GenreTaggerPlugin::initialise(const GuiPluginContext& /*context*/) { }

void GenreTaggerPlugin::shutdown()
{
    // Fooyin unloads this code next, so nothing may be left running.
    m_models.reset();
}

std::unique_ptr<PluginSettingsProvider> GenreTaggerPlugin::settingsProvider() const
{
    return std::make_unique<GenreTaggerSettingsProvider>(m_models.get());
}

} // namespace Fooyin::GenreTagger

#include "moc_genretaggerplugin.cpp"
