// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/item_setup.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>
#include <vector>

using namespace rct3;
using namespace rct3::simulation;

TEST_CASE("a new photo spot takes the lowest number no other photo spot has, whatever the speakers have")
{
    entt::registry r;
    const auto add = [&](PathItemKind kind, const char* name, u64 object) {
        const entt::entity e = r.create();
        r.emplace<PathItem>(e, PathItem { .kind = kind, .object = object });
        r.emplace<ItemSetup>(e, ItemSetup { .name = name });
        return e;
    };
    CHECK(numbered_item_name(&r, PathItemKind::PhotoSpot) == "%ME% 1");
    add(PathItemKind::PhotoSpot, "%ME% 1", 1);
    add(PathItemKind::PhotoSpot, "%ME% 3", 2);
    add(PathItemKind::PhotoSpot, "Lakeside", 3);
    add(PathItemKind::Speaker, "%ME% 2", 4);
    CHECK(numbered_item_name(&r, PathItemKind::PhotoSpot) == "%ME% 2");
    CHECK(numbered_item_name(&r, PathItemKind::Speaker) == "%ME% 1");
    CHECK(set_up_item(&r, 4) != entt::null);
    CHECK(set_up_item(&r, 9) == entt::null);
    CHECK(set_up_item(&r, 0) == entt::null);
}

TEST_CASE("a saved park's photo spots and speakers keep their names and music, a speaker's volume in range")
{
    SimWorld world;
    auto& r = world.registry;
    const entt::entity speaker = r.create();
    r.emplace<PathItem>(speaker, PathItem { .kind = PathItemKind::Speaker, .object = 10 });
    r.emplace<ItemSetup>(speaker, ItemSetup { .name = "%ME% 1" });
    const entt::entity spot = r.create();
    r.emplace<PathItem>(spot, PathItem { .kind = PathItemKind::PhotoSpot, .object = 11 });
    r.emplace<ItemSetup>(spot, ItemSetup { .name = "%ME% 1" });
    const entt::entity unsaved = r.create();
    r.emplace<PathItem>(unsaved, PathItem { .kind = PathItemKind::PhotoSpot, .object = 12 });
    r.emplace<ItemSetup>(unsaved, ItemSetup { .name = "%ME% 2" });

    const std::vector<save::model::ItemSetupState> saved {
        { .object_ref = 10, .name = "Band stand", .music = "Tea Party.wma", .volume = 7, .playing = false },
        { .object_ref = 11, .name = "" },
    };
    CHECK(import_item_setups(&world, saved) == 2);
    CHECK(r.get<ItemSetup>(speaker).name == "Band stand");
    CHECK(r.get<ItemSetup>(speaker).music == "Tea Party.wma");
    CHECK(r.get<ItemSetup>(speaker).volume == kLoudestSpeaker);
    CHECK_FALSE(r.get<ItemSetup>(speaker).playing);
    CHECK(r.get<ItemSetup>(spot).name == "%ME% 1");
    CHECK(r.get<ItemSetup>(unsaved).name == "%ME% 2");
}
