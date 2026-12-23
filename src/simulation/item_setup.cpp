// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/item_setup.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <string_view>
#include <vector>

namespace rct3::simulation
{

    std::string numbered_item_name(const entt::registry* registry, PathItemKind kind)
    {
        constexpr std::string_view kNumbered = "%ME% ";
        std::vector<i32> taken;
        for (const auto [e, item, setup] : registry->view<const PathItem, const ItemSetup>().each())
            if (item.kind == kind && setup.name.starts_with(kNumbered))
            {
                i32 n = 0;
                std::from_chars(setup.name.data() + kNumbered.size(), setup.name.data() + setup.name.size(), n);
                taken.push_back(n);
            }
        i32 number = 1;
        while (std::ranges::contains(taken, number))
            ++number;
        return std::format("{}{}", kNumbered, number);
    }

    entt::entity set_up_item(const entt::registry* registry, u64 object)
    {
        for (const auto [e, item, setup] : registry->view<const PathItem, const ItemSetup>().each())
            if (object != 0 && item.object == object)
                return e;
        return entt::null;
    }

    usize import_item_setups(SimWorld* world, std::span<const save::model::ItemSetupState> setups)
    {
        usize came = 0;
        for (auto [e, item, setup] : world->registry.view<const PathItem, ItemSetup>().each())
        {
            const auto kept = std::ranges::find(setups, item.object, &save::model::ItemSetupState::object_ref);
            if (item.object == 0 || kept == setups.end())
                continue;
            setup = ItemSetup { .name = kept->name.empty() ? setup.name : kept->name, .music = kept->music, .volume = static_cast<u8>(std::clamp<i32>(kept->volume, 1, kLoudestSpeaker)), .playing = kept->playing };
            ++came;
        }
        return came;
    }

} // namespace rct3::simulation
