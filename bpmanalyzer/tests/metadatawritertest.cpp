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

#include "metadatawriter.h"

#include <gtest/gtest.h>

using namespace Qt::StringLiterals;

namespace Fooyin {

TEST(MetadataWriter, SetsTheTagAndKeepsTheOthers)
{
    Track track{u"/music/a.flac"_s};
    track.replaceExtraTag(u"BPM"_s, u"90"_s);
    track.replaceExtraTag(u"MOOD"_s, u"Calm"_s);

    const auto tagged = withAnalysisTag(track, u"BPM"_s, u"120"_s);

    ASSERT_TRUE(tagged);
    EXPECT_EQ(tagged->extraTag(u"BPM"_s), QStringList{u"120"_s});
    EXPECT_EQ(tagged->extraTag(u"MOOD"_s), QStringList{u"Calm"_s});
}

TEST(MetadataWriter, RefusesATagRemovedEarlier)
{
    Track track{u"/music/a.flac"_s};
    track.replaceExtraTag(u"BPM"_s, u"90"_s);
    track.removeExtraTag(u"BPM"_s);

    EXPECT_FALSE(withAnalysisTag(track, u"BPM"_s, u"120"_s));
    EXPECT_FALSE(withAnalysisTag(track, u"bpm"_s, u"120"_s));

    // Setting the tag again elsewhere in fooyin does not clear the marker.
    track.replaceExtraTag(u"BPM"_s, u"100"_s);
    EXPECT_FALSE(withAnalysisTag(track, u"BPM"_s, u"120"_s));
}

TEST(MetadataWriter, KeepsUnrelatedRemovals)
{
    Track track{u"/music/a.flac"_s};
    track.replaceExtraTag(u"MOOD"_s, u"Calm"_s);
    track.removeExtraTag(u"MOOD"_s);

    const auto tagged = withAnalysisTag(track, u"BPM"_s, u"120"_s);

    ASSERT_TRUE(tagged);
    EXPECT_EQ(tagged->extraTag(u"BPM"_s), QStringList{u"120"_s});
    EXPECT_EQ(tagged->removedTags(), QStringList{u"MOOD"_s});
}

} // namespace Fooyin
