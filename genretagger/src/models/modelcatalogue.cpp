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

#include "modelcatalogue.h"

#include "analysis/effnetclassifier.h"

#include <QCoreApplication>

#include <numeric>

using namespace Qt::StringLiterals;

namespace Fooyin::GenreTagger {

namespace {

ModelFile moodModel(const QString& mood, qint64 size, const char* sha256)
{
    const QString file = u"mood_%1-discogs-effnet-1.onnx"_s.arg(mood);
    return {.name   = file,
            .url    = u"https://essentia.upf.edu/models/classification-heads/mood_%1/%2"_s.arg(mood, file),
            .size   = size,
            .sha256 = sha256};
}

} // namespace

qint64 ModelPackInfo::size() const
{
    return std::accumulate(files.cbegin(), files.cend(), qint64{0},
                           [](qint64 sum, const ModelFile& file) { return sum + file.size; });
}

ModelCatalogue modelCatalogue()
{
    return {
        {.pack    = ModelPack::Effnet,
         .name    = QCoreApplication::translate("GenreTagger", "Genre models"),
         .purpose = QCoreApplication::translate("GenreTagger", "Discogs-EffNet and MTG-Jamendo; also needed for mood"),
         .files   = {{.name   = QString::fromLatin1(EffnetFile),
                      .url    = u"https://essentia.upf.edu/models/feature-extractors/discogs-effnet/"_s
                              + QLatin1String{EffnetFile},
                      .size   = 18027718,
                      .sha256 = "a280825b334797cf677939db8cd5762c0392aedd0ca6415dbc1cd083f045e43c"},
                     {.name   = QString::fromLatin1(JamendoFile),
                      .url    = u"https://essentia.upf.edu/models/classification-heads/mtg_jamendo_genre/"_s
                              + QLatin1String{JamendoFile},
                      .size   = 2802925,
                      .sha256 = "637acf45315191a2c9a87d5977d48f02da6fc823192fe794a1537c55e7c7ce6a"}}},
        {.pack    = ModelPack::BasicMoods,
         .name    = QCoreApplication::translate("GenreTagger", "Basic moods"),
         .purpose = QCoreApplication::translate("GenreTagger", "Happy, sad, aggressive, relaxed and party"),
         .files
         = {moodModel(u"happy"_s, 514097, "0ca322819ef137b4b87e9866bffe7370a630e6f1165184ec106326cef6f81e06"),
            moodModel(u"sad"_s, 514093, "1a50d11c23181bdfdeabc7d6032a2dad829dfc19c3776d2ee57ef1724cb08805"),
            moodModel(u"aggressive"_s, 514107, "de36550b5d1660791ad732ed6de6ebfdc3e65dcf50b928b2578ddf103dbfb400"),
            moodModel(u"relaxed"_s, 514101, "8ba6515a1e5943a72b3b475e3a25fc7a2ff04142c3eaa6aa0716fca371efdfff"),
            moodModel(u"party"_s, 514097, "c50ac2106ec2f209dd04ad48756582df0e3f3512235310d1a4a3fcc453745f04")}},
    };
}

QString modelLicenceText()
{
    return QCoreApplication::translate("GenreTagger",
                                       "The models are by the Music Technology Group, Universitat Pompeu Fabra, and are "
                                       "downloaded from essentia.upf.edu. Licence: CC BY-NC-SA 4.0, for non-commercial "
                                       "use only.");
}

} // namespace Fooyin::GenreTagger
