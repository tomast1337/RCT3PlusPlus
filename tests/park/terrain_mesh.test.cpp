// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/terrain_mesh.hpp"

#include "core/types.hpp"

#include <cstdint>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3;
using namespace rct3::park;

namespace
{
    save::model::TerrainGrid flat(i32 width, i32 height, f32 level = 0)
    {
        save::model::TerrainGrid g;
        g.width = width;
        g.height = height;
        g.origin_x = -8;
        g.origin_z = 4;
        g.tile_size_x = 4;
        g.tile_size_z = 4;
        save::model::TerrainCell cell;
        cell.corners = { level, level, level, level };
        g.cells.assign(static_cast<usize>(width * height), cell);
        return g;
    }

    u32 count(const TerrainMesh* m, GroundPaint paint, u8 index)
    {
        for (const GroundBatch& b : m->batches)
        {
            if (b.paint == paint && b.index == index)
                return b.count;
        }
        return 0;
    }
} // namespace

TEST_CASE("each tile is two triangles, batched by its surface")
{
    const save::model::TerrainGrid g = flat(3, 2);
    const save::model::WaterLayer water_layer;
    const TerrainMesh m = terrain_mesh(&g, &water_layer);
    CHECK(count(&m, GroundPaint::Surface, 0) == 6 * 6);
    CHECK(m.indices.size() == 6 * 6);
    for (const GroundVertex& v : m.vertices)
        CHECK(v.colour.a == doctest::Approx(1));
    CHECK(m.low.x == doctest::Approx(-8));
    CHECK(m.high.x == doctest::Approx(4));
    CHECK(m.high.z == doctest::Approx(12));
    // Flat ground faces straight up at every vertex.
    CHECK(glm::normalize(m.vertices[0].normal).y == doctest::Approx(1));
    CHECK(glm::normalize(m.vertices[5].normal).y == doctest::Approx(1));
}

TEST_CASE("surfaces fade into each other across the tiles next to them")
{
    // Two tiles side by side: surface 0, then surface 7.
    save::model::TerrainGrid g = flat(2, 1);
    g.cells[1].surface = 7;
    const save::model::WaterLayer water_layer;
    const TerrainMesh m = terrain_mesh(&g, &water_layer);
    // Both tiles touch both surfaces, so each is drawn twice.
    CHECK(count(&m, GroundPaint::Surface, 0) == 2 * 6);
    CHECK(count(&m, GroundPaint::Surface, 7) == 2 * 6);
    REQUIRE(m.batches.at(0).index == 0); // Lowest first

    // The second layer covers half of the first on the shared edge and nothing on the far edges.
    const GroundBatch& top = m.batches.at(1);
    for (u32 i = top.first; i < top.first + top.count; ++i)
    {
        const GroundVertex& v = m.vertices[m.indices[i]];
        if (v.position.x == doctest::Approx(-8))
            CHECK(v.colour.a == doctest::Approx(0));
        else if (v.position.x == doctest::Approx(-4))
            CHECK(v.colour.a == doctest::Approx(0.5f));
        else
            CHECK(v.colour.a == doctest::Approx(1));
    }
    // The first layer is opaque everywhere.
    const GroundBatch& bottom = m.batches.at(0);
    for (u32 i = bottom.first; i < bottom.first + bottom.count; ++i)
        CHECK(m.vertices[m.indices[i]].colour.a == doctest::Approx(1));
}

TEST_CASE("a tile raised above its neighbours gets walls painted with its cliff face")
{
    save::model::TerrainGrid g = flat(3, 3);
    save::model::TerrainCell& middle = g.cells[4];
    middle.corners = { 2, 2, 2, 2 };
    middle.cliff_style = 3;
    const save::model::WaterLayer water_layer;
    const TerrainMesh m = terrain_mesh(&g, &water_layer);
    // Four sides, two triangles each.
    CHECK(count(&m, GroundPaint::Cliff, 3) == 4 * 6);
    CHECK(m.high.y == doctest::Approx(2));
}

TEST_CASE("water covers the triangles of its bodies at their level")
{
    const save::model::TerrainGrid g = flat(2, 2, -1);
    save::model::WaterLayer water;
    water.bodies.push_back({ 0.5f, { { 1, 0, 0, 7 }, { 1, 0, 1, 7 }, { 9, 9, 0, 7 } } });
    const TerrainMesh m = terrain_mesh(&g, &water);
    REQUIRE(m.water.size() == 6); // The tile off the map is left out
    for (const WaterVertex& v : m.water)
    {
        CHECK(v.position.y == doctest::Approx(0.5f));
        CHECK(v.depth == doctest::Approx(1.5f)); // Over ground at -1
    }
    CHECK(m.water[0].position.x == doctest::Approx(-4));
}

TEST_CASE("an area builds only its own tiles, and areas side by side add up to the whole")
{
    save::model::TerrainGrid g = flat(4, 3);
    g.cells[5].corners = { 2, 2, 2, 2 };
    g.cells[5].cliff_style = 3;
    g.cells[6].surface = 7;
    save::model::WaterLayer water;
    water.bodies.push_back({ 0.5f, { { 0, 0, 0, 7 }, { 3, 2, 1, 7 } } });
    const TerrainMesh whole = terrain_mesh(&g, &water);
    const TerrainMesh left = terrain_mesh(&g, &water, { }, TileRect { 0, 0, 2, 3 });
    const TerrainMesh right = terrain_mesh(&g, &water, { }, TileRect { 2, -5, 9, 9 }); // Clipped to the grid
    CHECK(left.indices.size() + right.indices.size() == whole.indices.size());
    CHECK(left.water.size() == 3);
    CHECK(right.water.size() == 3);
    for (const GroundBatch& b : whole.batches)
        CHECK(count(&left, b.paint, b.index) + count(&right, b.paint, b.index) == b.count);
    CHECK(left.high.x == doctest::Approx(0)); // Two tiles of 4 from -8
    CHECK(terrain_mesh(&g, &water, { }, TileRect { 4, 0, 8, 3 }).indices.empty());
}

TEST_CASE("a grid whose cells do not match its size makes nothing")
{
    save::model::TerrainGrid g = flat(2, 2);
    g.cells.pop_back();
    const save::model::WaterLayer water_layer;
    CHECK(terrain_mesh(&g, &water_layer).vertices.empty());
}

TEST_CASE("ground shades smoothly where tiles meet, and sharply at cliffs")
{
    // Flat at 0, a slope up to 4, then flat at `top`.
    // How far up the ground vertices face at grid point x = 0 (where the slope meets the top), z = 4, height
    // y: 1 for flat ground, less on a slope.
    const auto shades_at = [](f32 top, f32 x, f32 y) {
        save::model::TerrainGrid g = flat(3, 1);
        g.cells[1].corners = { 0, 4, 0, 4 };
        g.cells[2].corners = { top, top, top, top };
        const save::model::WaterLayer water_layer;
        const TerrainMesh m = terrain_mesh(&g, &water_layer);
        std::vector<f32> shades;
        for (const GroundBatch& b : m.batches)
        {
            if (b.paint != GroundPaint::Surface)
                continue;
            for (u32 i = b.first; i < b.first + b.count; ++i)
            {
                const GroundVertex& v = m.vertices[m.indices[i]];
                if (v.position.x == doctest::Approx(x) && v.position.y == doctest::Approx(y) && v.position.z == doctest::Approx(4))
                    shades.push_back(glm::normalize(v.normal).y);
            }
        }
        return shades;
    };
    const f32 flat_shade = shades_at(4, -8, 0).front(); // Far corner of the first tile, flat all round

    // Where the slope meets the top, both tiles agree on one shade, a mix of flat and sloped.
    const std::vector<f32> joined = shades_at(4, 0, 4);
    REQUIRE(joined.size() >= 2);
    for (const f32 s : joined)
        CHECK(s == doctest::Approx(joined.front()));
    CHECK(joined.front() != doctest::Approx(flat_shade));

    // With a cliff up to 8, the top keeps its flat shade and the slope does not borrow it.
    const std::vector<f32> top = shades_at(8, 0, 8);
    REQUIRE_FALSE(top.empty());
    CHECK(top.front() == doctest::Approx(flat_shade));
    const std::vector<f32> below = shades_at(8, 0, 4);
    REQUIRE_FALSE(below.empty());
    CHECK(below.front() != doctest::Approx(joined.front()));
}

TEST_CASE("pool water fills each of its squares just under the rim, down to the floor")
{
    const save::model::TerrainGrid g = flat(2, 2, -4);
    const std::vector<save::model::PoolWater> pools { { 1, 0, -5, 2 }, { 7, 7, -5, 2 } };
    const auto water = pool_water(&g, pools);
    REQUIRE(water.size() == 6 * kPoolWaterSteps * kPoolWaterSteps); // The square off the map is left out
    for (const WaterVertex& v : water)
    {
        CHECK(v.position.y == doctest::Approx(-5 + kPoolBrim));
        CHECK(v.depth == doctest::Approx(2 + kPoolBrim));
        CHECK(v.position.x >= g.world_x(1));
        CHECK(v.position.x <= g.world_x(2));
    }
}
