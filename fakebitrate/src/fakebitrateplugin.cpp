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

#include <core/plugins/coreplugincontext.h>
#include <gui/plugins/guiplugincontext.h>
#include <gui/plugins/pluginsettingsprovider.h>
#include <gui/trackselectioncontroller.h>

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
    // Context menu actions are registered once the results dialog and the
    // spectrogram viewer exist.
}

std::unique_ptr<PluginSettingsProvider> FakeBitratePlugin::settingsProvider() const
{
    return nullptr;
}

} // namespace Fooyin::FakeBitrate

#include "moc_fakebitrateplugin.cpp"
