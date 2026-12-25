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

#pragma once

namespace Fooyin::KeyAnalyzer {

/*!
 * Makes libkeyfinder safe to use from several threads. Must return before the
 * first analysis starts; later calls do nothing.
 *
 * libkeyfinder destroys FFTW plans without a lock and fills its two shared
 * tone profiles on first use without one.
 */
void prepareKeyFinder();

} // namespace Fooyin::KeyAnalyzer
