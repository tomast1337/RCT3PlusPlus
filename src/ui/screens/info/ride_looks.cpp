// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/info/ride_looks.hpp"

#include <utility>

namespace rct3::ui::screens::info
{

    InfoPage looks_page(std::u16string title, std::span<const LookTile> tiles, std::optional<usize> picked)
    {
        InfoPage page;
        page.title = std::move(title);
        page.bare = true;
        // A row of buttons, each with the gap the page leaves after a control, and room for the ring's tabs.
        page.width = static_cast<f32>(kLooksPerRow) * (info_panel::kPaintSize + info_panel::kPairGap) + info_panel::kRingReach;
        for (usize i = 0; i < tiles.size(); ++i)
            page.controls.push_back({ .id = static_cast<i32>(i), .name = tiles[i].icon, .kind = InfoControlKind::Button, .value = picked == i ? 1 : 0, .icon = tiles[i].icon, .beside = i % kLooksPerRow != 0, .help = tiles[i].name });
        return page;
    }

} // namespace rct3::ui::screens::info
