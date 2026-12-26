/*
 * Fooyin Key Analyzer Plugin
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

#include "keyfindersetup.h"

#include <constants.h>
#include <fftw3.h>

namespace Fooyin::KeyAnalyzer {

void prepareKeyFinder()
{
    // Not std::call_once: it needs glibc 2.34, newer than the plugins may require.
    [[maybe_unused]] static const bool prepared = [] {
        fftw_make_planner_thread_safe();
        KeyFinder::toneProfileMajor();
        KeyFinder::toneProfileMinor();
        return true;
    }();
}

} // namespace Fooyin::KeyAnalyzer
