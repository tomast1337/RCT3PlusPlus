// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/world.hpp"

#include "core/minus_one.hpp"
#include "core/types.hpp"
#include "save/model/rides.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace rct3::save::model
{

    namespace
    {

        // The only game-derived identifiers this file keys on: class and attribute names of the save format.
        namespace names
        {
            constexpr std::string_view kTerrainClass = "RCT3Terrain";
            constexpr std::string_view kTerrainBlob = "EngineTerrain";
            constexpr std::string_view kSkirtBlob = "SkirtTrees";
            constexpr std::string_view kBlockingBlob = "BlockingScenery";
            constexpr std::string_view kWaterClass = "WaterManager";
            constexpr std::string_view kWaterBlob = "WaterManager";

            constexpr std::string_view kPathClasses[] = { "PathTile", "PathGround", "PathFlying", "PathQueue" };
            constexpr std::string_view kPathCol = "ColIndex";
            constexpr std::string_view kPathRow = "RowIndex";
            constexpr std::string_view kPathDirection = "Direction";
            constexpr std::string_view kPathType = "PathType";
            constexpr std::string_view kPathVariant = "SurfaceType";
            constexpr std::string_view kPathSurface = "Surface";
            constexpr std::string_view kPathSlope = "SlopeType";
            constexpr std::string_view kPathBaseHeight = "BaseHeight";
            constexpr std::string_view kPathQuantised = "QuantisedHeight";
            constexpr std::string_view kPathScenery = "SceneryItem";
            constexpr std::string_view kPathUnderground = "UndergroundFlag";
            constexpr std::string_view kPathStartDir = "StartDirection";
            constexpr std::string_view kPathEndDir = "EndDirection";
            constexpr std::string_view kPathFence = "FenceEntry";
            constexpr std::string_view kPathFenceColours = "FenceFlexiColours";
            constexpr std::string_view kPathQueueLine = "QueueLine";

            constexpr std::string_view kQueueLineClass = "QueueLine";
            constexpr std::string_view kQueueHead = "HeadTile";
            constexpr std::string_view kQueueSize = "QueueSize";
            constexpr std::string_view kQueueRide = "RideInstance";
            constexpr std::string_view kQueueStation = "StationIndex";

            constexpr std::string_view kSceneryClass = "SceneryItem";
            constexpr std::string_view kSceneryData = "SceneryItemDataField";
            constexpr std::string_view kDataCol = "POSX";
            constexpr std::string_view kDataRow = "POSZ";
            constexpr std::string_view kDataHeight = "HEIGHT";
            constexpr std::string_view kDataDirection = "DIRECTION";
            constexpr std::string_view kDataCorner = "CORNER";
            constexpr std::string_view kDataAdjust = "HEIGHTADJUST";
            constexpr std::string_view kSceneryDefinition = "DATABASEENTRY";
            // A saved design's scenery (its ride's doors): the scenery fields with the definition under another name.
            constexpr std::string_view kDesignSceneryClass = "SceneryItemPlacementSingle";
            constexpr std::string_view kDesignSceneryDefinition = "SIDDatabaseEntry";
            constexpr std::string_view kSceneryOwner = "Owner";
            constexpr std::string_view kSceneryColours = "FlexiColourField";
            constexpr std::string_view kSceneryHeightOffset = "HEIGHTOFFSET";
            constexpr std::string_view kSceneryFrameOffset = "FRAMEOFFSET";
            constexpr std::string_view kSceneryAbsolute = "FORCEABSOLUTEHEIGHT";
            constexpr std::string_view kSceneryHidden = "IsHidden";
            constexpr std::string_view kSceneryBreakFlags = "BREAKFLAGS";
            constexpr std::string_view kSceneryBreakTime = "BREAKTIME";
            constexpr std::string_view kSceneryBehaviours = "BehaviourArray";
            constexpr std::string_view kSceneryMotions = "AnimInfoList";
            constexpr std::string_view kSceneryMotionTime = "CurrentAnimationTime";
            constexpr std::string_view kColour0 = "COL0";
            constexpr std::string_view kColour1 = "COL1";
            constexpr std::string_view kColour2 = "COL2";
            constexpr std::string_view kEntrySymbol = "SYMBOLNAME";
            constexpr std::string_view kEntryOverlay = "OVERLAYFILENAME";
            constexpr std::string_view kEntrySystemName = "SystemName";
            constexpr std::string_view kEntryQueueType = "QueueType";
            constexpr std::string_view kSurfaceColours = "Colours";

            constexpr std::string_view kBinClass = "LitterBinBehaviour";
            constexpr std::string_view kSignClass = "SignBehaviour";
            constexpr std::string_view kBenchClass = "ParkBenchBehaviour";
            constexpr std::array<std::string_view, 2> kUseClasses { "WaterCannonBehaviour", "PassportPostBehaviour" }; ///< Photo spots are read apart, for their names
            constexpr std::string_view kFlowerBedClass = "WaterableBehaviour";
            constexpr std::string_view kFlowerBedWater = "CurrentWater";
            constexpr std::string_view kBehaviourOwner = "\"SceneryItem\""; ///< The quotes are part of the stored name
            constexpr std::string_view kStampColour = "StampColour";
            constexpr std::string_view kBinCapacity = "Capacity";
            constexpr std::string_view kBinContents = "Contents";
            constexpr std::string_view kBinEmptied = "LastEmptied";
            constexpr std::string_view kSignKind = "SignType";
            constexpr std::string_view kSignText = "UserText";
            // Photo spots and loudspeakers, named as rides are. A speaker's volume is a step of three, and its state 0
            // while it plays.
            constexpr std::string_view kPhotoSpotClass = "VistaPointBehaviour";
            constexpr std::string_view kPhotoSpotName = "Name";
            constexpr std::string_view kSpeakerClass = "LoudSpeakerBehaviour";
            constexpr std::string_view kSpeakerName = "SceneryName";
            constexpr std::string_view kSpeakerMusic = "MusicName";
            constexpr std::string_view kSpeakerVolume = "ShellSetting";
            constexpr std::string_view kSpeakerState = "State";

            constexpr std::string_view kWeatherClass = "Weather";
            constexpr std::string_view kSkyClass = "Sky";
            constexpr std::string_view kSkyIndex = "BackgroundSave";
            constexpr std::string_view kTimeClass = "GameTime";
            constexpr std::string_view kCameraClass = "MainCamera";

            // Pool squares. Type 0 holds water; the others are decks and steps round it. Prototypes are not in
            // the park.
            constexpr std::string_view kPoolClass = "PoolSegment";
            constexpr std::string_view kPoolCol = "Col";
            constexpr std::string_view kPoolRow = "Row";
            constexpr std::string_view kPoolType = "SegmentType";
            constexpr std::string_view kPoolSurface = "SurfaceHeight";
            constexpr std::string_view kPoolDepth = "Depth";
            constexpr std::string_view kPoolPrototype = "Prototype";
            constexpr std::string_view kPoolSpecial = "SpecialHeight";
            constexpr std::string_view kPoolSide = "Side";
            constexpr std::string_view kPoolFlags = "TapFlags";
            constexpr std::string_view kPoolComplexIndex = "PoolComplexIndex";
            constexpr std::array<std::string_view, 4> kPoolGround { "TerrainHeight0", "TerrainHeight1", "TerrainHeight2", "TerrainHeight3" };
            constexpr std::string_view kPoolGroundKept = "TerrainHeightsStored";
            // Pool complexes, and their changing rooms.
            constexpr std::string_view kComplexClass = "PoolComplex";
            constexpr std::string_view kComplexIndex = "Index";
            constexpr std::string_view kComplexTicket = "TicketPrice";
            constexpr std::string_view kComplexName = "RawName";
            constexpr std::string_view kComplexWaveHeight = "WaveAmplitude";
            constexpr std::string_view kComplexWaveFrequency = "WaveFrequency";
            constexpr std::string_view kComplexWaveOn = "WaveOnPeriod";
            constexpr std::string_view kComplexWaveEvery = "WaveTotalPeriod";
            constexpr std::string_view kComplexDirt = "Dirt";
            constexpr std::string_view kRoomClass = "ChangingRoomInstance";
            constexpr std::string_view kRoomScenery = "Scenery";
            constexpr std::string_view kRoomSegment = "PoolSegment";
            constexpr std::string_view kRoomState = "State";
            constexpr i64 kRoomOpen = 2;
            constexpr std::string_view kRoomFluid = "CleaningFluidSelected";
            constexpr std::string_view kRoomGuests = "TotalGuests";
            constexpr std::string_view kRoomTakings = "TotalProfit";
            constexpr std::string_view kRoomFlags = "Flags";
            constexpr std::string_view kRoomInspectEvery = "InspectionInterval";
            constexpr std::string_view kRoomSinceInspection = "TimeSinceLastInspection";
            constexpr std::string_view kRoomFluidLeft = "CleaningFluidLeft";
            constexpr std::string_view kRoomBuilt = "BuildTime";
            constexpr std::string_view kRoomPopularity = "Popularity";
            constexpr std::string_view kRoomSatisfaction = "Satisfaction";
            constexpr std::string_view kRoomIntervals = "IntervalData";
            constexpr std::string_view kIntervalGuests = "GuestsPerInterval";
            constexpr std::string_view kIntervalIncome = "IncomePerInterval";
            constexpr std::string_view kIntervalLosses = "LossesPerInterval";
            // Waterfalls between two lakes.
            constexpr std::string_view kWaterfallClass = "WaterfallBody";
            constexpr std::string_view kWaterfallLipLeft = "StartPosLeft";
            constexpr std::string_view kWaterfallLipRight = "StartPosRight";
            constexpr std::string_view kWaterfallTop = "HiWaterPos";
            constexpr std::string_view kWaterfallBottom = "LoWaterPos";
            constexpr std::string_view kWaterfallFlow = "Dir";
            // The ground a waterfall's spillway was cut from: the tiles it changed, with their corners as they were.
            constexpr std::string_view kWaterfallFlags = "Flags";
            constexpr i64 kWaterfallCarved = 1; ///< Flags bit: the spillway was cut, so the ground goes back when the fall goes
            constexpr std::string_view kWaterfallCarvedCount = "NumFlattenedTiles";
            constexpr std::string_view kWaterfallCarvedTiles = "FlattenTilesArray";
            constexpr std::string_view kCarvedCol = "FlattenTileCol";
            constexpr std::string_view kCarvedRow = "FlattenTileRow";
            constexpr std::array<std::string_view, 4> kCarvedCorners { "HeightArrayItem0", "HeightArrayItem1", "HeightArrayItem2", "HeightArrayItem3" };
            // Animal enclosures: a grid of tiles, each naming its enclosure, and the enclosures.
            constexpr std::string_view kEnclosureClass = "EnclosureManager";
            constexpr std::string_view kEnclosureCols = "Cols";
            constexpr std::string_view kEnclosureRows = "Rows";
            constexpr std::string_view kEnclosureTiles = "Tiles";
            constexpr std::string_view kEnclosureTileRegion = "Region";
            constexpr std::string_view kEnclosureTileWear = "BrokenState";
            constexpr std::string_view kEnclosureRegions = "Regions";
            constexpr std::string_view kEnclosureValid = "Valid";
            constexpr std::string_view kEnclosureEntry = "Entry";
            constexpr std::string_view kFenceUpkeepClass = "RegionFI";
            constexpr std::string_view kFenceRegion = "RegionID";
            constexpr std::string_view kFenceInterval = "InspectionInterval";
            constexpr std::string_view kFenceReliability = "LastReliabilityEvaluation";
            constexpr std::string_view kFenceSinceInspection = "TimeSinceLastInspection";
            constexpr std::string_view kFenceSinceBreakdown = "SecondsSinceLastBreakdown";
            constexpr std::string_view kFenceRepair = "FixableStatus";
            constexpr std::string_view kFenceRepairFlags = "FixableFlags";
            constexpr std::string_view kFenceSinceSent = "TimeSinceMechanicAssignment";
            constexpr std::string_view kFenceSinceAlert = "TimeSinceLastBreakdown";
            constexpr std::string_view kFenceSinceHandled = "TimeSinceLastBreakdownHandle";
            constexpr std::string_view kFenceSinceReminder = "TimeSinceLastBreakdownRemind";
            constexpr std::string_view kFenceRecheck = "RecheckCountdown";
            // Billboards: which advert each shows, and the park's list of adverts.
            constexpr std::string_view kSceneryAdvert = "MADINDEX";
            constexpr std::string_view kSceneryAdvertTime = "ADSPEND";
            constexpr std::string_view kAdvertClass = "MADatabaseSave";
            constexpr std::string_view kAdvertBrands = "Brands";
            constexpr std::string_view kAdvertBrandName = "Name";
            constexpr std::string_view kAdvertPictures = "UserContent2";
            constexpr std::string_view kAdvertPictureFiles = "FNs";
            constexpr std::string_view kAdvertPictureFile = "FileName";
            constexpr std::string_view kCameraPos = "Pos";
            constexpr std::string_view kCameraOr = "Or";
        } // namespace names

        // ---- Byte reading ----------------------------------------------------------------------------------------

        u32 rd_u32(std::span<const std::byte> b, usize at) noexcept
        {
            u32 v;
            std::memcpy(&v, b.data() + at, 4);
            return std::endian::native == std::endian::little ? v : std::byteswap(v);
        }

        f32 rd_f32(std::span<const std::byte> b, usize at) noexcept
        {
            return std::bit_cast<f32>(rd_u32(b, at));
        }

        u64 rd_u64(std::span<const std::byte> b, usize at) noexcept
        {
            return static_cast<u64>(rd_u32(b, at)) | (static_cast<u64>(rd_u32(b, at + 4)) << 32);
        }

        u8 rd_u8(std::span<const std::byte> b, usize at) noexcept
        {
            return static_cast<u8>(b[at]);
        }

        constexpr usize kTerrainHeader = 18;
        constexpr usize kTerrainTailSlack = 8;
        // A terrain cell takes 24 bytes in most parks, 20 in some; the flags byte sits at a different offset in each.
        constexpr usize kTerrainCellLong = 24;
        constexpr usize kTerrainCellShort = 20;
        // Skirt trees: a u32 count, then per tree its scenery reference (u64) and position (three f32).
        constexpr usize kSkirtTreeCount = 4;
        constexpr usize kSkirtTreeSize = 20;

    } // namespace

    // ---- Enums and small helpers -----------------------------------------------------------------------------

    const char* to_string(Ownership o) noexcept
    {
        switch (o)
        {
            case Ownership::Unowned:
                return "unowned";
            case Ownership::ForSale:
                return "for sale";
            case Ownership::Owned:
                return "owned";
            case Ownership::ForSaleRights:
                return "for sale (rights)";
            case Ownership::OwnedRights:
                return "owned (rights)";
            case Ownership::Locked:
                return "locked";
        }
        return "?";
    }

    const char* to_string(PathKind k) noexcept
    {
        switch (k)
        {
            case PathKind::Ground:
                return "ground";
            case PathKind::Flying:
                return "flying";
            case PathKind::Queue:
                return "queue";
            case PathKind::Unknown:
                return "unknown";
        }
        return "?";
    }

    WeatherType weather_type_from(i32 raw) noexcept
    {
        if (raw >= 0 && raw <= 6)
            return static_cast<WeatherType>(raw);
        return WeatherType::Unknown;
    }

    const char* to_string(WeatherType t) noexcept
    {
        switch (t)
        {
            case WeatherType::Sunny:
                return "sunny";
            case WeatherType::SunnyCloudy:
                return "sunny-cloudy";
            case WeatherType::Cloudy:
                return "cloudy";
            case WeatherType::LightRain:
                return "light rain";
            case WeatherType::HeavyRain:
                return "heavy rain";
            case WeatherType::Thunderstorm:
                return "thunderstorm";
            case WeatherType::Snowstorm:
                return "snowstorm";
            case WeatherType::Unknown:
                return "unknown";
        }
        return "?";
    }

    const char* to_string(WorldIssueKind k) noexcept
    {
        switch (k)
        {
            case WorldIssueKind::MissingTerrain:
                return "missing terrain";
            case WorldIssueKind::BadTerrainBlob:
                return "bad terrain blob";
            case WorldIssueKind::BadWaterBlob:
                return "bad water blob";
            case WorldIssueKind::BadSkirtBlob:
                return "bad skirt-tree blob";
            case WorldIssueKind::DuplicateSingleton:
                return "duplicate singleton object";
            case WorldIssueKind::NonFiniteHeight:
                return "non-finite terrain height";
            case WorldIssueKind::WaterSizeMismatch:
                return "water map size differs from terrain";
            case WorldIssueKind::WaterTileOutOfRange:
                return "water tile outside map";
            case WorldIssueKind::WaterBadTriangle:
                return "water triangle index not 0/1";
            case WorldIssueKind::WaterMaskMismatch:
                return "water mask differs from recomputed";
            case WorldIssueKind::PathTileOutOfRange:
                return "path tile outside map";
            case WorldIssueKind::PathKindMismatch:
                return "path kind disagrees with class";
            case WorldIssueKind::PathSceneryMismatch:
                return "path scenery link on another tile";
            case WorldIssueKind::PathSceneryDangling:
                return "path scenery link not found";
            case WorldIssueKind::ObjectOutOfRange:
                return "placed object outside map";
            case WorldIssueKind::Count_:
                break;
        }
        return "?";
    }

    std::string advert_name(const AdvertList* list, i32 advert)
    {
        if (advert >= 0 && advert < kOwnAdvert)
            return static_cast<usize>(advert) < list->brands.size() ? list->brands[static_cast<usize>(advert)] : std::string { };
        const usize own = static_cast<usize>(advert - kOwnAdvert);
        if (advert < kOwnAdvert || own >= list->pictures.size())
            return { };
        const std::string& file = list->pictures[own];
        return file.substr(file.find_last_of("/\\") + 1); // Saved with the player's machine's folders
    }

    i32 own_advert(AdvertList* list, std::string_view file)
    {
        auto found = std::ranges::find(list->pictures, file);
        if (found == list->pictures.end())
            found = list->pictures.insert(list->pictures.end(), std::string(file));
        return kOwnAdvert + static_cast<i32>(found - list->pictures.begin());
    }

    usize WorldModel::issue_count(WorldIssueKind k) const noexcept
    {
        for (const auto& i : issues)
        {
            if (i.kind == k)
                return i.count;
        }
        return 0;
    }

    Ownership TerrainCell::ownership() const noexcept
    {
        const bool rights = has(TileFlag::RightsOnly);
        if (has(TileFlag::Owned))
            return rights ? Ownership::OwnedRights : Ownership::Owned;
        // Land held back keeps its mark once the prize puts it on sale, and once bought.
        if (has(TileFlag::ForSale))
            return rights ? Ownership::ForSaleRights : Ownership::ForSale;
        return has(TileFlag::HeldBack) ? Ownership::Locked : Ownership::Unowned;
    }

    f32 TerrainCell::min_height() const noexcept
    {
        return *std::ranges::min_element(corners);
    }
    f32 TerrainCell::max_height() const noexcept
    {
        return *std::ranges::max_element(corners);
    }

    usize WaterLayer::triangle_count() const noexcept
    {
        usize n = 0;
        for (const auto& b : bodies)
            n += b.tris.size();
        return n;
    }

    // ---- Terrain ---------------------------------------------------------------------------------------------

    namespace
    {

        // Tile and in-tile fraction for a world coordinate; false when outside the grid.
        struct TilePos
        {
            i32 col = 0;
            i32 row = 0;
            f32 fx = 0;
            f32 fz = 0;
        };

        std::optional<TilePos> locate(const TerrainGrid* g, f32 x, f32 z) noexcept
        {
            if (g->empty() || !(g->tile_size_x > 0) || !(g->tile_size_z > 0))
                return std::nullopt;
            const f32 tx = (x - g->origin_x) / g->tile_size_x;
            const f32 tz = (z - g->origin_z) / g->tile_size_z;
            if (!(tx >= 0) || !(tz >= 0) || !(tx <= static_cast<f32>(g->width)) || !(tz <= static_cast<f32>(g->height)))
                return std::nullopt;
            const i32 col = std::min(static_cast<i32>(tx), g->width - 1);
            const i32 row = std::min(static_cast<i32>(tz), g->height - 1);
            return TilePos { .col = col, .row = row, .fx = tx - static_cast<f32>(col), .fz = tz - static_cast<f32>(row) };
        }

    } // namespace

    std::optional<f32> TerrainGrid::height_at(f32 x, f32 z) const noexcept
    {
        const auto p = locate(this, x, z);
        if (!p)
            return std::nullopt;
        const auto& c = at(p->col, p->row).corners;
        if (p->fx + p->fz <= 1.0f)
            return c[0] + p->fx * (c[1] - c[0]) + p->fz * (c[2] - c[0]);
        return c[3] + (1.0f - p->fx) * (c[2] - c[3]) + (1.0f - p->fz) * (c[1] - c[3]);
    }

    std::optional<f32> TerrainGrid::height_bilinear_at(f32 x, f32 z) const noexcept
    {
        const auto p = locate(this, x, z);
        if (!p)
            return std::nullopt;
        const auto& c = at(p->col, p->row).corners;
        const f32 near_edge = c[0] + p->fx * (c[1] - c[0]);
        const f32 far_edge = c[2] + p->fx * (c[3] - c[2]);
        return near_edge + p->fz * (far_edge - near_edge);
    }

    std::expected<TerrainGrid, Error> decode_terrain(std::span<const std::byte> blob)
    {
        if (blob.size() < kTerrainHeader)
            return std::unexpected(Error::Truncated);
        const usize w = rd_u8(blob, 0);
        const usize h = rd_u8(blob, 1);
        if (w == 0 || h == 0)
            return std::unexpected(Error::ImplausibleCount);
        const f32 origin_x = rd_f32(blob, 2);
        const f32 origin_z = rd_f32(blob, 6);
        const f32 tile_size_x = rd_f32(blob, 10);
        const f32 tile_size_z = rd_f32(blob, 14);
        if (!std::isfinite(origin_x) || !std::isfinite(origin_z) || !std::isfinite(tile_size_x) || !std::isfinite(tile_size_z) || !(tile_size_x > 0) || !(tile_size_z > 0))
            return std::unexpected(Error::BadHeader);

        const usize n = w * h; // at most kMaxTerrainCells
        const usize avail = blob.size() - kTerrainHeader;
        const auto fits = [&](usize stride) { return avail >= n * stride && avail - n * stride <= kTerrainTailSlack; };
        if (!fits(kTerrainCellLong) && !fits(kTerrainCellShort))
            return std::unexpected(avail < n * kTerrainCellLong ? Error::Truncated : Error::ImplausibleCount);
        const usize stride = fits(kTerrainCellLong) ? kTerrainCellLong : kTerrainCellShort;

        TerrainGrid g {
            .width = static_cast<i32>(w),
            .height = static_cast<i32>(h),
            .origin_x = origin_x,
            .origin_z = origin_z,
            .tile_size_x = tile_size_x,
            .tile_size_z = tile_size_z,
            .layout = stride == kTerrainCellLong ? TerrainCellLayout::Cell24 : TerrainCellLayout::Cell20,
            .trailing_bytes = avail - n * stride,
        };
        g.cells.reserve(n);
        for (usize i = 0; i < n; ++i)
        {
            const usize at = kTerrainHeader + i * stride;
            g.cells.push_back(
                {
                    .corners = { rd_f32(blob, at), rd_f32(blob, at + 4), rd_f32(blob, at + 8), rd_f32(blob, at + 12) },
                    .surface = rd_u8(blob, at + 16),
                    .cliff_style = rd_u8(blob, at + 17),
                    .flags = stride == kTerrainCellLong ? rd_u8(blob, at + 20) : static_cast<u8>(rd_u8(blob, at + 19) & 0x0f),
                });
        }
        return g;
    }

    // ---- Water -----------------------------------------------------------------------------------------------

    std::expected<WaterLayer, Error> decode_water(std::span<const std::byte> blob)
    {
        if (blob.size() < 6)
            return std::unexpected(Error::Truncated);
        WaterLayer layer { .width = rd_u8(blob, 0), .height = rd_u8(blob, 1) };
        const u32 count = rd_u32(blob, 2);
        usize pos = 6;
        if (count > (blob.size() - pos) / 8)
            return std::unexpected(Error::ImplausibleCount);
        layer.bodies.reserve(count);
        for (u32 b = 0; b < count; ++b)
        {
            if (blob.size() - pos < 8)
                return std::unexpected(Error::Truncated);
            const f32 level = rd_f32(blob, pos);
            const u32 n = rd_u32(blob, pos + 4);
            pos += 8;
            if (n > (blob.size() - pos) / 4)
                return std::unexpected(Error::ImplausibleCount);
            WaterBody body { .level = level, .tris = std::vector<WaterTri>(n) };
            for (u32 i = 0; i < n; ++i, pos += 4)
            {
                body.tris[i] = { rd_u8(blob, pos), rd_u8(blob, pos + 1), rd_u8(blob, pos + 2), rd_u8(blob, pos + 3) };
            }
            layer.bodies.push_back(std::move(body));
        }
        if (pos != blob.size())
            return std::unexpected(Error::TrailingData);
        return layer;
    }

    std::optional<u8> expected_water_mask(const TerrainGrid* grid, f32 level, Tile tile, i32 triangle) noexcept
    {
        const auto [col, row] = tile;
        if (!grid->contains(col, row) || (triangle != 0 && triangle != 1))
            return std::nullopt;
        const auto& c = grid->at(col, row).corners;
        const std::array<f32, 3> corner = triangle == 0 ? std::array { c[0], c[1], c[2] } : std::array { c[3], c[2], c[1] };
        u8 mask = 0;
        for (usize i = 0; i < 3; ++i)
        {
            if (corner[i] < level)
                mask = static_cast<u8>(mask | (1u << i));
        }
        return mask;
    }

    // ---- Skirt trees -----------------------------------------------------------------------------------------

    std::expected<std::vector<RawSkirtTree>, Error> decode_skirt_trees(std::span<const std::byte> blob)
    {
        if (blob.size() < kSkirtTreeCount)
            return std::unexpected(Error::Truncated);
        const u32 count = rd_u32(blob, 0);
        if (count > (blob.size() - kSkirtTreeCount) / kSkirtTreeSize)
            return std::unexpected(Error::ImplausibleCount);
        if (blob.size() != kSkirtTreeCount + static_cast<usize>(count) * kSkirtTreeSize)
            return std::unexpected(Error::TrailingData);
        std::vector<RawSkirtTree> out(count);
        for (u32 i = 0; i < count; ++i)
        {
            const usize at = kSkirtTreeCount + static_cast<usize>(i) * kSkirtTreeSize;
            out[i].scenery_ref = rd_u64(blob, at);
            out[i].position = { rd_f32(blob, at + 8), rd_f32(blob, at + 12), rd_f32(blob, at + 16) };
        }
        return out;
    }

    // ---- Loader ----------------------------------------------------------------------------------------------

    namespace
    {

        enum class Kind : u8
        {
            None,
            Terrain,
            Water,
            Path,
            QueueLine,
            Scenery,
            Bin,
            FlowerBed,
            Sign,
            Bench,
            PhotoSpot,
            UsePoint,
            Speaker,
            Weather,
            Sky,
            Time,
            Camera,
            Pool,
            PoolComplex,
            ChangingRoom,
            Waterfall,
            Enclosures,
            FenceUpkeep,
            Adverts,
        };

        // Typed reads over a decoded value. Missing attributes and attributes kept raw give empty results.
        std::optional<i64> get_int(std::optional<const Value&> v) noexcept
        {
            if (v && v->kind() == ValueKind::Integer)
                return v->as_integer();
            return std::nullopt;
        }
        std::optional<f32> get_float(std::optional<const Value&> v) noexcept
        {
            if (v && v->kind() == ValueKind::Float)
                return v->as_float();
            return std::nullopt;
        }
        std::optional<bool> get_bool(std::optional<const Value&> v) noexcept
        {
            if (v && v->kind() == ValueKind::Bool)
                return v->as_bool();
            return std::nullopt;
        }
        std::optional<u64> get_ref(std::optional<const Value&> v) noexcept
        {
            if (v && v->kind() == ValueKind::Reference)
                return v->as_reference();
            return std::nullopt;
        }
        std::optional<std::span<const std::byte>> get_blob(std::optional<const Value&> v) noexcept
        {
            if (v && v->kind() == ValueKind::Raw)
                return v->raw();
            return std::nullopt;
        }

        i32 int_or(std::optional<const Value&> v, i32 d = 0) noexcept
        {
            const auto x = get_int(v);
            return x ? static_cast<i32>(*x) : d;
        }
        f32 float_or(std::optional<const Value&> v, f32 d = 0) noexcept
        {
            return get_float(v).value_or(d);
        }

        std::string string_or(std::optional<const Value&> v)
        {
            if (v && v->kind() == ValueKind::String)
                return std::string(v->text());
            return { };
        }

        u8 byte_or(std::optional<const Value&> v, u8 d = 0) noexcept
        {
            const auto x = get_int(v);
            return x ? static_cast<u8>(*x) : d;
        }

        /// The three picked colours of a colour struct, or nothing when `v` is not one.
        std::optional<std::array<i32, 3>> get_colours(std::optional<const Value&> v) noexcept
        {
            if (!v || v->kind() != ValueKind::Struct)
                return std::nullopt;
            return std::array { int_or(v->field(names::kColour0)), int_or(v->field(names::kColour1)), int_or(v->field(names::kColour2)) };
        }

        WorldColour colour_of(std::optional<const Value&> v) noexcept
        {
            if (!v || v->kind() != ValueKind::Struct)
                return { };
            return WorldColour { .r = float_or(v->field("Red")), .g = float_or(v->field("Green")), .b = float_or(v->field("Blue")) };
        }

        class Issues
        {
        public:
            void add(WorldIssueKind k, u64 object = 0) noexcept
            {
                auto& i = items_[static_cast<usize>(k)];
                if (i.count++ == 0)
                    i.first_object = object;
                i.kind = k;
            }
            [[nodiscard]] std::vector<WorldIssue> take() const
            {
                std::vector<WorldIssue> out;
                for (const auto& i : items_)
                {
                    if (i.count)
                        out.push_back(i);
                }
                return out;
            }

        private:
            std::array<WorldIssue, static_cast<usize>(WorldIssueKind::Count_)> items_ { };
        };

        // Resolves strings out of other objects, with a cache so repeated definitions are decoded once.
        class Resolver
        {
        public:
            Resolver(const SaveFile* file, const ObjectIndex* index)
                : file_(*file)
                , index_(*index)
            {
            }

            const std::string& symbol(u64 ref)
            {
                return lookup(&symbols_, ref, [&](const DecodedObject& o) { return text_of(&o, names::kEntrySymbol); });
            }

            const std::string& overlay(u64 ref)
            {
                return lookup(&overlays_, ref, [&](const DecodedObject& o) { return text_of(&o, names::kEntryOverlay); });
            }

            // System name of a path surface. A queue ground surface names its queue style through one more hop.
            const std::string& surface(u64 ref)
            {
                return lookup(&surfaces_, ref, [&](const DecodedObject& o) {
                    auto s = text_of(&o, names::kEntrySystemName);
                    if (!s.empty())
                        return s;
                    if (const auto next = get_ref(o.find(names::kEntryQueueType)); next && *next != 0 && *next != o.id)
                    {
                        if (const auto obj = index_.find(*next))
                        {
                            if (const auto d = decode_object(&file_, &*obj))
                                return text_of(&*d, names::kEntrySystemName);
                        }
                    }
                    return std::string();
                });
            }

            // The colours a queue ground surface picks, when the surface is one.
            std::optional<std::array<i32, 3>> surface_colours(u64 ref)
            {
                if (ref == 0)
                    return std::nullopt;
                if (const auto it = colours_.find(ref); it != colours_.end())
                    return it->second;
                std::optional<std::array<i32, 3>> out;
                if (const auto obj = index_.find(ref))
                {
                    if (const auto d = decode_object(&file_, &*obj))
                        out = get_colours(d->find(names::kSurfaceColours));
                }
                return colours_.emplace(ref, out).first->second;
            }

        private:
            static std::string text_of(const DecodedObject* o, std::string_view attr)
            {
                std::optional<const Value&> v = o->find(attr);
                if (v && v->kind() == ValueKind::String)
                    return std::string(v->text());
                return { };
            }

            template<typename F> const std::string& lookup(std::unordered_map<u64, std::string>* cache, u64 ref, F&& make)
            {
                static const std::string empty;
                if (ref == 0)
                    return empty;
                if (const auto it = cache->find(ref); it != cache->end())
                    return it->second;
                std::string s;
                if (const auto obj = index_.find(ref))
                {
                    if (const auto d = decode_object(&file_, &*obj))
                        s = make(*d);
                }
                return cache->emplace(ref, std::move(s)).first->second;
            }

            const SaveFile& file_;
            const ObjectIndex& index_;
            std::unordered_map<u64, std::string> symbols_;
            std::unordered_map<u64, std::string> overlays_;
            std::unordered_map<u64, std::string> surfaces_;
            std::unordered_map<u64, std::optional<std::array<i32, 3>>> colours_;
        };

        PathKind path_kind_of(u8 raw) noexcept
        {
            switch (raw)
            {
                case 0:
                    return PathKind::Ground;
                case 1:
                    return PathKind::Flying;
                case 2:
                    return PathKind::Queue;
                default:
                    return PathKind::Unknown;
            }
        }

        // The kind a path class should carry, for the cross-check.
        std::optional<PathKind> class_path_kind(std::string_view cls) noexcept
        {
            if (cls == "PathGround")
                return PathKind::Ground;
            if (cls == "PathFlying")
                return PathKind::Flying;
            if (cls == "PathQueue")
                return PathKind::Queue;
            return std::nullopt; // the plain tile class carries any kind
        }

        PathTile read_path(const DecodedObject* o, Resolver* res)
        {
            const u8 raw_kind = byte_or(o->find(names::kPathType), 0);
            const u64 surface_ref = get_ref(o->find(names::kPathSurface)).value_or(0);
            PathTile t {
                .id = o->id,
                .kind = path_kind_of(raw_kind),
                .raw_kind = raw_kind,
                .col = byte_or(o->find(names::kPathCol)),
                .row = byte_or(o->find(names::kPathRow)),
                .direction = byte_or(o->find(names::kPathDirection), kNoDirection),
                .surface_variant = byte_or(o->find(names::kPathVariant)),
                .surface_ref = surface_ref,
                .surface_name = res->surface(surface_ref),
                .surface_colours = res->surface_colours(surface_ref),
            };

            std::optional<const Value&> slope = o->find(names::kPathSlope);
            std::optional<const Value&> quant = o->find(names::kPathQuantised);
            std::optional<const Value&> base = o->find(names::kPathBaseHeight);
            if (slope || quant || base)
            {
                const auto b = get_int(base);
                t.elevation = PathElevation {
                    .slope = byte_or(slope),
                    .base_height = b && *b != -1 ? std::optional(static_cast<i32>(*b)) : std::nullopt,
                    .quantised_height = int_or(quant),
                    .scenery_ref = get_ref(o->find(names::kPathScenery)).value_or(0),
                    .underground = get_bool(o->find(names::kPathUnderground)).value_or(false),
                };
            }
            std::optional<const Value&> fence = o->find(names::kPathFence);
            std::optional<const Value&> line = o->find(names::kPathQueueLine);
            if (fence || line || o->find(names::kPathStartDir))
            {
                const u64 fence_ref = get_ref(fence).value_or(0);
                t.queue = PathQueueInfo {
                    .start_direction = byte_or(o->find(names::kPathStartDir)),
                    .end_direction = byte_or(o->find(names::kPathEndDir)),
                    .fence_ref = fence_ref,
                    .fence_symbol = res->symbol(fence_ref),
                    .fence_overlay = res->overlay(fence_ref),
                    .fence_colours = get_colours(o->find(names::kPathFenceColours)).value_or(std::array<i32, 3> { }),
                    .queue_line_ref = get_ref(line).value_or(0),
                };
            }
            return t;
        }

        PlacedObject read_scenery(const DecodedObject* o)
        {
            PlacedObject p {
                .id = o->id,
                .definition_ref = get_ref(o->find(names::kSceneryDefinition)).value_or(get_ref(o->find(names::kDesignSceneryDefinition)).value_or(0)),
                .owner_ref = get_ref(o->find(names::kSceneryOwner)).value_or(0),
                .colours = get_colours(o->find(names::kSceneryColours)).value_or(std::array<i32, 3> { }),
                .height_offset = int_or(o->find(names::kSceneryHeightOffset)),
                .frame_offset = int_or(o->find(names::kSceneryFrameOffset)),
                .force_absolute_height = get_bool(o->find(names::kSceneryAbsolute)).value_or(false),
                .hidden = get_bool(o->find(names::kSceneryHidden)).value_or(false),
                .break_flags = int_or(o->find(names::kSceneryBreakFlags)),
                .break_time = float_or(o->find(names::kSceneryBreakTime)),
                .advert = core::none_if_negative(int_or(o->find(names::kSceneryAdvert), -1)),
                .advert_time = float_or(o->find(names::kSceneryAdvertTime)),
            };
            if (std::optional<const Value&> d = o->find(names::kSceneryData); d && d->kind() == ValueKind::Struct)
            {
                p.col = int_or(d->field(names::kDataCol));
                p.row = int_or(d->field(names::kDataRow));
                if (const auto h = get_int(d->field(names::kDataHeight)); h && *h != kUnsetBaseHeight)
                    p.base_height = static_cast<i32>(*h);
                p.rotation = int_or(d->field(names::kDataDirection));
                p.quadrant = int_or(d->field(names::kDataCorner));
                p.height_adjust = get_float(d->field(names::kDataAdjust));
            }
            if (std::optional<const Value&> b = o->find(names::kSceneryBehaviours); b && b->kind() == ValueKind::List)
                p.behaviour_count = static_cast<u32>(b->items().size());
            if (std::optional<const Value&> m = o->find(names::kSceneryMotions); m && m->kind() == ValueKind::List && !m->items().empty() && m->items().front().kind() == ValueKind::Struct)
                p.motion_time = units::Seconds { float_or(m->items().front().field(names::kSceneryMotionTime)) };
            return p;
        }

        Weather read_weather(const DecodedObject* o)
        {
            const i32 raw_type = int_or(o->find("Type"));
            const i32 raw_forecast = int_or(o->find("ForecastType"));
            Weather w {
                .type = weather_type_from(raw_type),
                .raw_type = raw_type,
                .forecast = weather_type_from(raw_forecast),
                .raw_forecast = raw_forecast,
                .climate = int_or(o->find("Climate")),
                .temperature = { float_or(o->find("Temperature")) },
                .forecast_temperature = float_or(o->find("ForecastTemperature")),
                .forecast_delay = float_or(o->find("ForecastDelay")),
                .sequence_delay = float_or(o->find("SequenceDelay")),
                .wind_speed = float_or(o->find("WindSpeed")),
                .wind_acceleration = float_or(o->find("WindAccel")),
                .overlay = int_or(o->find("Overlay")),
                .forecast_overlay = int_or(o->find("ForecastOverlay")),
                .colour = int_or(o->find("Colour")),
                .forecast_colour = int_or(o->find("ForecastColour")),
                .sound = int_or(o->find("SoundType")),
                .forecast_sound = int_or(o->find("ForecastSound")),
                .thunder_time = get_float(o->find("ThunderTime")),
            };
            if (std::optional<const Value&> f = o->find("FogSetting"); f && f->kind() == ValueKind::Struct)
            {
                w.fog = FogSetting {
                    .colour = colour_of(f->field("FColourValue")),
                    .far = float_or(f->field("Far")),
                    .near = float_or(f->field("Near")),
                    .shadow_damper = float_or(f->field("ShadowDamper")),
                };
            }
            if (std::optional<const Value&> c = o->find("CloudSetting"); c && c->kind() == ValueKind::Struct)
            {
                w.cloud_colours = { colour_of(c->field("ColourValue1")), colour_of(c->field("ColourValue2")) };
            }
            if (std::optional<const Value&> c = o->find("ColourSetting"); c && c->kind() == ValueKind::Struct)
            {
                w.light_colours = { colour_of(c->field("AColourValue")), colour_of(c->field("DColourValue")), colour_of(c->field("SColourValue")) };
            }
            return w;
        }

        WorldTime read_time(const DecodedObject* o)
        {
            const auto mode = get_int(o->find("DayNightMode"));
            return WorldTime {
                .day_fraction = float_or(o->find("DayNightTime")),
                .time = { float_or(o->find("Time")) },
                .time_origin = { float_or(o->find("ZeroTime")) },
                .day_night_mode = mode ? std::optional(static_cast<i32>(*mode)) : std::nullopt,
                .day_fraction_as_rendered = get_float(o->find("DayNightTimeAsRendered")),
            };
        }

        WorldPoint3 point_of(std::optional<const Value&> v) noexcept
        {
            WorldPoint3 p;
            if (v && v->floats().size() >= 3)
            {
                p = { v->floats()[0], v->floats()[1], v->floats()[2] };
            }
            return p;
        }

    } // namespace

    std::expected<WorldModel, Error> load_world(const SaveFile* file, const ObjectIndex* index)
    {
        WorldModel m;
        Issues issues;
        Resolver resolver(file, index);

        // 1. The kind of object each class holds; a path class also names its kind of path.
        std::vector<Kind> kinds(file->classes.size(), Kind::None);
        std::vector<std::optional<PathKind>> path_class_kind(file->classes.size());
        for (usize i = 0; i < file->classes.size(); ++i)
        {
            const auto name = file->classes[i].name;
            if (name == names::kTerrainClass)
                kinds[i] = Kind::Terrain;
            else if (name == names::kWaterClass)
                kinds[i] = Kind::Water;
            else if (name == names::kQueueLineClass)
                kinds[i] = Kind::QueueLine;
            else if (name == names::kSceneryClass || name == names::kDesignSceneryClass)
                kinds[i] = Kind::Scenery;
            else if (name == names::kBinClass)
                kinds[i] = Kind::Bin;
            else if (name == names::kFlowerBedClass)
                kinds[i] = Kind::FlowerBed;
            else if (name == names::kSignClass)
                kinds[i] = Kind::Sign;
            else if (name == names::kBenchClass)
                kinds[i] = Kind::Bench;
            else if (name == names::kPhotoSpotClass)
                kinds[i] = Kind::PhotoSpot;
            else if (std::ranges::contains(names::kUseClasses, name))
                kinds[i] = Kind::UsePoint;
            else if (name == names::kSpeakerClass)
                kinds[i] = Kind::Speaker;
            else if (name == names::kWeatherClass)
                kinds[i] = Kind::Weather;
            else if (name == names::kSkyClass)
                kinds[i] = Kind::Sky;
            else if (name == names::kTimeClass)
                kinds[i] = Kind::Time;
            else if (name == names::kCameraClass)
                kinds[i] = Kind::Camera;
            else if (name == names::kPoolClass)
                kinds[i] = Kind::Pool;
            else if (name == names::kComplexClass)
                kinds[i] = Kind::PoolComplex;
            else if (name == names::kRoomClass)
                kinds[i] = Kind::ChangingRoom;
            else if (name == names::kWaterfallClass)
                kinds[i] = Kind::Waterfall;
            else if (name == names::kEnclosureClass)
                kinds[i] = Kind::Enclosures;
            else if (name == names::kFenceUpkeepClass)
                kinds[i] = Kind::FenceUpkeep;
            else if (name == names::kAdvertClass)
                kinds[i] = Kind::Adverts;
            else if (std::ranges::find(names::kPathClasses, name) != std::end(names::kPathClasses))
            {
                kinds[i] = Kind::Path;
                path_class_kind[i] = class_path_kind(name);
            }
        }

        // 2. Read each object of a kind known here; a park holds one of each singleton.
        bool have_terrain = false, have_water = false, have_weather = false, have_sky = false, have_time = false, have_camera = false;
        std::vector<u64> path_scenery; // parallel to m.paths: link id or 0
        {
            const auto singleton = [&](bool& seen, const DecodedObject& o) {
                if (seen)
                {
                    issues.add(WorldIssueKind::DuplicateSingleton, o.id);
                    return false;
                }
                seen = true;
                return true;
            };

            for (const auto& obj : file->objects)
            {
                const Kind kind = kinds[obj.class_index];
                if (kind == Kind::None)
                    continue;
                auto decoded = decode_object(file, &obj);
                if (!decoded)
                    return std::unexpected(decoded.error());
                const DecodedObject& o = *decoded;

                switch (kind)
                {
                    case Kind::None:
                        break;
                    case Kind::Terrain:
                    {
                        if (!singleton(have_terrain, o))
                            break;
                        if (const auto blob = get_blob(o.find(names::kTerrainBlob)))
                        {
                            if (auto g = decode_terrain(*blob))
                                m.terrain = std::move(*g);
                            else
                                issues.add(WorldIssueKind::BadTerrainBlob, o.id);
                        }
                        else
                        {
                            issues.add(WorldIssueKind::BadTerrainBlob, o.id);
                        }
                        if (const auto blob = get_blob(o.find(names::kSkirtBlob)))
                        {
                            if (auto trees = decode_skirt_trees(*blob))
                            {
                                m.skirt_trees.reserve(trees->size());
                                for (const auto& t : *trees)
                                {
                                    m.skirt_trees.push_back({ t.scenery_ref, t.position, { } });
                                }
                            }
                            else
                            {
                                issues.add(WorldIssueKind::BadSkirtBlob, o.id);
                            }
                        }
                        if (const auto blob = get_blob(o.find(names::kBlockingBlob)))
                        {
                            m.blocking_scenery.assign(blob->begin(), blob->end());
                        }
                        break;
                    }
                    case Kind::Water:
                    {
                        if (!singleton(have_water, o))
                            break;
                        if (const auto blob = get_blob(o.find(names::kWaterBlob)))
                        {
                            if (auto w = decode_water(*blob))
                                m.water = std::move(*w);
                            else
                                issues.add(WorldIssueKind::BadWaterBlob, o.id);
                        }
                        else
                        {
                            issues.add(WorldIssueKind::BadWaterBlob, o.id);
                        }
                        break;
                    }
                    case Kind::Path:
                    {
                        PathTile t = read_path(&o, &resolver);
                        const auto expected_kind = path_class_kind[obj.class_index];
                        if (expected_kind && *expected_kind != t.kind)
                            issues.add(WorldIssueKind::PathKindMismatch, o.id);
                        path_scenery.push_back(t.elevation ? t.elevation->scenery_ref : 0);
                        m.paths.push_back(std::move(t));
                        break;
                    }
                    case Kind::QueueLine:
                    {
                        m.queue_lines.push_back(
                            {
                                .id = o.id,
                                .head_ref = get_ref(o.find(names::kQueueHead)).value_or(0),
                                .length = int_or(o.find(names::kQueueSize)),
                                .ride_ref = get_ref(o.find(names::kQueueRide)).value_or(0),
                                .station_index = int_or(o.find(names::kQueueStation)),
                            });
                        break;
                    }
                    case Kind::Scenery:
                        m.objects.push_back(read_scenery(&o));
                        break;
                    case Kind::Bin:
                    {
                        // Never emptied is stored as a time before the park began.
                        const auto emptied = get_float(o.find(names::kBinEmptied));
                        m.use_points.push_back({ .id = o.id, .object_ref = get_ref(o.find(names::kBehaviourOwner)).value_or(0) });
                        m.bins.push_back(
                            {
                                .object_ref = get_ref(o.find(names::kBehaviourOwner)).value_or(0),
                                .capacity = float_or(o.find(names::kBinCapacity)),
                                .contents = float_or(o.find(names::kBinContents)),
                                .last_emptied = emptied && *emptied >= 0 ? emptied : std::nullopt,
                            });
                        break;
                    }
                    case Kind::FlowerBed:
                        m.flower_beds.push_back({ .object_ref = get_ref(o.find(names::kBehaviourOwner)).value_or(0), .water = float_or(o.find(names::kFlowerBedWater), -1) });
                        break;
                    case Kind::Sign:
                    {
                        m.signs.push_back(
                            {
                                .object_ref = get_ref(o.find(names::kBehaviourOwner)).value_or(0),
                                .kind = int_or(o.find(names::kSignKind)),
                                .text = string_or(o.find(names::kSignText)),
                            });
                        break;
                    }
                    case Kind::Bench:
                        if (const auto owner = get_ref(o.find(names::kBehaviourOwner)))
                        {
                            m.benches.push_back(*owner);
                            m.use_points.push_back({ .id = o.id, .object_ref = *owner });
                        }
                        break;
                    case Kind::PhotoSpot:
                        m.item_setups.push_back({ .object_ref = get_ref(o.find(names::kBehaviourOwner)).value_or(0), .name = string_or(o.find(names::kPhotoSpotName)) });
                        [[fallthrough]];
                    case Kind::UsePoint:
                        if (const auto owner = get_ref(o.find(names::kBehaviourOwner)))
                            m.use_points.push_back({ .id = o.id, .object_ref = *owner, .stamp_colour = get_int(o.find(names::kStampColour)).transform([](i64 c) { return static_cast<i32>(c); }) });
                        break;
                    case Kind::Speaker:
                        m.item_setups.push_back({ .object_ref = get_ref(o.find(names::kBehaviourOwner)).value_or(0), .name = string_or(o.find(names::kSpeakerName)), .music = string_or(o.find(names::kSpeakerMusic)), .volume = std::clamp(int_or(o.find(names::kSpeakerVolume), 3), 1, 3), .playing = int_or(o.find(names::kSpeakerState)) == 0 });
                        break;
                    case Kind::Weather:
                        if (singleton(have_weather, o))
                            m.weather = read_weather(&o);
                        break;
                    case Kind::Sky:
                        if (singleton(have_sky, o))
                        {
                            if (const auto v = get_int(o.find(names::kSkyIndex)))
                                m.sky_background = static_cast<i32>(*v);
                        }
                        break;
                    case Kind::Time:
                        if (singleton(have_time, o))
                            m.time = read_time(&o);
                        break;
                    case Kind::Camera:
                        if (singleton(have_camera, o))
                        {
                            m.camera = Camera { point_of(o.find(names::kCameraPos)), point_of(o.find(names::kCameraOr)) };
                        }
                        break;
                    case Kind::Pool:
                        if (get_bool(o.find(names::kPoolPrototype)).value_or(false))
                            break;
                        m.pool_segments.push_back({ .id = o.id, .col = int_or(o.find(names::kPoolCol)), .row = int_or(o.find(names::kPoolRow)), .type = int_or(o.find(names::kPoolType), -1), .surface = int_or(o.find(names::kPoolSurface)), .depth = int_or(o.find(names::kPoolDepth)), .special = int_or(o.find(names::kPoolSpecial)), .side = int_or(o.find(names::kPoolSide)), .flags = int_or(o.find(names::kPoolFlags)), .complex = int_or(o.find(names::kPoolComplexIndex)) });
                        if (get_bool(o.find(names::kPoolGroundKept)).value_or(false))
                        {
                            auto& ground = m.pool_segments.back().ground.emplace();
                            for (usize i = 0; i < ground.size(); ++i)
                                ground[i] = static_cast<f32>(int_or(o.find(names::kPoolGround[i])));
                        }
                        if (m.pool_segments.back().type == 0)
                            m.pool_water.push_back({ m.pool_segments.back().col, m.pool_segments.back().row, m.pool_segments.back().surface, m.pool_segments.back().depth });
                        break;
                    case Kind::PoolComplex:
                    {
                        const PoolComplexState missing { };
                        m.pool_complexes.push_back(
                            { .index = int_or(o.find(names::kComplexIndex)),
                              .ticket = { get_int(o.find(names::kComplexTicket)).value_or(0) },
                              .name = string_or(o.find(names::kComplexName)),
                              .wave_height = float_or(o.find(names::kComplexWaveHeight), missing.wave_height),
                              .wave_frequency = { float_or(o.find(names::kComplexWaveFrequency), missing.wave_frequency.value) },
                              .wave_on = { float_or(o.find(names::kComplexWaveOn), missing.wave_on.value) },
                              .wave_every = { float_or(o.find(names::kComplexWaveEvery), missing.wave_every.value) },
                              .dirt = float_or(o.find(names::kComplexDirt), 0) });
                        break;
                    }
                    case Kind::ChangingRoom:
                    {
                        if (get_bool(o.find(names::kPoolPrototype)).value_or(false))
                            break;
                        std::vector<IntervalStats> intervals;
                        if (const auto list = o.find(names::kRoomIntervals); list && list->kind() == ValueKind::List)
                            for (const Value& v : list->items())
                                intervals.push_back({ .guests = get_int(v.field(names::kIntervalGuests)).value_or(0), .income = { get_int(v.field(names::kIntervalIncome)).value_or(0) }, .losses = { get_int(v.field(names::kIntervalLosses)).value_or(0) } });
                        m.changing_rooms.push_back(
                            {
                                .id = o.id,
                                .object_ref = get_ref(o.find(names::kRoomScenery)).value_or(0),
                                .segment = get_ref(o.find(names::kRoomSegment)).value_or(0),
                                .open = get_int(o.find(names::kRoomState)) == names::kRoomOpen,
                                .fluid = int_or(o.find(names::kRoomFluid)),
                                .guests = get_int(o.find(names::kRoomGuests)).value_or(0),
                                .takings = { get_int(o.find(names::kRoomTakings)).value_or(0) },
                                // The broken-down bit of every attraction's flags: a mechanic called to inspect sets a
                                // repair status too, so the status alone does not tell.
                                .broken = (get_int(o.find(names::kRoomFlags)).value_or(0) & AttractionCommon::kBrokenDown) != 0,
                                .inspect_every = int_or(o.find(names::kRoomInspectEvery), ChangingRoomState { }.inspect_every),
                                .since_inspection = core::none_if_negative(units::Seconds { float_or(o.find(names::kRoomSinceInspection), -1) }),
                                .fluid_left = { std::clamp(float_or(o.find(names::kRoomFluidLeft), 1), 0.0f, 1.0f) },
                                .build_time = { float_or(o.find(names::kRoomBuilt)) },
                                .popularity = float_or(o.find(names::kRoomPopularity)),
                                .satisfaction = float_or(o.find(names::kRoomSatisfaction)),
                                .intervals = std::move(intervals),
                            });
                        break;
                    }
                    case Kind::Waterfall:
                    {
                        Waterfall& fall = m.waterfalls.emplace_back(
                            Waterfall {
                                .lip_left = point_of(o.find(names::kWaterfallLipLeft)),
                                .lip_right = point_of(o.find(names::kWaterfallLipRight)),
                                .top = point_of(o.find(names::kWaterfallTop)),
                                .bottom = point_of(o.find(names::kWaterfallBottom)),
                                .flow = point_of(o.find(names::kWaterfallFlow)),
                            });
                        // The list has spare slots past the count, holding leftovers.
                        const auto tiles = o.find(names::kWaterfallCarvedTiles);
                        if ((get_int(o.find(names::kWaterfallFlags)).value_or(0) & names::kWaterfallCarved) == 0 || !tiles || tiles->kind() != ValueKind::List)
                            break;
                        const usize count = static_cast<usize>(std::clamp<i64>(get_int(o.find(names::kWaterfallCarvedCount)).value_or(0), 0, static_cast<i64>(tiles->items().size())));
                        for (const Value& t : tiles->items().first(count))
                        {
                            CarvedTile& carved = fall.carved.emplace_back(CarvedTile { .tile = { int_or(t.field(names::kCarvedCol)), int_or(t.field(names::kCarvedRow)) } });
                            for (usize i = 0; i < carved.corners.size(); ++i)
                                carved.corners[i] = float_or(t.field(names::kCarvedCorners[i]));
                        }
                        break;
                    }
                    case Kind::Enclosures:
                    {
                        EnclosureMap& e = m.enclosures;
                        e.cols = std::max(0, int_or(o.find(names::kEnclosureCols)));
                        e.rows = std::max(0, int_or(o.find(names::kEnclosureRows)));
                        if (const auto regions = o.find(names::kEnclosureRegions); regions && regions->kind() == ValueKind::List)
                            for (const Value& r : regions->items())
                                e.fences.push_back(get_bool(r.field(names::kEnclosureValid)).value_or(false) ? resolver.surface(get_ref(r.field(names::kEnclosureEntry)).value_or(0)) : std::string());
                        const auto tiles = o.find(names::kEnclosureTiles);
                        // A grid that does not fit its size is left empty.
                        if (!tiles || tiles->kind() != ValueKind::List || tiles->items().size() != static_cast<usize>(e.cols) * static_cast<usize>(e.rows))
                        {
                            e = { };
                            break;
                        }
                        e.tiles.reserve(tiles->items().size());
                        e.wear.reserve(tiles->items().size());
                        for (const Value& t : tiles->items())
                        {
                            const auto region = core::none_if_negative(int_or(t.field(names::kEnclosureTileRegion), -1));
                            // A tile of a place unused, or of none, is outside.
                            e.tiles.push_back(region && static_cast<usize>(*region) < e.fences.size() && !e.fences[static_cast<usize>(*region)].empty() ? region : std::nullopt);
                            const i32 wear = int_or(t.field(names::kEnclosureTileWear));
                            e.wear.push_back(e.tiles.back() && wear >= 0 && wear <= std::to_underlying(FenceWear::Broken) ? static_cast<FenceWear>(wear) : FenceWear::Sound);
                        }
                        break;
                    }
                    case Kind::FenceUpkeep:
                    {
                        const auto since_breakdown = get_float(o.find(names::kFenceSinceBreakdown));
                        // The clocks of a fence never broken, or with no mechanic sent, stand at nought.
                        const auto clock = [&](std::string_view name) {
                            const f32 t = float_or(o.find(name));
                            return t > 0 ? std::optional(units::Seconds { t }) : std::nullopt;
                        };
                        const auto status = static_cast<RepairStatus>(int_or(o.find(names::kFenceRepair)));
                        const f32 since_reminder = std::max(float_or(o.find(names::kFenceSinceReminder)), 0.0f);
                        m.fence_upkeep.push_back(
                            {
                                .region = int_or(o.find(names::kFenceRegion), -1),
                                .inspection_interval = int_or(o.find(names::kFenceInterval)),
                                .reliability = std::clamp(get_float(o.find(names::kFenceReliability)).value_or(1), 0.0f, 1.0f),
                                .since_inspection = std::max(get_float(o.find(names::kFenceSinceInspection)).value_or(0), 0.0f),
                                .since_breakdown = since_breakdown >= 0.0f ? since_breakdown : std::nullopt, // Below nought: never broken
                                .since_reminder = status != RepairStatus::Fine ? std::optional(units::Seconds { since_reminder }) : std::nullopt, // A whole fence's is a leftover
                                .repair = {
                                    .status = status,
                                    .flags = int_or(o.find(names::kFenceRepairFlags)),
                                    .since_mechanic_sent = clock(names::kFenceSinceSent),
                                    .since_breakdown_alert = clock(names::kFenceSinceAlert),
                                    .since_handled = { std::max(float_or(o.find(names::kFenceSinceHandled)), 0.0f) },
                                    .recheck = { std::max(float_or(o.find(names::kFenceRecheck)), 0.0f) },
                                },
                            });
                        break;
                    }
                    case Kind::Adverts:
                    {
                        // A list item is the one-field struct, or that field's value alone.
                        const auto text = [](const Value& v, std::string_view field) { return v.kind() == ValueKind::Struct ? string_or(v.field(field)) : string_or(v); };
                        if (const auto brands = o.find(names::kAdvertBrands); brands && brands->kind() == ValueKind::List)
                            for (const Value& b : brands->items())
                                m.adverts.brands.push_back(text(b, names::kAdvertBrandName));
                        // Each picture's files, of which only the first is shown.
                        if (const auto pictures = o.find(names::kAdvertPictures); pictures && pictures->kind() == ValueKind::List)
                            for (const Value& p : pictures->items())
                            {
                                const auto files = p.kind() == ValueKind::Struct ? p.field(names::kAdvertPictureFiles) : std::optional<const Value&>(p);
                                m.adverts.pictures.push_back(files && files->kind() == ValueKind::List && !files->items().empty() ? text(files->items().front(), names::kAdvertPictureFile) : std::string { });
                            }
                        break;
                    }
                }
            }
        }

        if (!have_terrain)
            issues.add(WorldIssueKind::MissingTerrain);

        // 3. Asset symbols.
        for (auto& p : m.objects)
        {
            p.symbol = resolver.symbol(p.definition_ref);
            p.overlay = resolver.overlay(p.definition_ref);
        }
        for (auto& t : m.skirt_trees)
        {
            // A skirt tree refers to a placed object, whose own definition names the asset.
            if (const auto obj = index->find(t.scenery_ref))
            {
                if (const auto d = decode_object(file, &*obj))
                {
                    t.symbol = resolver.symbol(get_ref(d->find(names::kSceneryDefinition)).value_or(0));
                }
            }
        }

        // 4. Heights and water checked against the terrain grid.
        const TerrainGrid& g = m.terrain;
        for (const auto& c : g.cells)
        {
            for (const f32 h : c.corners)
            {
                if (!std::isfinite(h))
                {
                    issues.add(WorldIssueKind::NonFiniteHeight);
                    break;
                }
            }
        }
        if (have_water && !g.empty() && (m.water.width != g.width || m.water.height != g.height))
            issues.add(WorldIssueKind::WaterSizeMismatch);
        for (const auto& body : m.water.bodies)
        {
            for (const auto& t : body.tris)
            {
                if (t.triangle > 1)
                {
                    issues.add(WorldIssueKind::WaterBadTriangle);
                    continue;
                }
                if (g.empty())
                    continue;
                if (!g.contains(t.col, t.row))
                {
                    issues.add(WorldIssueKind::WaterTileOutOfRange);
                    continue;
                }
                const auto mask = expected_water_mask(&g, body.level, { t.col, t.row }, t.triangle);
                if (mask && *mask != t.mask)
                    issues.add(WorldIssueKind::WaterMaskMismatch);
            }
        }

        // 5. Placed objects and paths checked against the grid, and raised paths against the scenery under them.
        {
            struct Cell
            {
                i32 col = 0;
                i32 row = 0;
            };
            std::unordered_map<u64, Cell> placed;
            placed.reserve(m.objects.size());
            for (const auto& p : m.objects)
                placed.emplace(p.id, Cell { .col = p.col, .row = p.row });
            for (const auto& p : m.objects)
            {
                if (!g.empty() && !g.contains(p.col, p.row))
                    issues.add(WorldIssueKind::ObjectOutOfRange, p.id);
            }
            for (usize i = 0; i < m.paths.size(); ++i)
            {
                const auto& t = m.paths[i];
                if (!g.empty() && !g.contains(t.col, t.row))
                    issues.add(WorldIssueKind::PathTileOutOfRange, t.id);
                // Only elevated paths are checked: queue pieces carry link ids that mostly do not resolve.
                if (t.kind == PathKind::Flying && path_scenery[i] != 0)
                {
                    const auto it = placed.find(path_scenery[i]);
                    if (it == placed.end())
                        issues.add(WorldIssueKind::PathSceneryDangling, t.id);
                    else if (it->second.col != t.col || it->second.row != t.row)
                        issues.add(WorldIssueKind::PathSceneryMismatch, t.id);
                }
            }
        }

        m.issues = issues.take();
        return m;
    }

} // namespace rct3::save::model
