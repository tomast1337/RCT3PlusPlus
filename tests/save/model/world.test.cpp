// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/world.hpp"

#include "core/types.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <doctest/doctest.h>
#include <limits>
#include <string>
#include <vector>

using namespace rct3::save;
using namespace rct3::save::model;

namespace
{

    // ---- Synthetic byte builders ---------------------------------------------------------------------------

    struct Bytes
    {
        std::vector<std::byte> v;
        Bytes& put_u8(u8 x)
        {
            v.push_back(static_cast<std::byte>(x));
            return *this;
        }
        Bytes& put_u16(u16 x)
        {
            return put(&x, 2);
        }
        Bytes& put_u32(u32 x)
        {
            return put(&x, 4);
        }
        Bytes& put_i32(i32 x)
        {
            return put(&x, 4);
        }
        Bytes& put_u64(u64 x)
        {
            return put(&x, 8);
        }
        Bytes& put_f32(f32 x)
        {
            return put(&x, 4);
        }
        Bytes& put(const void* p, usize n)
        {
            const auto* b = static_cast<const std::byte*>(p);
            v.insert(v.end(), b, b + n);
            return *this;
        }
        Bytes& cat(const Bytes* o)
        {
            v.insert(v.end(), o->v.begin(), o->v.end());
            return *this;
        }
        Bytes& name(std::string s)
        {
            put_u16(static_cast<u16>(s.size()));
            for (const char c : s)
                put_u8(static_cast<u8>(c));
            return *this;
        }
        Bytes& blob(const Bytes* payload)
        {
            put_u32(static_cast<u32>(payload->v.size()));
            return cat(payload);
        }
        Bytes& text(std::u16string s)
        {
            Bytes p;
            p.put_u32(0xEFEFEFEFu);
            for (const auto c : s)
                p.put_u16(c);
            return blob(&p);
        }
        [[nodiscard]] std::span<const std::byte> span() const
        {
            return v;
        }
    };

    // A terrain cell in the 24-byte layout. Invented values.
    Bytes& cell24(Bytes* b, f32 h0, f32 h1, f32 h2, f32 h3, u8 surface, u8 cliff, u8 flags)
    {
        b->put_f32(h0).put_f32(h1).put_f32(h2).put_f32(h3).put_u8(surface).put_u8(cliff).put_u8(0).put_u8(0).put_u8(flags).put_u8(0xFF).put_u8(0).put_u8(0);
        return *b;
    }

    Bytes& cell20(Bytes* b, f32 h0, f32 h1, f32 h2, f32 h3, u8 surface, u8 cliff, u8 flag_nibble)
    {
        b->put_f32(h0).put_f32(h1).put_f32(h2).put_f32(h3).put_u8(surface).put_u8(cliff).put_u8(0).put_u8(flag_nibble);
        return *b;
    }

    Bytes terrain_header(i32 w, i32 h, f32 ox = -8, f32 oz = -12, f32 tx = 4, f32 tz = 4)
    {
        Bytes b;
        b.put_u8(static_cast<u8>(w)).put_u8(static_cast<u8>(h)).put_f32(ox).put_f32(oz).put_f32(tx).put_f32(tz);
        return b;
    }

    // A 3x2 terrain with a recognisable height pattern: corner of vertex (x,z) = x + 10 * z.
    Bytes make_terrain_3x2(bool legacy = false)
    {
        Bytes b = terrain_header(3, 2);
        for (i32 row = 0; row < 2; ++row)
        {
            for (i32 col = 0; col < 3; ++col)
            {
                const auto v = [&](i32 dx, i32 dz) { return static_cast<f32>(col + dx + 10 * (row + dz)); };
                const u8 flags = static_cast<u8>(col == 0 ? 0x02 : col == 1 ? 0x05 : 0x40);
                if (legacy)
                    cell20(&b, v(0, 0), v(1, 0), v(0, 1), v(1, 1), static_cast<u8>(col), 1, flags & 0x0f);
                else
                    cell24(&b, v(0, 0), v(1, 0), v(0, 1), v(1, 1), static_cast<u8>(col), 1, flags);
            }
        }
        return b;
    }

    Bytes make_water(i32 w, i32 h, std::vector<std::pair<f32, std::vector<WaterTri>>> bodies)
    {
        Bytes b;
        b.put_u8(static_cast<u8>(w)).put_u8(static_cast<u8>(h)).put_u32(static_cast<u32>(bodies.size()));
        for (const auto& [level, tris] : bodies)
        {
            b.put_f32(level).put_u32(static_cast<u32>(tris.size()));
            for (const auto& t : tris)
                b.put_u8(t.col).put_u8(t.row).put_u8(t.triangle).put_u8(t.mask);
        }
        return b;
    }

    // ---- Synthetic save builder ----------------------------------------------------------------------------

    struct Attr
    {
        std::string name, type;
        u32 size = 0;
        std::vector<Attr> children;
    };

    struct Cls
    {
        std::string name;
        std::vector<Attr> attrs;
    };

    struct Obj
    {
        u32 cls;
        u64 id;
        Bytes payload;
    };

    void write_attr(Bytes* b, Attr a)
    {
        b->name(a.name).name(a.type).put_u32(a.size).put_u32(static_cast<u32>(a.children.size()));
        for (const auto& c : a.children)
            write_attr(b, c);
    }

    std::vector<std::byte> make_save(std::vector<Cls> classes, std::vector<Obj> objects)
    {
        Bytes b;
        b.put_u32(static_cast<u32>(classes.size()));
        for (const auto& c : classes)
        {
            b.name(c.name).put_u32(static_cast<u32>(c.attrs.size()));
            for (const auto& a : c.attrs)
                write_attr(&b, a);
        }
        b.put_u32(static_cast<u32>(objects.size()));
        for (const auto& o : objects)
            b.put_u32(o.cls).put_u64(o.id).cat(&o.payload);
        return b.v;
    }

    // Class indices of the synthetic schema.
    enum : u32
    {
        kTerrain,
        kWater,
        kPathFlying,
        kPathQueue,
        kPathPlain,
        kSurface,
        kScenery,
        kEntry,
        kWeather,
        kSky,
        kTime,
        kCamera,
        kQueueLine,
        kGroundSurface,
        kBin,
        kSign,
        kBench,
        kPool,
        kDesignScenery,
        kWaterfall,
        kEnclosures,
        kFlowerBed,
        kChangingRoom,
        kFenceUpkeep,
        kPhotoSpot,
        kSpeaker,
    };

    Attr u8a(const char* n)
    {
        return { n, "uint8", 1, { } };
    }
    Attr i32a(const char* n)
    {
        return { n, "int32", 4, { } };
    }
    Attr f32a(const char* n)
    {
        return { n, "float32", 4, { } };
    }
    Attr refa(const char* n)
    {
        return { n, "reference", 8, { } };
    }

    Attr colours(const char* n)
    {
        return { n, "struct", 12, { i32a("COL0"), i32a("COL1"), i32a("COL2") } };
    }
    Attr rgb(const char* n)
    {
        return { n, "struct", 12, { f32a("Blue"), f32a("Green"), f32a("Red") } };
    }

    std::vector<Cls> schema(bool with_adjust = true)
    {
        std::vector<Attr> data = { i32a("CORNER"), i32a("DIRECTION"), i32a("HEIGHT") };
        if (with_adjust)
            data.push_back(f32a("HEIGHTADJUST"));
        data.push_back(i32a("POSX"));
        data.push_back(i32a("POSZ"));
        const u32 data_size = with_adjust ? 24 : 20;
        const std::vector<Attr> path_base = { u8a("ColIndex"), u8a("Direction"), u8a("PathType"), u8a("RowIndex"), refa("Surface"), u8a("SurfaceType") };
        auto flying = path_base;
        for (const auto& a : { u8a("SlopeType"), i32a("BaseHeight"), i32a("QuantisedHeight"), refa("SceneryItem") })
            flying.push_back(a);
        auto queue = flying;
        for (const auto& a : { u8a("StartDirection"), u8a("EndDirection"), colours("FenceFlexiColours"), refa("QueueLine"), refa("FenceEntry") })
            queue.push_back(a);
        return {
            { "RCT3Terrain", { { "EngineTerrain", "GE_Terrain", 0, { } }, { "SkirtTrees", "SkirtTrees", 0, { } }, { "BlockingScenery", "BlockingScenery", 0, { } } } },
            { "WaterManager", { { "WaterManager", "WaterManager", 0, { } } } },
            { "PathFlying", flying },
            { "PathQueue", queue },
            { "PathTile", path_base },
            { "PathTypeDatabaseEntry", { { "SystemName", "string", 0, { } } } },
            { "SceneryItem", { { "SceneryItemDataField", "struct", data_size, data }, refa("DATABASEENTRY"), refa("Owner"), colours("FlexiColourField"), i32a("BREAKFLAGS"), { "IsHidden", "bool", 1, { } }, { "BehaviourArray", "array", 0, { refa("BehaviourReference") } }, { "AnimInfoList", "list", 0, { { "AutoLoop", "bool", 1, { } }, i32a("CurrentAnimation"), f32a("CurrentAnimationTime"), { "MarkedForDeletion", "bool", 1, { } } } } } },
            { "SIDDatabaseEntry", { { "SYMBOLNAME", "string", 0, { } }, { "OVERLAYFILENAME", "string", 0, { } } } },
            { "Weather", { i32a("Type"), i32a("ForecastType"), f32a("Temperature"), f32a("ThunderTime"), { "FogSetting", "struct", 24, { rgb("FColourValue"), f32a("Far"), f32a("Near"), f32a("ShadowDamper") } } } },
            { "Sky", { i32a("BackgroundSave") } },
            { "GameTime", { f32a("DayNightTime"), f32a("Time"), f32a("ZeroTime") } },
            { "MainCamera", { { "Or", "orientation", 12, { } }, { "Pos", "vector3", 12, { } } } },
            { "QueueLine", { refa("HeadTile"), i32a("QueueSize"), refa("RideInstance"), i32a("StationIndex") } },
            { "QueueTypeGroundSurface", { colours("Colours"), refa("QueueType") } },
            { "LitterBinBehaviour", { refa("\"SceneryItem\""), f32a("Capacity"), f32a("Contents"), f32a("LastEmptied") } },
            { "SignBehaviour", { refa("\"SceneryItem\""), i32a("SignType"), { "UserText", "string", 0, { } } } },
            { "ParkBenchBehaviour", { refa("\"SceneryItem\"") } },
            { "PoolSegment", { i32a("Col"), i32a("Depth"), { "Prototype", "bool", 1, { } }, i32a("Row"), i32a("SegmentType"), i32a("SurfaceHeight") } },
            { "SceneryItemPlacementSingle", { colours("FlexiColourField"), refa("Owner"), refa("SIDDatabaseEntry"), refa("SceneryItem"), { "SceneryItemDataField", "struct", 20, { i32a("CORNER"), i32a("DIRECTION"), i32a("HEIGHT"), i32a("POSX"), i32a("POSZ") } } } },
            { "WaterfallBody", { { "Dir", "vector3", 12, { } }, { "FlattenTilesArray", "list", 0, { i32a("FlattenTileCol"), i32a("FlattenTileRow"), f32a("HeightArrayItem0"), f32a("HeightArrayItem1"), f32a("HeightArrayItem2"), f32a("HeightArrayItem3") } }, i32a("Flags"), { "HiWaterPos", "vector3", 12, { } }, { "LoWaterPos", "vector3", 12, { } }, i32a("NumFlattenedTiles"), { "StartPosLeft", "vector3", 12, { } }, { "StartPosRight", "vector3", 12, { } } } },
            { "EnclosureManager", { i32a("Cols"), { "Regions", "list", 0, { refa("Entry"), { "Valid", "bool", 1, { } } } }, i32a("Rows"), { "Tiles", "list", 0, { i32a("BrokenState"), i32a("Region") } } } },
            { "WaterableBehaviour", { refa("\"SceneryItem\""), f32a("Capacity"), f32a("CurrentWater") } },
            { "ChangingRoomInstance", { f32a("CleaningFluidLeft"), i32a("CleaningFluidSelected"), i32a("Flags"), i32a("InspectionInterval"), refa("PoolSegment"), { "Prototype", "bool", 1, { } }, refa("Scenery"), i32a("State"), f32a("TimeSinceLastInspection"), i32a("TotalGuests"), i32a("TotalProfit"), f32a("BuildTime"), f32a("Popularity"), f32a("Satisfaction"), { "IntervalData", "list", 0, { i32a("GuestsPerInterval"), i32a("IncomePerInterval"), i32a("LossesPerInterval") } } } },
            { "RegionFI", { i32a("RegionID"), i32a("InspectionInterval"), f32a("LastReliabilityEvaluation"), f32a("TimeSinceLastInspection"), f32a("SecondsSinceLastBreakdown"), i32a("FixableStatus"), i32a("FixableFlags"), f32a("TimeSinceMechanicAssignment"), f32a("TimeSinceLastBreakdown"), f32a("TimeSinceLastBreakdownHandle"), f32a("TimeSinceLastBreakdownRemind"), f32a("RecheckCountdown") } },
            { "VistaPointBehaviour", { refa("\"SceneryItem\""), { "Name", "string", 0, { } } } },
            { "LoudSpeakerBehaviour", { refa("\"SceneryItem\""), { "MusicName", "string", 0, { } }, { "SceneryName", "string", 0, { } }, i32a("ShellSetting"), i32a("State") } },
        };
    }

    Obj terrain_obj(u64 id, const Bytes* blob, Bytes skirt = Bytes().put_u32(0), Bytes blocking = Bytes().put_i32(-1))
    {
        Bytes p;
        p.blob(blob).blob(&skirt).blob(&blocking);
        return { kTerrain, id, p };
    }

    Obj water_obj(u64 id, const Bytes* blob)
    {
        Bytes p;
        p.blob(blob);
        return { kWater, id, p };
    }

    Obj path_obj(u32 cls, u64 id, u8 col, u8 row, u8 kind, u64 scenery = 0, i32 base = -1, i32 quant = 0, u8 slope = 0, u64 fence = 0)
    {
        Bytes p;
        p.put_u8(col).put_u8(255).put_u8(kind).put_u8(row).put_u64(0).put_u8(255);
        if (cls != kPathPlain)
        {
            p.put_u8(slope).put_i32(base).put_i32(quant).put_u64(scenery);
            if (cls == kPathQueue)
                p.put_u8(1).put_u8(2).put_i32(7).put_i32(0).put_i32(0).put_u64(500).put_u64(fence);
        }
        return { cls, id, p };
    }

    Obj scenery_obj(u64 id, i32 col, i32 row, i32 height, u64 def, u64 owner, bool with_adjust = true, u32 behaviours = 0, std::optional<f32> motion = std::nullopt)
    {
        Bytes p;
        p.put_i32(2).put_i32(1).put_i32(height);
        if (with_adjust)
            p.put_f32(0.25f);
        p.put_i32(col).put_i32(row);
        p.put_u64(def).put_u64(owner).put_i32(3).put_i32(1).put_i32(2).put_i32(35).put_u8(0);
        Bytes list;
        list.put_u32(behaviours);
        for (u32 i = 0; i < behaviours; ++i)
            list.put_u64(900 + i);
        p.blob(&list);
        Bytes motions;
        motions.put_u32(motion ? 1 : 0);
        if (motion)
            motions.put_u8(1).put_i32(0).put_f32(*motion).put_u8(0);
        p.blob(&motions);
        return { kScenery, id, p };
    }

    Obj entry_obj(u64 id, std::u16string symbol, std::u16string overlay = u"Scenery/Trees")
    {
        Bytes p;
        p.text(symbol);
        p.text(overlay);
        return { kEntry, id, p };
    }

    struct Loaded
    {
        std::vector<std::byte> bytes;
        SaveFile file;
        std::expected<WorldModel, Error> world = std::unexpected(Error::Truncated);
    };

    std::unique_ptr<Loaded> load(std::vector<Cls> classes, std::vector<Obj> objects)
    {
        auto l = std::make_unique<Loaded>();
        l->bytes = make_save(classes, objects);
        auto f = read_save(l->bytes, { .verify_checksum = false });
        REQUIRE(f);
        l->file = std::move(*f);
        const ObjectIndex index(&l->file);
        l->world = load_world(&l->file, &index);
        return l;
    }

} // namespace

// ---- Terrain -------------------------------------------------------------------------------------------

TEST_CASE("terrain: 24-byte cells decode in row-major order")
{
    const auto blob = make_terrain_3x2();
    const auto g = decode_terrain(blob.span());
    REQUIRE(g);
    CHECK(g->width == 3);
    CHECK(g->height == 2);
    CHECK(g->origin_x == -8.0f);
    CHECK(g->origin_z == -12.0f);
    CHECK(g->tile_size_x == 4.0f);
    CHECK(g->layout == TerrainCellLayout::Cell24);
    CHECK(g->trailing_bytes == 0);
    REQUIRE(g->cells.size() == 6);

    // cell (col 2, row 1): corners are the vertices (2,1) (3,1) (2,2) (3,2)
    const auto& c = g->at(2, 1);
    CHECK(c.corners[0] == 12.0f);
    CHECK(c.corners[1] == 13.0f);
    CHECK(c.corners[2] == 22.0f);
    CHECK(c.corners[3] == 23.0f);
    CHECK(c.surface == 2);
    CHECK(c.cliff_style == 1);
    CHECK(c.min_height() == 12.0f);
    CHECK(c.max_height() == 23.0f);
    CHECK(g->at(0, 0).surface == 0);
    CHECK(g->at(1, 0).corners[0] == 1.0f);  // moving one column increases the first corner by one
    CHECK(g->at(0, 1).corners[0] == 10.0f); // moving one row by ten

    CHECK(g->world_x(2) == 0.0f);
    CHECK(g->world_z(1) == -8.0f);
    CHECK(g->contains(2, 1));
    CHECK_FALSE(g->contains(3, 0));
    CHECK_FALSE(g->contains(0, -1));
}

TEST_CASE("terrain: flag bits and ownership")
{
    const auto g = decode_terrain(make_terrain_3x2().span());
    REQUIRE(g);
    CHECK(g->at(0, 0).has(TileFlag::Owned));
    CHECK_FALSE(g->at(0, 0).has(TileFlag::ForSale));
    CHECK(g->at(0, 0).ownership() == Ownership::Owned);
    CHECK(g->at(1, 0).ownership() == Ownership::ForSaleRights);
    CHECK(g->at(2, 0).ownership() == Ownership::Locked);

    TerrainCell c;
    CHECK(c.ownership() == Ownership::Unowned);
    c.flags = 0x06;
    CHECK(c.ownership() == Ownership::OwnedRights);
    c.flags = 0x22; // owned plus the transient entrance bit
    CHECK(c.ownership() == Ownership::Owned);
    CHECK(c.has(TileFlag::EntranceFront));
    c.flags = 0x01;
    CHECK(c.ownership() == Ownership::ForSale);
    c.flags = 0x80; // unknown bit survives but means nothing
    CHECK(c.ownership() == Ownership::Unowned);
}

TEST_CASE("terrain: 20-byte legacy cells")
{
    const auto blob = make_terrain_3x2(true);
    CHECK(blob.v.size() == 18 + 6 * 20);
    const auto g = decode_terrain(blob.span());
    REQUIRE(g);
    CHECK(g->layout == TerrainCellLayout::Cell20);
    CHECK(g->at(2, 1).corners[3] == 23.0f);
    CHECK(g->at(1, 1).surface == 1);
    CHECK(g->at(0, 0).flags == 0x02);
    CHECK(g->at(1, 0).flags == 0x05);
    CHECK(g->at(2, 0).flags == 0x00); // 0x40 does not fit the legacy nibble
}

TEST_CASE("terrain: a few unused trailing bytes are tolerated and counted")
{
    auto blob = make_terrain_3x2();
    for (i32 i = 0; i < 8; ++i)
        blob.put_u8(0xAA);
    const auto g = decode_terrain(blob.span());
    REQUIRE(g);
    CHECK(g->trailing_bytes == 8);
    blob.put_u8(0);
    CHECK(decode_terrain(blob.span()).error() == Error::ImplausibleCount);
}

TEST_CASE("terrain: wrong sizes and hostile headers are errors")
{
    SUBCASE("shorter than the header")
    {
        const Bytes b = Bytes().put_u8(3).put_u8(3);
        CHECK(decode_terrain(b.span()).error() == Error::Truncated);
        CHECK(decode_terrain({ }).error() == Error::Truncated);
    }
    SUBCASE("cells cut short")
    {
        auto blob = make_terrain_3x2();
        blob.v.pop_back();
        CHECK(decode_terrain(blob.span()).error() == Error::Truncated);
        blob.v.resize(18 + 6 * 20 - 1);
        CHECK(decode_terrain(blob.span()).error() == Error::Truncated);
    }
    SUBCASE("oversized dimensions with a tiny blob do not allocate")
    {
        const Bytes b = terrain_header(255, 255);
        const auto r = decode_terrain(b.span());
        REQUIRE_FALSE(r);
        CHECK(r.error() == Error::Truncated);
    }
    SUBCASE("a size that fits neither layout")
    {
        Bytes b = terrain_header(2, 2);
        for (i32 i = 0; i < 4 * 24 + 9; ++i)
            b.put_u8(0); // more than one layout plus slack
        CHECK(decode_terrain(b.span()).error() == Error::ImplausibleCount);
    }
    SUBCASE("zero dimension")
    {
        CHECK(decode_terrain(terrain_header(0, 4).span()).error() == Error::ImplausibleCount);
        CHECK(decode_terrain(terrain_header(4, 0).span()).error() == Error::ImplausibleCount);
    }
    SUBCASE("tile size must be positive and finite")
    {
        const f32 nan = std::numeric_limits<f32>::quiet_NaN();
        Bytes a = terrain_header(1, 1, 0, 0, 0.0f, 4.0f);
        cell24(&a, 0, 0, 0, 0, 0, 0, 0);
        CHECK(decode_terrain(a.span()).error() == Error::BadHeader);
        Bytes b = terrain_header(1, 1, nan, 0, 4.0f, 4.0f);
        cell24(&b, 0, 0, 0, 0, 0, 0, 0);
        CHECK(decode_terrain(b.span()).error() == Error::BadHeader);
    }
    SUBCASE("full-size map decodes")
    {
        Bytes b = terrain_header(255, 255);
        b.v.resize(18 + 255u * 255u * 24u);
        const auto g = decode_terrain(b.span());
        REQUIRE(g);
        CHECK(g->cells.size() == kMaxTerrainCells);
    }
}

TEST_CASE("terrain: height queries follow the triangle split")
{
    const auto g = decode_terrain(make_terrain_3x2().span());
    REQUIRE(g);
    // Origin (-8,-12), tile 4. The first tile spans x -8..-4, z -12..-8 with corners 0,1,10,11.
    CHECK(*g->height_at(-8, -12) == doctest::Approx(0.0f));
    CHECK(*g->height_at(-4, -12) == doctest::Approx(1.0f));
    CHECK(*g->height_at(-8, -8) == doctest::Approx(10.0f));
    CHECK(*g->height_at(-4, -8) == doctest::Approx(11.0f));
    CHECK(*g->height_at(-6, -10) == doctest::Approx(5.5f));
    // The surface in this test is planar, so both interpolations agree.
    CHECK(*g->height_bilinear_at(-5, -11) == doctest::Approx(*g->height_at(-5, -11)));
    CHECK(*g->height_at(-5, -11) == doctest::Approx(0.75f + 2.5f));
    // The far edge of the map is inside, anything beyond is not.
    CHECK(g->height_at(4, -4).has_value());
    CHECK_FALSE(g->height_at(4.1f, 0).has_value());
    CHECK_FALSE(g->height_at(-8.1f, 0).has_value());
    CHECK_FALSE(g->height_at(0, std::numeric_limits<f32>::quiet_NaN()).has_value());
    CHECK_FALSE(TerrainGrid { }.height_at(0, 0).has_value());
}

TEST_CASE("terrain: the two interpolations differ on a warped tile")
{
    Bytes b = terrain_header(1, 1, 0, 0, 1, 1);
    cell24(&b, 0, 0, 0, 4, 0, 0, 0);
    const auto g = decode_terrain(b.span());
    REQUIRE(g);
    // Centre of the tile: bilinear averages all four corners, the triangle split lies on the 1-2 diagonal.
    CHECK(*g->height_bilinear_at(0.5f, 0.5f) == doctest::Approx(1.0f));
    CHECK(*g->height_at(0.5f, 0.5f) == doctest::Approx(0.0f));
}

// ---- Water ---------------------------------------------------------------------------------------------

TEST_CASE("water: bodies decode and re-encode")
{
    const auto blob = make_water(3, 2, { { 2.5f, { { 0, 0, 0, 7 }, { 0, 0, 1, 1 } } }, { -1.0f, { { 2, 1, 1, 3 } } } });
    const auto w = decode_water(blob.span());
    REQUIRE(w);
    CHECK(w->width == 3);
    CHECK(w->height == 2);
    REQUIRE(w->bodies.size() == 2);
    CHECK(w->bodies[0].level == 2.5f);
    REQUIRE(w->bodies[0].tris.size() == 2);
    CHECK(w->bodies[0].tris[1].triangle == 1);
    CHECK(w->bodies[0].tris[1].mask == 1);
    CHECK(w->bodies[1].tris[0].col == 2);
    CHECK(w->bodies[1].tris[0].row == 1);
    CHECK(w->triangle_count() == 3);
}

TEST_CASE("water: an empty layer is valid")
{
    const auto blob = make_water(128, 128, { });
    CHECK(blob.v.size() == 6);
    const auto w = decode_water(blob.span());
    REQUIRE(w);
    CHECK(w->bodies.empty());
}

TEST_CASE("water: framing errors")
{
    SUBCASE("too short")
    {
        const Bytes b = Bytes().put_u8(1).put_u8(1).put_u16(0);
        CHECK(decode_water(b.span()).error() == Error::Truncated);
    }
    SUBCASE("hostile body count")
    {
        const Bytes b = Bytes().put_u8(1).put_u8(1).put_u32(0xFFFFFFFFu);
        CHECK(decode_water(b.span()).error() == Error::ImplausibleCount);
    }
    SUBCASE("hostile triangle count")
    {
        const Bytes b = Bytes().put_u8(1).put_u8(1).put_u32(1).put_f32(0).put_u32(0x7FFFFFFFu).put_u32(0);
        CHECK(decode_water(b.span()).error() == Error::ImplausibleCount);
    }
    SUBCASE("a body that is cut short")
    {
        auto blob = make_water(2, 2, { { 0.0f, { { 0, 0, 0, 1 }, { 1, 0, 0, 1 } } } });
        blob.v.resize(blob.v.size() - 2);
        CHECK_FALSE(decode_water(blob.span()));
    }
    SUBCASE("trailing bytes")
    {
        auto blob = make_water(2, 2, { });
        blob.put_u8(0);
        CHECK(decode_water(blob.span()).error() == Error::TrailingData);
    }
    SUBCASE("count promises more bodies than there are")
    {
        const Bytes b = Bytes().put_u8(1).put_u8(1).put_u32(3).put_f32(0).put_u32(0);
        CHECK_FALSE(decode_water(b.span()));
    }
}

TEST_CASE("water: submerged masks are recomputed from corner heights")
{
    const auto g = decode_terrain(make_terrain_3x2().span());
    REQUIRE(g);
    // Tile (0,0) corners are 0, 1, 10, 11.
    CHECK(*expected_water_mask(&*g, 0.5f, { 0, 0 }, 0) == 0b001); // only corner 0 below
    CHECK(*expected_water_mask(&*g, 1.0f, { 0, 0 }, 0) == 0b001); // strictly below: corner 1 is equal
    CHECK(*expected_water_mask(&*g, 1.5f, { 0, 0 }, 0) == 0b011);
    CHECK(*expected_water_mask(&*g, 100.0f, { 0, 0 }, 0) == 0b111);
    // Triangle 1 uses corners 3, 2, 1 in that order: heights 11, 10, 1.
    CHECK(*expected_water_mask(&*g, 5.0f, { 0, 0 }, 1) == 0b100);
    CHECK(*expected_water_mask(&*g, 10.5f, { 0, 0 }, 1) == 0b110);
    CHECK_FALSE(expected_water_mask(&*g, 0, { 3, 0 }, 0).has_value());
    CHECK_FALSE(expected_water_mask(&*g, 0, { 0, 0 }, 2).has_value());
}

// ---- Skirt trees ---------------------------------------------------------------------------------------

TEST_CASE("skirt trees")
{
    SUBCASE("none")
    {
        const auto t = decode_skirt_trees(Bytes().put_u32(0).span());
        REQUIRE(t);
        CHECK(t->empty());
    }
    SUBCASE("two entries")
    {
        Bytes b;
        b.put_u32(2).put_u64(77).put_f32(1).put_f32(2).put_f32(3).put_u64(78).put_f32(-4).put_f32(5).put_f32(-6);
        const auto t = decode_skirt_trees(b.span());
        REQUIRE(t);
        REQUIRE(t->size() == 2);
        CHECK((*t)[0].scenery_ref == 77);
        CHECK((*t)[1].position.z == -6.0f);
    }
    SUBCASE("hostile count")
    {
        CHECK(decode_skirt_trees(Bytes().put_u32(0xFFFFFFFFu).span()).error() == Error::ImplausibleCount);
    }
    SUBCASE("length mismatches")
    {
        CHECK(decode_skirt_trees(Bytes().put_u8(0).span()).error() == Error::Truncated);
        CHECK(decode_skirt_trees(Bytes().put_u32(0).put_u8(1).span()).error() == Error::TrailingData);
        Bytes b;
        b.put_u32(1).put_u64(1).put_f32(0).put_f32(0);
        CHECK_FALSE(decode_skirt_trees(b.span()));
    }
}

// ---- Loader --------------------------------------------------------------------------------------------

TEST_CASE("load_world: a complete synthetic save")
{
    Bytes skirt;
    skirt.put_u32(1).put_u64(300).put_f32(-50).put_f32(1).put_f32(60);

    Bytes weather;
    weather.put_i32(3).put_i32(9).put_f32(21.5f).put_f32(4).put_f32(0.1f).put_f32(0.2f).put_f32(0.3f).put_f32(6000).put_f32(4000).put_f32(0.5f);
    Bytes time;
    time.put_f32(0.4f).put_f32(120).put_f32(100);
    Bytes camera;
    camera.put_f32(0.1f).put_f32(0.2f).put_f32(0.3f).put_f32(10).put_f32(20).put_f32(30);

    Bytes surface;
    surface.text(u"Style_A");
    Bytes queue_line;
    queue_line.put_u64(210).put_i32(5).put_u64(0).put_i32(2);

    const auto water = make_water(3, 2, { { 2.5f, { { 0, 0, 0, 0b011 }, { 1, 0, 0, 0b011 } } } });
    const auto bytes = make_terrain_3x2();
    const auto l = load(
        schema(),
        {
            terrain_obj(1, &bytes, skirt),
            water_obj(2, &water),
            { kSurface, 60, surface },
            { kPathPlain, 200, path_obj(kPathPlain, 200, 1, 0, 0).payload },
            path_obj(kPathFlying, 201, 2, 1, 1, 400, -1, 4, 1),
            path_obj(kPathQueue, 210, 0, 1, 2, 0, 12, 0, 3, 70),
            { kQueueLine, 500, queue_line },
            entry_obj(70, u"Tree_01"),
            scenery_obj(300, 1, 1, 6, 70, 300, true, 2, 2.5f),
            scenery_obj(400, 2, 1, -32768, 70, 300),
            { kWeather, 3, weather },
            { kSky, 4, Bytes().put_i32(5) },
            { kTime, 5, time },
            { kCamera, 6, camera },
        });
    REQUIRE(l->world);
    const WorldModel& w = *l->world;
    CHECK(w.issues.empty());

    CHECK(w.terrain.width == 3);
    REQUIRE(w.blocking_scenery.size() == 4);
    REQUIRE(w.skirt_trees.size() == 1);
    CHECK(w.skirt_trees[0].position.x == -50.0f);
    CHECK(w.skirt_trees[0].symbol == "Tree_01"); // resolved through the placed object it names

    CHECK(w.water.bodies.size() == 1);
    CHECK(w.water.triangle_count() == 2);

    REQUIRE(w.paths.size() == 3);
    const auto& plain = w.paths[0];
    CHECK(plain.kind == PathKind::Ground);
    CHECK(plain.col == 1);
    CHECK(plain.direction == kNoDirection);
    CHECK_FALSE(plain.elevation.has_value());
    CHECK_FALSE(plain.queue.has_value());
    const auto& fly = w.paths[1];
    CHECK(fly.kind == PathKind::Flying);
    REQUIRE(fly.elevation.has_value());
    CHECK(fly.elevation->slope == 1);
    CHECK_FALSE(fly.elevation->base_height.has_value()); // -1 is the unset marker
    CHECK(fly.elevation->quantised_height == 4);
    CHECK(fly.elevation->scenery_ref == 400);
    const auto& q = w.paths[2];
    CHECK(q.kind == PathKind::Queue);
    REQUIRE(q.elevation.has_value());
    CHECK(q.elevation->base_height == 12);
    REQUIRE(q.queue.has_value());
    CHECK(q.queue->start_direction == 1);
    CHECK(q.queue->end_direction == 2);
    CHECK(q.queue->fence_colours[0] == 7);
    CHECK(q.queue->queue_line_ref == 500);
    CHECK(q.queue->fence_ref == 70);
    CHECK(q.queue->fence_symbol == "Tree_01");
    CHECK(q.queue->fence_overlay == "Scenery/Trees");

    REQUIRE(w.queue_lines.size() == 1);
    CHECK(w.queue_lines[0].head_ref == 210);
    CHECK(w.queue_lines[0].length == 5);
    CHECK(w.queue_lines[0].station_index == 2);

    REQUIRE(w.objects.size() == 2);
    const auto& o = w.objects[0];
    CHECK(o.id == 300);
    CHECK(o.symbol == "Tree_01");
    CHECK(o.overlay == "Scenery/Trees");
    CHECK(o.col == 1);
    CHECK(o.row == 1);
    CHECK(o.base_height == 6);
    CHECK(o.rotation == 1);
    CHECK(o.quadrant == 2);
    REQUIRE(o.height_adjust.has_value());
    CHECK(*o.height_adjust == 0.25f);
    CHECK(o.free_standing());
    CHECK(o.colours[0] == 3);
    CHECK(o.colours[2] == 2);
    CHECK(o.break_flags == 35);
    CHECK(o.behaviour_count == 2);
    CHECK(o.motion_time.value == 2.5f);
    CHECK(w.objects[1].motion_time.value == 0.0f); // nothing playing
    CHECK_FALSE(o.hidden);
    CHECK_FALSE(w.objects[1].base_height.has_value()); // sentinel
    CHECK_FALSE(w.objects[1].free_standing());

    REQUIRE(w.weather.has_value());
    CHECK(w.weather->type == WeatherType::LightRain);
    CHECK(w.weather->forecast == WeatherType::Unknown); // 9 is outside the known range
    CHECK(w.weather->raw_forecast == 9);
    CHECK(w.weather->temperature.value == 21.5f);
    REQUIRE(w.weather->thunder_time.has_value());
    REQUIRE(w.weather->fog.has_value());
    CHECK(w.weather->fog->colour.r == 0.3f); // stored blue, green, red
    CHECK(w.weather->fog->colour.b == 0.1f);
    CHECK(w.weather->fog->far == 6000.0f);
    CHECK_FALSE(w.weather->cloud_colours.has_value());
    CHECK(w.sky_background == 5);
    REQUIRE(w.time.has_value());
    CHECK(w.time->day_fraction == 0.4f);
    CHECK(w.time->time_origin.value == 100.0f);
    CHECK_FALSE(w.time->day_night_mode.has_value());
    REQUIRE(w.camera.has_value());
    CHECK(w.camera->orientation.x == 0.1f);
    CHECK(w.camera->position.z == 30.0f);
}

TEST_CASE("load_world: surface style names resolve")
{
    Bytes surface;
    surface.text(u"Style_A");
    Bytes p;
    p.put_u8(0).put_u8(0).put_u8(0).put_u8(0).put_u64(60).put_u8(0);
    const auto bytes = make_terrain_3x2();
    const auto l = load(schema(), { terrain_obj(1, &bytes), { kSurface, 60, surface }, { kPathPlain, 9, p } });
    REQUIRE(l->world);
    REQUIRE(l->world->paths.size() == 1);
    CHECK(l->world->paths[0].surface_ref == 60);
    CHECK(l->world->paths[0].surface_name == "Style_A");
    CHECK_FALSE(l->world->paths[0].surface_colours.has_value());
}

TEST_CASE("load_world: a queue's ground surface names its style through the queue type, and keeps its colours")
{
    Bytes style;
    style.text(u"Queue_A");
    Bytes ground;
    ground.put_i32(20).put_i32(1).put_i32(5).put_u64(61);
    Bytes p;
    p.put_u8(0).put_u8(0).put_u8(0).put_u8(0).put_u64(60).put_u8(0);
    const auto bytes = make_terrain_3x2();
    const auto l = load(schema(), { terrain_obj(1, &bytes), { kSurface, 61, style }, { kGroundSurface, 60, ground }, { kPathPlain, 9, p } });
    REQUIRE(l->world);
    REQUIRE(l->world->paths.size() == 1);
    CHECK(l->world->paths[0].surface_name == "Queue_A");
    REQUIRE(l->world->paths[0].surface_colours.has_value());
    CHECK(*l->world->paths[0].surface_colours == std::array<i32, 3> { 20, 1, 5 });
}

TEST_CASE("load_world: older scenery layout without a height adjust")
{
    const auto bytes = make_terrain_3x2();
    const auto l = load(schema(false), { terrain_obj(1, &bytes), entry_obj(70, u"Bench"), scenery_obj(300, 0, 0, 3, 70, 300, false) });
    REQUIRE(l->world);
    REQUIRE(l->world->objects.size() == 1);
    CHECK_FALSE(l->world->objects[0].height_adjust.has_value());
    CHECK(l->world->objects[0].base_height == 3);
    CHECK(l->world->objects[0].symbol == "Bench");
}

TEST_CASE("load_world: photo spots and loudspeakers keep their names, and a speaker its music, volume and switch")
{
    const auto bytes = make_terrain_3x2();
    const auto l = load(
        schema(),
        {
            terrain_obj(1, &bytes),
            scenery_obj(300, 0, 0, 3, 0, 300),
            scenery_obj(301, 1, 0, 3, 0, 301),
            { kPhotoSpot, 400, Bytes().put_u64(300).text(u"Lakeside") },
            { kSpeaker, 401, Bytes().put_u64(301).text(u"Tea Party.wma").text(u"%ME% 2").put_i32(1).put_i32(1) },
        });
    REQUIRE(l->world);
    REQUIRE(l->world->item_setups.size() == 2);
    CHECK(l->world->item_setups[0].object_ref == 300);
    CHECK(l->world->item_setups[0].name == "Lakeside");
    CHECK(l->world->item_setups[1].object_ref == 301);
    CHECK(l->world->item_setups[1].name == "%ME% 2");
    CHECK(l->world->item_setups[1].music == "Tea Party.wma");
    CHECK(l->world->item_setups[1].volume == 1);
    CHECK_FALSE(l->world->item_setups[1].playing);
    // A photo spot is still a place guests stop at.
    REQUIRE(l->world->use_points.size() == 1);
    CHECK(l->world->use_points[0].object_ref == 300);
}

TEST_CASE("load_world: litter bins and signs keep the object they belong to")
{
    const auto bytes = make_terrain_3x2();
    const auto l = load(
        schema(),
        {
            terrain_obj(1, &bytes),
            scenery_obj(300, 0, 0, 3, 0, 300),
            scenery_obj(301, 1, 0, 3, 0, 301),
            { kBin, 400, Bytes().put_u64(300).put_f32(2.0f).put_f32(0.5f).put_f32(-1.0f) },
            { kBin, 401, Bytes().put_u64(301).put_f32(2.0f).put_f32(0.0f).put_f32(1234.5f) },
            { kSign, 402, Bytes().put_u64(301).put_i32(0).text(u"Welcome") },
            { kBench, 403, Bytes().put_u64(300) },
        });
    REQUIRE(l->world);
    REQUIRE(l->world->bins.size() == 2);
    CHECK(l->world->bins[0].object_ref == 300);
    CHECK(l->world->bins[0].capacity == 2.0f);
    CHECK(l->world->bins[0].contents == 0.5f);
    CHECK_FALSE(l->world->bins[0].last_emptied); // Never emptied
    CHECK(l->world->bins[1].last_emptied == 1234.5f);
    REQUIRE(l->world->signs.size() == 1);
    CHECK(l->world->signs[0].object_ref == 301);
    CHECK(l->world->signs[0].text == "Welcome");
    CHECK(l->world->benches == std::vector<u64> { 300 });
}

TEST_CASE("load_world: flower beds keep their object and the water they hold")
{
    const auto bytes = make_terrain_3x2();
    const auto l = load(
        schema(),
        {
            terrain_obj(1, &bytes),
            scenery_obj(300, 0, 0, 3, 0, 300),
            scenery_obj(301, 1, 0, 3, 0, 301),
            { kFlowerBed, 400, Bytes().put_u64(300).put_f32(50.0f).put_f32(12.5f) },
            { kFlowerBed, 401, Bytes().put_u64(301).put_f32(50.0f).put_f32(-1.0f) },
        });
    REQUIRE(l->world);
    REQUIRE(l->world->flower_beds.size() == 2);
    CHECK(l->world->flower_beds[0].object_ref == 300);
    CHECK(l->world->flower_beds[0].water == 12.5f);
    CHECK(l->world->flower_beds[1].water < 0); // Never watered
}

TEST_CASE("load_world: a saved design's scenery is read as placed objects")
{
    // Colours, owner, definition, no scenery item, then corner, direction, height, column and row.
    const Obj door { kDesignScenery, 310, Bytes().put_i32(2).put_i32(0).put_i32(1).put_u64(200).put_u64(70).put_u64(0).put_i32(1).put_i32(3).put_i32(4).put_i32(12).put_i32(9) };
    const auto l = load(schema(), { entry_obj(70, u"Gate", u"Style/Plain"), door });
    REQUIRE(l->world);
    REQUIRE(l->world->objects.size() == 1);
    const PlacedObject& o = l->world->objects[0];
    CHECK(o.symbol == "Gate");
    CHECK(o.col == 12);
    CHECK(o.row == 9);
    CHECK(o.base_height == 4);
    CHECK(o.rotation == 3);
    CHECK(o.owner_ref == 200);
    CHECK(o.colours == std::array { 2, 0, 1 });
}

TEST_CASE("load_world: dangling references resolve to nothing, not errors")
{
    const auto bytes = make_terrain_3x2();
    const auto l = load(schema(), { terrain_obj(1, &bytes, Bytes().put_u32(1).put_u64(999).put_f32(0).put_f32(0).put_f32(0)), scenery_obj(300, 0, 0, 3, 12345, 54321) });
    REQUIRE(l->world);
    CHECK(l->world->objects[0].symbol.empty());
    CHECK(l->world->objects[0].definition_ref == 12345);
    CHECK_FALSE(l->world->objects[0].free_standing());
    CHECK(l->world->skirt_trees[0].symbol.empty());
}

TEST_CASE("load_world: no terrain object is an issue, not an error")
{
    const auto l = load(schema(), { { kSky, 4, Bytes().put_i32(1) } });
    REQUIRE(l->world);
    CHECK(l->world->terrain.empty());
    CHECK(l->world->issue_count(WorldIssueKind::MissingTerrain) == 1);
    CHECK(l->world->sky_background == 1);
}

TEST_CASE("load_world: malformed blobs leave their part empty and are reported")
{
    auto bad = make_terrain_3x2();
    bad.v.resize(bad.v.size() - 5);
    const auto l = load(schema(), { terrain_obj(1, &bad, Bytes().put_u32(50)), water_obj(2, &Bytes().put_u8(1)) });
    REQUIRE(l->world);
    CHECK(l->world->terrain.empty());
    CHECK(l->world->water.bodies.empty());
    CHECK(l->world->skirt_trees.empty());
    CHECK(l->world->issue_count(WorldIssueKind::BadTerrainBlob) == 1);
    CHECK(l->world->issue_count(WorldIssueKind::BadWaterBlob) == 1);
    CHECK(l->world->issue_count(WorldIssueKind::BadSkirtBlob) == 1);
    CHECK(l->world->issue_count(WorldIssueKind::MissingTerrain) == 0);
}

TEST_CASE("load_world: consistency findings")
{
    const auto bytes = make_terrain_3x2();
    // Layer written for a different map size, an out-of-range tile, a bad triangle and a wrong mask.
    const auto water = make_water(4, 2, { { 0.5f, { { 0, 0, 0, 0b001 }, { 7, 7, 0, 1 }, { 0, 0, 2, 1 }, { 1, 0, 0, 0b111 } } } });
    const auto l = load(
        schema(),
        {
            terrain_obj(1, &bytes),
            water_obj(2, &water),
            path_obj(kPathFlying, 201, 2, 1, 1, 400),   // scenery on another tile
            path_obj(kPathFlying, 202, 0, 0, 1, 12345), // scenery link not found
            path_obj(kPathFlying, 203, 9, 9, 1),        // outside the map
            path_obj(kPathFlying, 204, 0, 0, 0),        // class says flying, kind byte says ground
            path_obj(kPathQueue, 205, 0, 0, 2, 777),    // queue links are not checked
            scenery_obj(400, 0, 0, 1, 70, 400),
            scenery_obj(401, 50, 0, 1, 70, 401), // outside the map
            { kSky, 10, Bytes().put_i32(1) },
            { kSky, 11, Bytes().put_i32(2) }, // second singleton
        });
    REQUIRE(l->world);
    const WorldModel& w = *l->world;
    CHECK(w.issue_count(WorldIssueKind::WaterSizeMismatch) == 1);
    CHECK(w.issue_count(WorldIssueKind::WaterTileOutOfRange) == 1);
    CHECK(w.issue_count(WorldIssueKind::WaterBadTriangle) == 1);
    CHECK(w.issue_count(WorldIssueKind::WaterMaskMismatch) == 1);
    CHECK(w.issue_count(WorldIssueKind::PathSceneryMismatch) == 1);
    CHECK(w.issue_count(WorldIssueKind::PathSceneryDangling) == 1);
    CHECK(w.issue_count(WorldIssueKind::PathTileOutOfRange) == 1);
    CHECK(w.issue_count(WorldIssueKind::PathKindMismatch) == 1);
    CHECK(w.issue_count(WorldIssueKind::ObjectOutOfRange) == 1);
    CHECK(w.issue_count(WorldIssueKind::DuplicateSingleton) == 1);
    CHECK(w.sky_background == 1); // the first one wins
    for (const auto& i : w.issues)
        CHECK(i.count >= 1);
}

TEST_CASE("load_world: non-finite heights are reported")
{
    Bytes b = terrain_header(1, 1, 0, 0, 1, 1);
    cell24(&b, std::numeric_limits<f32>::quiet_NaN(), 0, 0, 0, 0, 0, 0);
    const auto l = load(schema(), { terrain_obj(1, &b) });
    REQUIRE(l->world);
    CHECK(l->world->issue_count(WorldIssueKind::NonFiniteHeight) == 1);
}

TEST_CASE("load_world: an attribute of the wrong type is ignored, not fatal")
{
    // Weather with a Type attribute declared as a string: reads as zero rather than failing.
    auto classes = schema();
    classes[kWeather] = { "Weather", { { "Type", "string", 0, { } } } };
    Bytes p;
    p.text(u"x");
    const auto bytes = make_terrain_3x2();
    const auto l = load(classes, { terrain_obj(1, &bytes), { kWeather, 3, p } });
    REQUIRE(l->world);
    REQUIRE(l->world->weather.has_value());
    CHECK(l->world->weather->raw_type == 0);
    CHECK(l->world->weather->type == WeatherType::Sunny);
}

TEST_CASE("enum names")
{
    CHECK(std::string(to_string(WeatherType::Snowstorm)) == "snowstorm");
    CHECK(weather_type_from(-3) == WeatherType::Unknown);
    CHECK(weather_type_from(6) == WeatherType::Snowstorm);
    CHECK(std::string(to_string(PathKind::Queue)) == "queue");
    CHECK(std::string(to_string(Ownership::Locked)) == "locked");
}

TEST_CASE("load_world: the pool squares that hold water, at their surface and depth")
{
    const auto pool = [](u64 id, i32 col, i32 row, i32 type, bool prototype) { return Obj { kPool, id, Bytes().put_i32(col).put_i32(2).put_u8(prototype ? 1 : 0).put_i32(row).put_i32(type).put_i32(-5) }; };
    const auto bytes = make_terrain_3x2();
    const auto l = load(schema(), { terrain_obj(1, &bytes), pool(500, 1, 0, 0, false), pool(501, 2, 1, 0, false), pool(502, 0, 0, 1, false), pool(503, 0, 1, 0, true) });
    REQUIRE(l->world);
    REQUIRE(l->world->pool_water.size() == 2);
    CHECK(l->world->pool_water[0].col == 1);
    CHECK(l->world->pool_water[0].row == 0);
    CHECK(l->world->pool_water[0].surface == -5);
    CHECK(l->world->pool_water[0].depth == 2);
    CHECK(l->world->pool_water[1].col == 2);
}

TEST_CASE("load_world: changing rooms, with how each has run")
{
    const auto room = [](u64 id, f32 fluid_left, i32 flags, i32 every, f32 since, i32 guests, i32 takings) {
        Bytes intervals;
        intervals.put_u32(2).put_i32(7).put_i32(700).put_i32(0).put_i32(3).put_i32(300).put_i32(15);
        Bytes p;
        p.put_f32(fluid_left).put_i32(1).put_i32(flags).put_i32(every).put_u64(500).put_u8(0).put_u64(90).put_i32(2).put_f32(since).put_i32(guests).put_i32(takings).put_f32(2500).put_f32(76).put_f32(53);
        p.blob(&intervals);
        return Obj { kChangingRoom, id, p };
    };
    const auto bytes = make_terrain_3x2();
    const auto l = load(schema(), { terrain_obj(1, &bytes), room(700, 0.75f, 2, 0, 120.5f, 40, 4000), room(701, 1, 2 | 4, 2, -1, 0, 0) });
    REQUIRE(l->world);
    REQUIRE(l->world->changing_rooms.size() == 2);
    const auto& used = l->world->changing_rooms[0];
    CHECK(used.object_ref == 90);
    CHECK(used.segment == 500);
    CHECK(used.open);
    CHECK(used.fluid == 1);
    CHECK(used.guests == 40);
    CHECK(used.takings.value == 4000);
    CHECK_FALSE(used.broken);
    CHECK(used.inspect_every == 0);
    REQUIRE(used.since_inspection.has_value());
    CHECK(used.since_inspection->value == doctest::Approx(120.5f));
    CHECK(used.fluid_left.value == doctest::Approx(0.75f));
    // Its own id, which mechanics' job lists name, its age and opinion, and its takings slot by slot.
    CHECK(used.id == 700);
    CHECK(used.build_time.value == doctest::Approx(2500));
    CHECK(used.popularity == doctest::Approx(76));
    CHECK(used.satisfaction == doctest::Approx(53));
    REQUIRE(used.intervals.size() == 2);
    CHECK((used.intervals[1].guests == 3 && used.intervals[1].income.value == 300 && used.intervals[1].losses.value == 15));
    // The broken-down bit of its flags; never inspected.
    CHECK(l->world->changing_rooms[1].broken);
    CHECK_FALSE(l->world->changing_rooms[1].since_inspection.has_value());
}

TEST_CASE("load_world: an enclosure fence's upkeep, with the repair it was waiting for")
{
    const auto fence = [](u64 id, i32 region, i32 status, f32 remind) { return Obj { kFenceUpkeep, id, Bytes().put_i32(region).put_i32(6).put_f32(0.89f).put_f32(5594.9f).put_f32(237).put_i32(status).put_i32(3).put_f32(0).put_f32(225).put_f32(7.8f).put_f32(remind).put_f32(5.8f) }; };
    const auto bytes = make_terrain_3x2();
    const auto l = load(schema(), { terrain_obj(1, &bytes), fence(800, 0, 2, 20.5f), fence(801, 1, 0, 180) });
    REQUIRE(l->world);
    REQUIRE(l->world->fence_upkeep.size() == 2);
    const FenceUpkeepState& waiting = l->world->fence_upkeep[0];
    CHECK(waiting.region == 0);
    CHECK(waiting.inspection_interval == 6);
    REQUIRE(waiting.since_reminder);
    CHECK(waiting.since_reminder->value == doctest::Approx(20.5f));
    CHECK(waiting.repair.status == RepairStatus::MechanicCalled);
    CHECK(waiting.repair.flags == 3);
    CHECK_FALSE(waiting.repair.since_mechanic_sent); // Nought: none sent yet
    REQUIRE(waiting.repair.since_breakdown_alert);
    CHECK(waiting.repair.since_breakdown_alert->value == doctest::Approx(225));
    CHECK(waiting.repair.since_handled.value == doctest::Approx(7.8f));
    CHECK(waiting.repair.recheck.value == doctest::Approx(5.8f));
    // A whole fence's reminder clock is left from one mended before.
    CHECK_FALSE(l->world->fence_upkeep[1].since_reminder);
}

TEST_CASE("load_world: waterfalls, from their lip down to where they land, with the ground their spillway was cut from")
{
    // Three slots in the cut ground's list, the last a leftover past the count.
    const auto fall = [](i32 flags) {
        Bytes carved;
        carved.put_u32(3).put_i32(2).put_i32(1).put_f32(6).put_f32(7).put_f32(8).put_f32(9).put_i32(3).put_i32(1).put_f32(7).put_f32(5).put_f32(9).put_f32(5).put_i32(0).put_i32(0).put_f32(1).put_f32(1).put_f32(1).put_f32(1);
        Bytes p;
        p.put_f32(1).put_f32(0).put_f32(0).blob(&carved).put_i32(flags).put_f32(-10).put_f32(20).put_f32(4).put_f32(12).put_f32(5).put_f32(4).put_i32(2).put_f32(-4).put_f32(20.03f).put_f32(8).put_f32(-4).put_f32(20.03f).put_f32(0);
        return p;
    };
    const auto bytes = make_terrain_3x2();
    // The second fall's flags say its ground was never cut: its list holds nothing that counts.
    const auto l = load(schema(), { terrain_obj(1, &bytes), Obj { kWaterfall, 600, fall(1) }, Obj { kWaterfall, 601, fall(0) } });
    REQUIRE(l->world);
    REQUIRE(l->world->waterfalls.size() == 2);
    const auto& w = l->world->waterfalls[0];
    CHECK(w.flow.x == 1);
    CHECK(w.top.y == 20);
    CHECK(w.bottom.y == 5);
    CHECK(w.bottom.x == 12);
    CHECK(w.lip_left.z == 8);
    CHECK(w.lip_right.z == 0);
    REQUIRE(w.carved.size() == 2);
    CHECK(w.carved[0].tile == Tile { 2, 1 });
    CHECK(w.carved[0].corners == std::array { 6.0f, 7.0f, 8.0f, 9.0f });
    CHECK(w.carved[1].tile == Tile { 3, 1 });
    CHECK(w.carved[1].corners[2] == 9);
    CHECK(l->world->waterfalls[1].carved.empty());
}

TEST_CASE("load_world: enclosures, each tile naming its own, its fence's wear and each its fence")
{
    // Three places, the middle one unused; a 3x2 grid with tiles of the first and the third, and one of the unused.
    // One fence is damaged and one broken; the wear outside every enclosure, or of no kind known, counts for none.
    Bytes regions;
    regions.put_u32(3).put_u64(60).put_u8(1).put_u64(60).put_u8(0).put_u64(61).put_u8(1);
    Bytes tiles;
    tiles.put_u32(6);
    constexpr std::array<std::array<i32, 2>, 6> kWearAndRegion { { { 0, 0 }, { 1, 0 }, { 2, -1 }, { 2, 2 }, { 1, 1 }, { 7, 2 } } };
    for (const auto [wear, region] : kWearAndRegion)
        tiles.put_i32(wear).put_i32(region);
    Bytes p;
    p.put_i32(3).blob(&regions).put_i32(2).blob(&tiles);
    Bytes wood, wire;
    wood.text(u"Wood");
    wire.text(u"Electric");
    const auto bytes = make_terrain_3x2();
    const auto l = load(schema(), { terrain_obj(1, &bytes), { kSurface, 60, wood }, { kSurface, 61, wire }, Obj { kEnclosures, 700, p } });
    REQUIRE(l->world);
    const EnclosureMap& e = l->world->enclosures;
    CHECK(e.cols == 3);
    CHECK(e.rows == 2);
    CHECK(e.fences == std::vector<std::string> { "Wood", "", "Electric" });
    CHECK(std::ranges::equal(e.tiles, std::vector<std::optional<i32>> { 0, 0, std::nullopt, 2, std::nullopt, 2 }));
    CHECK(e.at(2, 1) == 2);
    CHECK_FALSE(e.at(3, 0));
    CHECK(std::ranges::equal(e.wear, std::vector { FenceWear::Sound, FenceWear::Damaged, FenceWear::Sound, FenceWear::Broken, FenceWear::Sound, FenceWear::Sound }));
    CHECK(e.wear_at(1, 0) == FenceWear::Damaged);
    CHECK(e.wear_at(3, 0) == FenceWear::Sound);
}

TEST_CASE("load_world: an enclosure grid that does not fit its size is left empty")
{
    Bytes tiles;
    tiles.put_u32(1).put_i32(0).put_i32(0);
    Bytes p;
    p.put_i32(3).blob(&Bytes().put_u32(0)).put_i32(2).blob(&tiles);
    const auto bytes = make_terrain_3x2();
    const auto l = load(schema(), { terrain_obj(1, &bytes), Obj { kEnclosures, 700, p } });
    REQUIRE(l->world);
    CHECK(l->world->enclosures.tiles.empty());
    CHECK(l->world->enclosures.cols == 0);
}

TEST_CASE("load_world: billboards keep the advert they show and how long since it paid, and the park its adverts")
{
    auto classes = schema();
    classes[kScenery].attrs.push_back(i32a("MADINDEX"));
    classes[kScenery].attrs.push_back(f32a("ADSPEND"));
    const Attr file { "FileName", "string", 0, { } };
    classes.push_back({ "MADatabaseSave", { { "Brands", "array", 0, { { "Name", "string", 0, { } } } }, { "UserContent2", "array", 0, { { "FNs", "array", 0, { file } } } } } });
    const auto kAdverts = static_cast<u32>(classes.size() - 1);
    const auto board = [](u64 id, i32 advert, f32 since) {
        Obj o = scenery_obj(id, 0, 0, 3, 0, id);
        o.payload.put_i32(advert).put_f32(since);
        return o;
    };
    Bytes brands;
    brands.put_u32(2).text(u"Made_Up_Cola").text(u"Made_Up_Shoes");
    Bytes none, one, pictures;
    none.put_u32(0);
    one.put_u32(1).text(u"Pictures\\Trips\\our_coaster.png");
    pictures.put_u32(2).blob(&none).blob(&one);
    Bytes p;
    p.blob(&brands).blob(&pictures);
    const auto bytes = make_terrain_3x2();
    const auto l = load(classes, { terrain_obj(1, &bytes), board(300, 1, 12.5f), board(301, kOwnAdvert + 1, 59.0f), board(302, -1, 0.0f), Obj { kAdverts, 800, p } });
    REQUIRE(l->world);
    REQUIRE(l->world->objects.size() == 3);
    CHECK(l->world->objects[0].advert == 1);
    CHECK(l->world->objects[0].advert_time == 12.5f);
    CHECK(l->world->objects[1].advert == kOwnAdvert + 1);
    CHECK(l->world->objects[1].advert_time == 59.0f);
    CHECK_FALSE(l->world->objects[2].advert);
    const AdvertList& list = l->world->adverts;
    CHECK(list.brands == std::vector<std::string> { "Made_Up_Cola", "Made_Up_Shoes" });
    CHECK(list.pictures == std::vector<std::string> { "", "Pictures\\Trips\\our_coaster.png" });
    CHECK(advert_name(&list, 1) == "Made_Up_Shoes");
    CHECK(advert_name(&list, kOwnAdvert + 1) == "our_coaster.png");
    CHECK(advert_name(&list, kOwnAdvert).empty()); // A picture with no file
    CHECK(advert_name(&list, 2).empty());
    CHECK(advert_name(&list, kOwnAdvert + 2).empty());
    CHECK(advert_name(&list, -1).empty());
}

TEST_CASE("a picture shown on a billboard is added to the park's adverts once")
{
    AdvertList list { .brands = { }, .pictures = { "My Pictures\\a.png" } };
    CHECK(own_advert(&list, "My Pictures\\a.png") == kOwnAdvert);
    CHECK(own_advert(&list, "My Pictures\\b.png") == kOwnAdvert + 1);
    CHECK(own_advert(&list, "My Pictures\\b.png") == kOwnAdvert + 1);
    CHECK(list.pictures.size() == 2);
}
