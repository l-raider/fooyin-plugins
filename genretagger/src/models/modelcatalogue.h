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

#include <QList>
#include <QString>

#include <array>
#include <cstdint>

namespace Fooyin::GenreTagger {

//! Models that are downloaded and deleted together.
enum class ModelPack : uint8_t
{
    Effnet,     ///< Discogs-EffNet and the MTG-Jamendo genre model: genre and style, and the input of the mood models
    BasicMoods, ///< The five yes/no mood models
};

constexpr std::array AllModelPacks{ModelPack::Effnet, ModelPack::BasicMoods};

struct ModelFile
{
    QString name;
    QString url;
    qint64 size{0};
    QByteArray sha256; ///< In hexadecimal
};

struct ModelPackInfo
{
    ModelPack pack;
    QString name;
    QString purpose;
    QList<ModelFile> files;

    //! Bytes of all files together.
    [[nodiscard]] qint64 size() const;
};

using ModelCatalogue = QList<ModelPackInfo>;

//! The models on Essentia's server, by the Music Technology Group of Universitat Pompeu Fabra.
[[nodiscard]] ModelCatalogue modelCatalogue();
//! Who made the models and what they may be used for.
[[nodiscard]] QString modelLicenceText();

} // namespace Fooyin::GenreTagger
