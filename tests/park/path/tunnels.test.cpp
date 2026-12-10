// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/path/tunnels.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::path;

namespace
{
    save::model::TerrainGrid flat(i32 width, i32 height)
    {
        save::model::TerrainGrid g;
        g.width = width;
        g.height = height;
        g.tile_size_x = 4;
        g.tile_size_z = 4;
        g.cells.resize(static_cast<usize>(width * height));
        return g;
    }

    void raise(save::model::TerrainGrid* g, i32 col, i32 row, f32 height, u8 cliff = 2)
    {
        save::model::TerrainCell& c = g->cells[static_cast<usize>(row * g->width + col)];
        c.corners = { height, height, height, height };
        c.cliff_style = cliff;
    }

    save::model::PathTile tunnel(i32 col, i32 row, i32 height)
    {
        save::model::PathTile p;
        p.kind = save::model::PathKind::Flying;
        p.col = static_cast<u8>(col);
        p.row = static_cast<u8>(row);
        p.elevation = save::model::PathElevation { };
        p.elevation->quantised_height = height;
        p.elevation->underground = true;
        return p;
    }

    std::vector<glm::vec3> cliff_points(const TerrainMesh* m)
    {
        std::vector<glm::vec3> out;
        for (const GroundBatch& b : m->batches)
            if (b.paint == GroundPaint::Cliff)
                for (u32 i = b.first; i < b.first + b.count; ++i)
                    out.push_back(m->vertices[m->indices[i]].position);
        return out;
    }
} // namespace

TEST_CASE("a tunnel piece hollows its tile, unless the ground over it was lowered")
{
    save::model::TerrainGrid g = flat(3, 3);
    raise(&g, 1, 1, 6);
    const std::vector<save::model::PathTile> paths { tunnel(1, 1, 0), tunnel(0, 0, 0) };
    const auto hollows = tunnel_hollows(paths, &g);
    REQUIRE(hollows.size() == 1); // (0, 0) has no ground over it
    CHECK(hollows[0].col == 1);
    CHECK(hollows[0].low == doctest::Approx(-kTunnelFloor));
    CHECK(hollows[0].high == doctest::Approx(kTunnelHeight));
}

TEST_CASE("the walls round a hollowed tile leave the hollow open")
{
    save::model::TerrainGrid g = flat(3, 3);
    raise(&g, 1, 1, 6);
    const save::model::WaterLayer water_layer;
    const auto terrain_mesh_2 = terrain_mesh(&g, &water_layer);
    const auto whole = cliff_points(&terrain_mesh_2);
    CHECK(std::ranges::any_of(whole, [](glm::vec3 p) { return p.y < 1; }));
    const std::vector<GroundOpening> hollow { { 1, 1, -kTunnelFloor, kTunnelHeight } };
    const auto terrain_mesh_3 = terrain_mesh(&g, &water_layer, hollow);
    const auto open = cliff_points(&terrain_mesh_3);
    CHECK(open.size() == whole.size()); // Each wall keeps its part above the hollow
    CHECK(std::ranges::all_of(open, [](glm::vec3 p) { return p.y >= kTunnelHeight - 0.001f; }));
}

TEST_CASE("a tunnel is lined with a ceiling, a floor, and walls where earth lies beyond")
{
    // Two tunnel tiles in a row under a plateau, the row's ends opening onto low ground.
    save::model::TerrainGrid g = flat(4, 3);
    for (i32 col = 1; col <= 2; ++col)
        for (i32 row = 0; row < 3; ++row)
            raise(&g, col, row, 6);
    const std::vector<GroundOpening> hollows { { 1, 1, 0, kTunnelHeight }, { 2, 1, 0, kTunnelHeight } };
    const TerrainMesh lining = tunnel_lining(hollows, &g);
    // Two ceilings, two floors and the two long sides of each tile; the ends are the mouths, the middle is shared.
    CHECK(lining.indices.size() == 6 * (2 + 2 + 4));
    REQUIRE(lining.batches.size() == 2);
    CHECK(lining.batches[0].paint == GroundPaint::TunnelWall);
    CHECK(lining.batches[1].paint == GroundPaint::TunnelCeiling);
    CHECK(lining.batches[0].index == 2);
    const auto ceiling = std::ranges::count_if(lining.vertices, [](const GroundVertex& v) { return v.normal.y < 0; });
    CHECK(ceiling == 12);
    CHECK(std::ranges::count_if(lining.vertices, [](const GroundVertex& v) { return v.normal.y > 0; }) == 12);
    // Side walls face into the hollow.
    for (const GroundVertex& v : lining.vertices)
        if (v.normal.y == 0)
            CHECK((v.position.z - 6) * v.normal.z < 0);
}

TEST_CASE("neighbouring hollows at different heights wall the step between them")
{
    save::model::TerrainGrid g = flat(4, 3);
    for (i32 col = 0; col < 4; ++col)
        for (i32 row = 0; row < 3; ++row)
            raise(&g, col, row, 20);
    // The second tile's hollow lies 2 higher, as a slope's next piece does: each side of their shared edge walls
    // the part of its hollow the other leaves bare.
    const std::vector<GroundOpening> hollows { { 1, 1, 0, 4 }, { 2, 1, 2, 6 } };
    const TerrainMesh lining = tunnel_lining(hollows, &g);
    std::vector<std::pair<f32, f32>> shared;
    for (usize i = 0; i < lining.indices.size(); i += 6)
    {
        const GroundVertex& v = lining.vertices[lining.indices[i]];
        if (v.normal.y != 0 || v.position.x != 8 || v.normal.x == 0)
            continue;
        f32 low = v.position.y, high = v.position.y;
        for (usize k = i; k < i + 6; ++k)
        {
            low = std::min(low, lining.vertices[lining.indices[k]].position.y);
            high = std::max(high, lining.vertices[lining.indices[k]].position.y);
        }
        shared.emplace_back(low, high);
    }
    std::ranges::sort(shared);
    CHECK(shared == std::vector<std::pair<f32, f32>> { { 0, 2 }, { 4, 6 } });
}
