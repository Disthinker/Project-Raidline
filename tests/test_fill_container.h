#pragma once

#include "profile_state.h"
#include <gtest/gtest.h>

namespace raidline::test {
// A successful insertion can only remove free space. Visit each origin once,
// in the same order as findFirstProfileFit, then check fullness with that API.
inline std::vector<AssetInstanceId> fillContainer(
    ProfileState &profile, const ContentRegistry &content,
    ProfileContainerId container, const ItemDefinition &filler)
{
    std::vector<AssetInstanceId> ids;
    const auto size = profileContainerSize(profile, content, container);
    const bool paged = container.kind == ProfileContainerKind::Stash && profile.stashLayoutVersion == 1;
    const int width = paged ? 8 : size.width;
    const int height = paged ? 8 : size.height;
    constexpr auto orientation = ItemOrientation::Degrees0;
    for (int row = 0; row < size.height; row += height)
        for (int column = 0; column < size.width; column += width)
            for (int y = row; y < row + height; ++y)
                for (int x = column; x < column + width; ++x)
                {
                    const GridPosition origin{x, y};
                    if (profilePlacementFits(profile, content, container, origin, filler, orientation))
                        ids.push_back(profile.assets.create(filler, StoredAssetLocation{container, origin}));
                }
    EXPECT_FALSE(findFirstProfileFit(profile, content, container, filler, orientation));
    return ids;
}
} // namespace raidline::test
