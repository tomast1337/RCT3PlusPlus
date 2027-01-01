// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ride model tests. Every save here is built in code with invented values and invented asset names.
#include "save/model/rides.hpp"

#include "core/types.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <doctest/doctest.h>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

using namespace rct3::save;
using namespace rct3::save::model;

namespace
{

    struct Bytes
    {
        std::vector<std::byte> v;
        Bytes& put(const void* p, usize n)
        {
            const auto* b = static_cast<const std::byte*>(p);
            v.insert(v.end(), b, b + n);
            return *this;
        }
        Bytes& put_u8(u8 x)
        {
            return put(&x, 1);
        }
        Bytes& put_u16(u16 x)
        {
            return put(&x, 2);
        }
        Bytes& put_u32(u32 x)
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
    };

    struct Attr
    {
        std::string name, type;
        u32 size = 0;
        std::vector<Attr> children;
    };

    Attr attr_i32(const char* n)
    {
        return { n, "int32", 4, { } };
    }
    Attr attr_u32(const char* n)
    {
        return { n, "uint32", 4, { } };
    }
    Attr attr_f32(const char* n)
    {
        return { n, "float32", 4, { } };
    }
    Attr flag(const char* n)
    {
        return { n, "bool", 1, { } };
    }
    Attr ref(const char* n)
    {
        return { n, "reference", 8, { } };
    }
    Attr str(const char* n)
    {
        return { n, "string", 0, { } };
    }
    Attr vec3(const char* n)
    {
        return { n, "vector3", 12, { } };
    }
    Attr ref_list(const char* n)
    {
        return { n, "list", 0, { { "r", "reference", 8, { } } } };
    }
    Attr int_list(const char* n)
    {
        return { n, "list", 0, { { "n", "int32", 4, { } } } };
    }
    Attr structure(const char* n, std::vector<Attr> kids)
    {
        u32 size = 0;
        for (const auto& k : kids)
        {
            if (k.size == 0)
            {
                size = 0;
                break;
            }
            size += k.size;
        }
        return { n, "struct", size, std::move(kids) };
    }
    Attr colours(const char* n)
    {
        return structure(n, { attr_i32("COL0"), attr_i32("COL1"), attr_i32("COL2") });
    }

    void write_attr(Bytes* b, Attr a)
    {
        b->name(a.name).name(a.type).put_u32(a.size).put_u32(static_cast<u32>(a.children.size()));
        for (const auto& c : a.children)
            write_attr(b, c);
    }

    // Default bytes for an attribute nobody set: zeros, empty lists, empty strings.
    void write_default(Bytes* b, Attr a)
    {
        if (a.size > 0)
        {
            for (u32 i = 0; i < a.size; ++i)
                b->put_u8(0);
        }
        else if (a.type == "string")
        {
            Bytes p;
            p.put_u32(0xEFEFEFEFu);
            b->blob(&p);
        }
        else if (a.type == "list" || a.type == "array")
        {
            Bytes p;
            p.put_u32(0);
            b->blob(&p);
        }
        else
        {
            b->put_u32(0);
        }
    }

    // An object under construction: attribute values by name (already encoded as the attribute's payload).
    struct Obj
    {
        std::string cls;
        u64 id;
        std::map<std::string, Bytes> set;
        Obj& i(std::string n, i32 x)
        {
            set[n] = Bytes().put_u32(static_cast<u32>(x));
            return *this;
        }
        Obj& u(std::string n, u32 x)
        {
            set[n] = Bytes().put_u32(x);
            return *this;
        }
        Obj& f(std::string n, f32 x)
        {
            set[n] = Bytes().put_f32(x);
            return *this;
        }
        Obj& b(std::string n, bool x)
        {
            set[n] = Bytes().put_u8(x ? 1 : 0);
            return *this;
        }
        Obj& r(std::string n, u64 x)
        {
            set[n] = Bytes().put_u64(x);
            return *this;
        }
        Obj& s(std::string n, std::u16string x)
        {
            Bytes p;
            p.put_u32(0xEFEFEFEFu);
            for (const auto c : x)
                p.put_u16(c);
            set[n] = Bytes().blob(&p);
            return *this;
        }
        Obj& refs(std::string n, std::vector<u64> ids)
        {
            Bytes p;
            p.put_u32(static_cast<u32>(ids.size()));
            for (const auto x : ids)
                p.put_u64(x);
            set[n] = Bytes().blob(&p);
            return *this;
        }
        Obj& ints(std::string n, std::vector<i32> xs)
        {
            Bytes p;
            p.put_u32(static_cast<u32>(xs.size()));
            for (const auto x : xs)
                p.put_u32(static_cast<u32>(x));
            set[n] = Bytes().blob(&p);
            return *this;
        }
        Obj& raw(std::string n, Bytes x)
        {
            set[n] = std::move(x);
            return *this;
        }
    };

    struct Schema
    {
        std::map<std::string, std::vector<Attr>> classes;
    };

    struct World
    {
        std::vector<std::byte> bytes;
        SaveFile file;
        std::unique_ptr<ObjectIndex> index;
        RideModel model;
    };

    std::unique_ptr<World> build(const Schema* schema, std::vector<Obj> objects)
    {
        auto w = std::make_unique<World>();
        Bytes b;
        std::vector<std::string> order;
        b.put_u32(static_cast<u32>(schema->classes.size()));
        for (const auto& [name, attrs] : schema->classes)
        {
            order.push_back(name);
            b.name(name).put_u32(static_cast<u32>(attrs.size()));
            for (const auto& a : attrs)
                write_attr(&b, a);
        }
        b.put_u32(static_cast<u32>(objects.size()));
        for (const auto& o : objects)
        {
            u32 ci = 0;
            for (u32 k = 0; k < order.size(); ++k)
            {
                if (order[k] == o.cls)
                    ci = k;
            }
            b.put_u32(ci).put_u64(o.id);
            for (const auto& a : schema->classes.at(o.cls))
            {
                const auto it = o.set.find(a.name);
                if (it != o.set.end())
                    b.cat(&it->second);
                else
                    write_default(&b, a);
            }
        }
        w->bytes = std::move(b.v);
        auto file = read_save(w->bytes);
        REQUIRE(file);
        w->file = std::move(*file);
        w->index = std::make_unique<ObjectIndex>(&w->file);
        auto model = load_rides(&w->file, &*w->index);
        REQUIRE(model);
        w->model = std::move(*model);
        return w;
    }

    Schema ride_schema()
    {
        Schema s;
        const Attr stations = { "RideStations", "list", 0, { ref("Entrance"), attr_f32("EntranceTimeRemaining"), ref("Exit"), attr_f32("ExitTimeRemaining"), ref("QueueLine"), attr_f32("m_queueTimeSecs") } };
        const auto results = [](const char* n) { return structure(n, { attr_f32("MaxSpeed"), attr_f32("RideLength"), attr_i32("NDrops"), structure("CornerCounts", { attr_i32("n90"), attr_i32("n180"), attr_i32("n270"), attr_i32("n360") }), attr_u32("Valid") }); };
        s.classes["TrackedRideInstance"] = {
            ref("AIDDatabaseEntry"),
            str("Name"),
            attr_i32("State"),
            attr_u32("Flags"),
            attr_i32("OpMode"),
            attr_i32("TicketPrice"),
            attr_i32("Direction"),
            ref("Track"),
            ref_list("Trains"),
            attr_i32("NTrains"),
            attr_i32("NCarsPerTrain"),
            str("TrackedRideSymbolName"),
            str("TrackedRideOverlayName"),
            stations,
            ref("RideStationsObj"),
            structure("RideAssessmentResults", { flag("AssessmentIsValid"), vec3("AssessmentRatings"), attr_f32("AssessmentReliability"), attr_f32("AssessmentUnderCover"), attr_f32("AssessmentValue") }),
            structure("TrackedRideStats", { structure("TrackedRideTesting", { results("Results"), results("SavedTrackedRideTestResults") }) }),
            int_list("m_downTimeCounters"),
            attr_f32("m_reliability"),
            attr_f32("TimeSinceLastInspection"),
            attr_i32("m_minutesSinceLastInspection"),
            attr_f32("FixedSpeed"),
            attr_i32("MinWaitTime"),
            attr_i32("m_breakdownType"),
            { "GraphSpeed", "graphedValue", 0, { } },
            colours("CarFlexiColours"),
            ref_list("BlockSections"),
            int_list("SortedTrains"),
            { "RideSeats", "list", 0, { attr_i32("TrainCarNo"), attr_i32("TrainCarSeatNo"), attr_i32("TrainNo") } },
            { "IntervalData", "list", 0, { attr_i32("GuestsPerInterval"), attr_i32("IncomePerInterval"), attr_i32("LossesPerInterval") } },
        };
        s.classes["RideStations"] = { stations };
        s.classes["QueueLine"] = { ref("HeadTile"), attr_i32("QueueSize"), ref("RideInstance"), attr_i32("StationIndex") };
        s.classes["PathQueue"] = { ref("QueueLine") };
        s.classes["Track"] = { attr_i32("Direction"), ref("FirstSegment"), flag("IsCircuit"), ref("LastSegment"), flag("Prototype"), colours("TrackFlexiColours"), ref("TrackedRideInstance") };
        s.classes["TrackSegment"] = { ref("Track"), ref("FirstPiece"), ref("LastPiece"), ref("NextSegment"), ref("PrevSegment") };
        s.classes["TrackPiece"] = {
            str("SYMBOLNAME"), ref("SIDDatabaseEntry"), ref("SceneryItem"), structure("SceneryItemDataField", { attr_i32("POSX"), attr_i32("POSZ"), attr_i32("HEIGHT"), attr_i32("DIRECTION"), attr_i32("CORNER") }), flag("Reversed"), attr_f32("StartDistance"), attr_f32("StartDistanceBackwardsSpline"), colours("FlexiColourField"), attr_i32("BrakeSpeed"), attr_i32("HoldingTime"), ref("Next"), ref("Prev"), ref("Segment"), ref("PlatformPiece"),
        };
        s.classes["TrackPlatformPiece"] = { ref("TrackPiece"), attr_u32("Flags"), structure("SceneryItemDataField", { attr_i32("POSX"), attr_i32("POSZ"), attr_i32("HEIGHT"), attr_i32("DIRECTION"), attr_i32("CORNER") }) };
        s.classes["RideTrainInstance"] = {
            ref("TrackedRideInstance"), ref_list("Cars"), attr_i32("WhichTrain"), attr_i32("State"), attr_f32("StateTime"), attr_f32("Distance"), attr_f32("Speed"), attr_i32("Station"), str("RideTrainSymbolName"), ref("FrontTrackPiece"), attr_f32("Mass"),
        };
        s.classes["RideCarInstance"] = {
            ref("RideTrainInstance"), attr_i32("WhichCar"), attr_i32("NCars"), attr_i32("WhichRideTrainCar"), attr_i32("State"), attr_i32("NumPeepsInCar"), attr_i32("CrashState"), structure("Stats", { attr_f32("Distance"), attr_f32("Speed"), vec3("Pos"), flag("PosValid"), ref("TrackPiece") }), vec3("Pos"), vec3("Vel"), vec3("AngVel"), attr_f32("ExplodeDuration"), attr_i32("BounceCount"),
        };
        s.classes["TrackedRidePersonInfo"] = { ref("Attraction"), ref("Person"), attr_i32("SeatIndex") };
        s.classes["StallInstance"] = { ref("AIDDatabaseEntry"), str("Name"), attr_i32("State"), attr_i32("TotalProfit"), str("StallSymbolName"), ref("Scenery"), attr_i32("Direction"), ref_list("ShopItems"), ref_list("ShopExtras") };
        s.classes["ShopItemInstance"] = { ref("CIDEntry"), attr_i32("Price"), attr_i32("TotalSold"), str("Name"), ref("Stall"), ref("SaleItem"), attr_i32("FlexiColour0"), attr_i32("Extras") };
        s.classes["ShopExtraInstance"] = { ref("CIDEntry"), attr_i32("Setting") };
        return s;
    }

    // Ids used by the fixtures.
    constexpr u64 kRide = 10, kTrack = 11, kSeg = 12, kA = 20, kB = 21, kC = 22, kStale = 9999;

    Obj piece(u64 id, const char16_t* sym, u64 next, u64 prev, i32 x, f32 dist)
    {
        Obj p { "TrackPiece", id, { } };
        p.s("SYMBOLNAME", sym).r("Next", next).r("Prev", prev).r("Segment", kSeg).f("StartDistance", dist);
        Bytes at;
        at.put_u32(static_cast<u32>(x)).put_u32(7).put_u32(static_cast<u32>(-3)).put_u32(2).put_u32(1);
        p.raw("SceneryItemDataField", at);
        return p;
    }

    std::vector<Obj> basic_track(u64 a_prev, u64 c_next)
    {
        Obj ride { "TrackedRideInstance", kRide, { } };
        ride.r("Track", kTrack).s("Name", u"Test Ride").i("State", 2).i("TicketPrice", 250).i("OpMode", 5);
        Obj track { "Track", kTrack, { } };
        track.r("FirstSegment", kSeg).r("LastSegment", kSeg).r("TrackedRideInstance", kRide).b("IsCircuit", false);
        Obj seg { "TrackSegment", kSeg, { } };
        seg.r("Track", kTrack).r("FirstPiece", kA).r("LastPiece", kC);
        return { ride, track, seg, piece(kC, u"Stub:tks", c_next, kB, 12, 8.0f), piece(kA, u"Straight:tks", kB, a_prev, 10, 0.0f), piece(kB, u"Curve:tks", kC, kA, 11, 4.0f) };
    }

} // namespace

TEST_CASE("an open three piece track loads in travel order")
{
    const auto schema = ride_schema();
    const auto w = build(&schema, basic_track(kStale, kStale));
    REQUIRE(w->model.rides.size() == 1);
    const auto& r = w->model.rides[0];
    CHECK(r.kind == RideKind::Tracked);
    CHECK(r.base.name == "Test Ride");
    CHECK(r.base.state == AttractionState::Open);
    CHECK(r.mode == OperatingMode::Shuttle);
    CHECK(r.ticket_price.value == 250); // hundredths
    REQUIRE(r.track.has_value());
    const auto& t = *r.track;
    REQUIRE(t.pieces.size() == 3);
    CHECK(t.pieces[0].id == kA);
    CHECK(t.pieces[1].id == kB);
    CHECK(t.pieces[2].id == kC);
    CHECK(t.pieces[0].symbol == "Straight:tks");
    CHECK(t.pieces[0].tile_x == 10);
    CHECK(t.pieces[0].tile_z == 7);
    CHECK(t.pieces[0].height == -3);
    CHECK(t.pieces[0].direction == 2);
    CHECK(t.pieces[0].corner == 1);
    CHECK(t.pieces[2].start_distance.value == 8.0f);
    CHECK_FALSE(t.circuit);
    CHECK_FALSE(t.truncated);
    REQUIRE(t.segments.size() == 1);
    CHECK(t.segments[0].piece_count == 3);
    CHECK(t.segments[0].owned_pieces == 3);
    const auto& d = w->model.diagnostics;
    CHECK(d.track_back_link_mismatch == 0);
    CHECK(d.truncated_tracks == 0);
    CHECK(d.open_ends_with_live_link == 0);
    CHECK(w->model.orphan_pieces == 0);
}

TEST_CASE("a closed circuit is derived from the chain, not the stored flag")
{
    auto objs = basic_track(kC, kA); // last links to first, first links back
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& t = *w->model.rides[0].track;
    CHECK(t.circuit); // IsCircuit is stored false in the fixture
    CHECK(t.segments[0].closed);
    CHECK_FALSE(t.truncated);
}

TEST_CASE("only one end linking back is not a circuit")
{
    const auto schema = ride_schema();
    const auto w = build(&schema, basic_track(kStale, kA));
    const auto& t = *w->model.rides[0].track;
    CHECK_FALSE(t.circuit);
    CHECK(w->model.diagnostics.open_ends_with_live_link == 1);
}

TEST_CASE("a cycle in the next chain terminates and marks the track truncated")
{
    auto objs = basic_track(kStale, kB); // C -> B -> C ...
    // Make C no longer the segment's last piece: point LastPiece at an id that is never reached.
    for (auto& o : objs)
    {
        if (o.cls == "TrackSegment")
            o.r("LastPiece", 777);
    }
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& t = *w->model.rides[0].track;
    CHECK(t.pieces.size() == 3);
    CHECK(t.truncated);
    CHECK_FALSE(t.circuit);
    CHECK(w->model.diagnostics.truncated_tracks == 1);
}

TEST_CASE("a self linking piece does not loop forever")
{
    auto objs = basic_track(kStale, kStale);
    for (auto& o : objs)
    {
        if (o.cls == "TrackPiece" && o.id == kA)
            o.r("Next", kA);
        if (o.cls == "TrackSegment")
            o.r("LastPiece", 777);
    }
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& t = *w->model.rides[0].track;
    CHECK(t.pieces.size() == 1);
    CHECK(t.truncated);
}

TEST_CASE("pieces no track reaches are counted as orphans")
{
    auto objs = basic_track(kStale, kStale);
    objs.push_back(piece(40, u"Lost:tks", kStale, kStale, 1, 0));
    objs.back().r("Segment", kStale);
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    CHECK(w->model.orphan_pieces == 1);
    CHECK(w->model.rides[0].track->pieces.size() == 3);
}

TEST_CASE("missing attributes take defaults")
{
    Schema s;
    s.classes["TrackedRideInstance"] = { str("Name") };
    Obj r { "TrackedRideInstance", 5, { } };
    r.s("Name", u"Bare");
    const auto w = build(&s, { r });
    REQUIRE(w->model.rides.size() == 1);
    const auto& ride = w->model.rides[0];
    CHECK(ride.base.name == "Bare");
    CHECK(ride.base.state == AttractionState::Closed);
    CHECK_FALSE(ride.options.fixed_speed);
    CHECK_FALSE(ride.options.min_wait);
    CHECK(ride.breakdown.reliability == 100);
    CHECK_FALSE(ride.breakdown.station);
    CHECK_FALSE(ride.base.time_since_crash);
    CHECK_FALSE(ride.train_count);
    CHECK_FALSE(ride.track.has_value());
    CHECK(ride.stations.empty());
    CHECK_FALSE(ride.stats.last_lap.has_value());
}

TEST_CASE("uninitialised fill is masked or defaulted")
{
    Obj r { "TrackedRideInstance", 5, { } };
    Bytes assess;
    assess.put_u8(0).put_f32(std::bit_cast<f32>(0xCCCCCCCCu)).put_f32(std::bit_cast<f32>(0xCCCCCCCCu)).put_f32(std::bit_cast<f32>(0xCCCCCCCCu)).put_f32(std::bit_cast<f32>(0xCCCCCCCCu)).put_f32(std::bit_cast<f32>(0xCCCCCCCCu)).put_f32(std::bit_cast<f32>(0xCCCCCCCCu));
    r.raw("RideAssessmentResults", assess);
    // Last lap: valid word has junk in the upper bytes and bit 0 set. Current lap: junk but bit 0 clear.
    const auto results = [](f32 speed, u32 valid) {
        Bytes b;
        b.put_f32(speed).put_f32(0).put_u32(0).put_u32(0).put_u32(0).put_u32(0).put_u32(0).put_u32(valid);
        return b;
    };
    Bytes testing;
    const auto later_results = results(12.5f, 0x6EF301u);
    const auto stale_results = results(std::bit_cast<f32>(0xCCCCCCCCu), 0x6EF300u);
    testing.cat(&stale_results).cat(&later_results);
    r.raw("TrackedRideStats", testing);
    const auto schema = ride_schema();
    const auto w = build(&schema, { r });
    const auto& ride = w->model.rides[0];
    CHECK_FALSE(ride.assessment.valid);
    CHECK(ride.assessment.excitement == 0);
    CHECK(ride.assessment.value == 0);
    REQUIRE(ride.stats.current_lap.has_value());
    CHECK(ride.stats.current_lap->max_speed == 0); // fill pattern read as no data
    CHECK_FALSE(ride.stats.current_lap->valid);
    REQUIRE(ride.stats.last_lap.has_value());
    CHECK(ride.stats.last_lap->max_speed == 12.5f);
    CHECK(ride.stats.last_lap->valid);
}

TEST_CASE("stale references load as none")
{
    auto objs = basic_track(kStale, kStale);
    objs[0].r("Track", kStale);
    objs[0].refs("Trains", { kStale, 0 });
    objs[0].refs("BlockSections", { kStale, kStale });
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& r = w->model.rides[0];
    CHECK(r.track_id == 0);
    CHECK_FALSE(r.track.has_value());
    CHECK(r.trains.empty());
    CHECK(w->model.diagnostics.unresolved_tracks == 1);
    CHECK(w->model.diagnostics.unresolved_trains == 1); // the 0 entry is silently none
    REQUIRE(r.block_sections.size() == 2);
    CHECK(r.block_sections[0] == 0);
    CHECK(w->model.orphan_pieces == 3);
}

TEST_CASE("trains and cars keep their stored indices and unknown states")
{
    auto objs = basic_track(kStale, kStale);
    objs[0].refs("Trains", { 50, 51 });
    Obj t0 { "RideTrainInstance", 50, { } };
    t0.r("TrackedRideInstance", kRide).refs("Cars", { 60, 61, 62 }).i("WhichTrain", 0).i("State", 69).f("Distance", 3.5f);
    t0.s("RideTrainSymbolName", u"Invented:rit").r("FrontTrackPiece", kB);
    Obj t1 { "RideTrainInstance", 51, { } };
    t1.r("TrackedRideInstance", kRide).refs("Cars", { 63 }).i("WhichTrain", 1).i("State", 22);
    const auto car = [](u64 id, u64 train, i32 which, i32 count, i32 slot) {
        Obj c { "RideCarInstance", id, { } };
        c.r("RideTrainInstance", train).i("WhichCar", which).i("NCars", count).i("WhichRideTrainCar", slot).i("State", 1);
        return c;
    };
    objs.push_back(t0);
    objs.push_back(t1);
    objs.push_back(car(60, 50, 0, 3, 0));
    objs.push_back(car(61, 50, 1, 3, 5));
    objs.push_back(car(62, 50, 2, 3, 2));
    objs.push_back(car(63, 51, 0, 1, 0));
    objs.back().i("CrashState", 3);
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& r = w->model.rides[0];
    REQUIRE(r.trains.size() == 2);
    CHECK(static_cast<i32>(r.trains[0].state) == 69); // An unnamed number survives
    CHECK(r.trains[1].state == TrainState::Arriving);
    CHECK(r.trains[0].symbol == "Invented:rit");
    CHECK(r.trains[0].front_piece == kB);
    CHECK(r.trains[0].distance.value == 3.5f);
    REQUIRE(r.trains[0].cars.size() == 3);
    CHECK(r.trains[0].cars[1].design_slot == 5);
    CHECK(r.trains[0].cars[2].index == 2);
    REQUIRE(r.trains[1].cars.size() == 1);
    CHECK(r.trains[0].cars[0].crash == CarCrash::None);
    CHECK(r.trains[1].cars[0].crash == CarCrash::Gone);
    const auto& d = w->model.diagnostics;
    CHECK(d.train_index_mismatch == 0);
    CHECK(d.car_index_mismatch == 0);
    CHECK(d.car_count_mismatch == 0);
    CHECK(d.train_back_link_mismatch == 0);
    CHECK(d.car_back_link_mismatch == 0);
}

TEST_CASE("a car thrown off its track keeps where it flies, how fast, its landings and its time left; one gone or on its track none")
{
    auto objs = basic_track(kStale, kStale);
    objs[0].refs("Trains", { 50 });
    Obj t0 { "RideTrainInstance", 50, { } };
    t0.r("TrackedRideInstance", kRide).refs("Cars", { 60, 61, 62 }).i("WhichTrain", 0);
    objs.push_back(t0);
    const auto car = [](u64 id, i32 which, i32 crash) {
        Obj c { "RideCarInstance", id, { } };
        c.r("RideTrainInstance", 50).i("WhichCar", which).i("NCars", 3).i("CrashState", crash);
        c.raw("Pos", Bytes().put_f32(4.5f).put_f32(-1.25f).put_f32(30)).raw("Vel", Bytes().put_f32(0.5f).put_f32(2).put_f32(-3));
        c.raw("AngVel", Bytes().put_f32(0).put_f32(1.5f).put_f32(0)).f("ExplodeDuration", 6.25f).i("BounceCount", 1);
        return c;
    };
    objs.push_back(car(60, 0, 1));
    objs.push_back(car(61, 1, 2));
    objs.push_back(car(62, 2, 3));
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& cars = w->model.rides[0].trains.at(0).cars;
    REQUIRE(cars.size() == 3);
    REQUIRE(cars[0].wreck);
    CHECK(cars[0].wreck->position == std::array { 4.5f, -1.25f, 30.0f });
    CHECK(cars[0].wreck->velocity == std::array { 0.5f, 2.0f, -3.0f });
    CHECK(cars[0].wreck->spin == std::array { 0.0f, 1.5f, 0.0f });
    CHECK(cars[0].wreck->left.value == doctest::Approx(6.25f));
    CHECK(cars[0].wreck->landings == 1);
    CHECK(cars[1].wreck); // Burning where it lies
    CHECK_FALSE(cars[2].wreck);
}

TEST_CASE("a tracked ride's riders are listed by the seat each sits in; those of other rides are not")
{
    auto objs = basic_track(kStale, kStale);
    const auto rider = [](u64 id, u64 ride, u64 guest, i32 seat) {
        Obj p { "TrackedRidePersonInfo", id, { } };
        p.r("Attraction", ride).r("Person", guest).i("SeatIndex", seat);
        return p;
    };
    objs.push_back(rider(70, kRide, kA, 3)); // Any live object stands in for the guest
    objs.push_back(rider(71, 77, kB, 1));
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& riders = w->model.rides[0].riders;
    REQUIRE(riders.size() == 1);
    CHECK(riders[0].guest == kA);
    CHECK(riders[0].seat == 3);
}

TEST_CASE("a flat ride keeps where it is in its cycle and how long it has been there")
{
    Schema s;
    s.classes["AnimatedRideInstance"] = { attr_i32("RideState"), attr_f32("RideStateTime") };
    Obj ride { "AnimatedRideInstance", 5, { } };
    ride.i("RideState", 3).f("RideStateTime", 12.5f);
    const auto w = build(&s, { ride });
    CHECK(w->model.rides.at(0).ride_state == 3);
    CHECK(w->model.rides.at(0).state_time.value == doctest::Approx(12.5f));
}

TEST_CASE("index and count mismatches are reported, not fatal")
{
    auto objs = basic_track(kStale, kStale);
    objs[0].refs("Trains", { 50 });
    Obj t0 { "RideTrainInstance", 50, { } };
    t0.r("TrackedRideInstance", 77).refs("Cars", { 60, 61 }).i("WhichTrain", 3);
    Obj c0 { "RideCarInstance", 60, { } };
    c0.r("RideTrainInstance", 50).i("WhichCar", 0).i("NCars", 2);
    Obj c1 { "RideCarInstance", 61, { } };
    c1.r("RideTrainInstance", 50).i("WhichCar", 5).i("NCars", 9);
    objs.push_back(t0);
    objs.push_back(c0);
    objs.push_back(c1);
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& d = w->model.diagnostics;
    CHECK(d.train_index_mismatch == 1);
    CHECK(d.train_back_link_mismatch == 1);
    CHECK(d.car_index_mismatch == 1);
    CHECK(d.car_count_mismatch == 1);
    CHECK(w->model.rides[0].trains[0].cars.size() == 2);
}

TEST_CASE("an object listed many times is attached once")
{
    auto objs = basic_track(kStale, kStale);
    objs[0].refs("Trains", std::vector<u64>(200, 50));
    Obj t0 { "RideTrainInstance", 50, { } };
    t0.r("TrackedRideInstance", kRide).refs("Cars", std::vector<u64>(100, 60));
    Obj c0 { "RideCarInstance", 60, { } };
    c0.r("RideTrainInstance", 50);
    objs.push_back(t0);
    objs.push_back(c0);
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    CHECK(w->model.rides[0].trains.size() == 1);
    CHECK(w->model.rides[0].trains[0].cars.size() == 1);
    CHECK(w->model.diagnostics.duplicate_refs == 199 + 99);
}

TEST_CASE("hostile list counts leave the lists empty")
{
    Obj r { "TrackedRideInstance", 5, { } };
    Bytes huge;
    huge.put_u32(0x7FFFFFFFu).put_u64(1); // claims two billion entries in eight bytes of data
    r.raw("Trains", Bytes().blob(&huge));
    r.raw("RideSeats", Bytes().blob(&huge));
    r.raw("m_downTimeCounters", Bytes().blob(&huge));
    const auto schema = ride_schema();
    const auto w = build(&schema, { r });
    REQUIRE(w->model.rides.size() == 1);
    CHECK(w->model.rides[0].trains.empty());
    CHECK(w->model.rides[0].seats.empty());
}

TEST_CASE("stations resolve through the holder object and count queue tiles")
{
    auto objs = basic_track(kStale, kStale);
    objs[0].r("RideStationsObj", 70);
    const auto station = [](u64 entrance, u64 line) {
        Bytes b;
        b.put_u64(entrance).put_f32(1.5f).put_u64(kStale).put_f32(0).put_u64(line).put_f32(30.0f);
        return b;
    };
    Bytes list;
    const auto stale_station = station(kStale, 72);
    const auto bytes = station(80, 71);
    list.put_u32(2).cat(&bytes).cat(&stale_station);
    Obj holder { "RideStations", 70, { } };
    holder.raw("RideStations", Bytes().blob(&list));
    Obj entrance { "TrackedRideInstance", 80, { } }; // any live object works as the placement target
    Obj q1 { "QueueLine", 71, { } };
    q1.i("QueueSize", 2).r("RideInstance", kRide).i("StationIndex", 0);
    Obj q2 { "QueueLine", 72, { } };
    q2.i("QueueSize", 3).i("StationIndex", 1);
    for (const u64 tid : { 200u, 201u })
    {
        Obj t { "PathQueue", tid, { } };
        t.r("QueueLine", 71);
        objs.push_back(t);
    }
    Obj t3 { "PathQueue", 202, { } };
    t3.r("QueueLine", 72);
    objs.push_back(holder);
    objs.push_back(entrance);
    objs.push_back(q1);
    objs.push_back(q2);
    objs.push_back(t3);
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& r = w->model.rides[0];
    REQUIRE(r.stations.size() == 2);
    CHECK(r.stations[0].entrance == 80);
    CHECK(r.stations[0].exit == 0); // stale
    CHECK(r.stations[0].entrance_timer == 1.5f);
    CHECK(r.stations[0].queue_line == 71);
    CHECK(r.stations[0].queue_size == 2);
    CHECK(r.stations[0].queue_tiles == 2);
    CHECK(r.stations[0].queue_time.value == 30.0f);
    CHECK(r.stations[1].entrance == 0);
    CHECK(r.stations[1].queue_size == 3);
    CHECK(r.stations[1].queue_tiles == 1);
    CHECK(w->model.diagnostics.queue_size_mismatch == 1);
}

TEST_CASE("station platforms attach to their pieces")
{
    auto objs = basic_track(kStale, kStale);
    for (auto& o : objs)
    {
        if (o.cls == "TrackPiece" && o.id == kB)
            o.r("PlatformPiece", 90);
    }
    Obj pl { "TrackPlatformPiece", 90, { } };
    pl.r("TrackPiece", kB).u("Flags", 5);
    Bytes at;
    at.put_u32(11).put_u32(7).put_u32(0).put_u32(1).put_u32(0);
    pl.raw("SceneryItemDataField", at);
    objs.push_back(pl);
    const auto schema = ride_schema();
    const auto w = build(&schema, objs);
    const auto& t = *w->model.rides[0].track;
    REQUIRE(t.pieces[1].platform.has_value());
    CHECK(t.pieces[1].platform->flags == 5);
    CHECK(t.pieces[1].platform->tile_x == 11);
    CHECK_FALSE(t.pieces[0].platform.has_value());
    CHECK(w->model.diagnostics.platform_back_link_mismatch == 0);
}

TEST_CASE("downtime windows give a percentage")
{
    Obj r { "TrackedRideInstance", 5, { } };
    r.ints("m_downTimeCounters", { 0, 20, 20, 20, 7, 0, 0, 99 });
    r.f("m_reliability", 62.5f);
    r.i("m_breakdownType", 3).i("FixedSpeed", 0); // FixedSpeed is a float field here; integer bytes read as tiny
    const auto schema = ride_schema();
    const auto w = build(&schema, { r });
    const auto& b = w->model.rides[0].breakdown;
    CHECK(b.downtime_windows[7] == 20); // clamped
    CHECK(b.downtime_percent() == doctest::Approx((20 + 20 + 20 + 7 + 20) * 100.0 / 160.0));
    CHECK(b.reliability == 62.5f);
    CHECK(b.current == BreakdownKind::RestraintsFailToClose);
}

TEST_CASE("a ride's time since its inspection is the longer of its seconds and its whole minutes")
{
    const auto since = [](f32 seconds, i32 minutes) {
        Obj r { "TrackedRideInstance", 5, { } };
        r.f("TimeSinceLastInspection", seconds).i("m_minutesSinceLastInspection", minutes);
        const auto schema = ride_schema();
        return build(&schema, { r })->model.rides[0].base.time_since_inspection;
    };
    CHECK(since(130.5f, 2)->value == doctest::Approx(130.5f)); // The two agree to the minute
    CHECK(since(0, 27)->value == doctest::Approx(27 * 60));    // Seconds set back, the minutes not
    CHECK(since(30, 0)->value == doctest::Approx(30));
    CHECK_FALSE(since(-1, 5)); // Never inspected stays so
}

TEST_CASE("stalls load items and extras with prices in hundredths")
{
    Obj stall { "StallInstance", 300, { } };
    stall.s("Name", u"Shop").i("State", 2).i("TotalProfit", -80).s("StallSymbolName", u"Invented:sta");
    stall.r("Scenery", 310).i("Direction", 3).refs("ShopItems", { 301, 302, kStale }).refs("ShopExtras", { 303 });
    Obj i1 { "ShopItemInstance", 301, { } };
    i1.r("CIDEntry", 310).i("Price", 120).i("TotalSold", 4).s("Name", u"%ME%").r("Stall", 300).i("Extras", 5);
    Obj i2 { "ShopItemInstance", 302, { } };
    i2.r("Stall", 12345).i("Price", 50).i("FlexiColour0", 9);
    Obj e1 { "ShopExtraInstance", 303, { } };
    e1.i("Setting", 2).r("CIDEntry", 310);
    Obj placement { "TrackedRideInstance", 310, { } }; // any live object
    const auto schema = ride_schema();
    const auto w = build(&schema, { stall, i1, i2, e1, placement });
    REQUIRE(w->model.stalls.size() == 1);
    const auto& s = w->model.stalls[0];
    CHECK(s.base.name == "Shop");
    CHECK(s.base.symbol == "Invented:sta");
    CHECK(s.base.total_profit.value == -80);
    CHECK(s.base.facing == 3);
    CHECK(s.base.placement == 310);
    REQUIRE(s.items.size() == 2);
    CHECK(s.items[0].price.value == 120);
    CHECK(s.items[0].total_sold == 4);
    CHECK(s.items[0].item_asset == 310);
    CHECK(s.items[0].extras == 5);
    CHECK(s.items[1].extras == 0);
    CHECK(s.items[1].colours[0] == 9);
    REQUIRE(s.extras.size() == 1);
    CHECK(s.extras[0].level == 2);
    CHECK(w->model.diagnostics.item_back_link_mismatch == 1);
    CHECK(w->model.diagnostics.unresolved_items == 1);
}

TEST_CASE("a clothing item keeps its stock for each sex as the file has it")
{
    Schema schema;
    schema.classes["StallInstance"] = { str("StallSymbolName"), attr_i32("State"), ref_list("ShopItems") };
    const Attr stock { "PeepSpecificInventory", "array", 0, { { "Inventory", "array", 0, { flag("Available") } }, attr_i32("Sex") } };
    schema.classes["ShopItemInstance"] = { attr_i32("Price"), ref("Stall"), stock };
    // Two sexes: the first stocks the first of three, the second none of one.
    const auto for_sex = [](Bytes* out, std::vector<bool> available, i32 sex) {
        Bytes list;
        list.put_u32(static_cast<u32>(available.size()));
        for (const bool a : available)
            list.put_u8(a ? 1 : 0);
        out->blob(&list).put_u32(static_cast<u32>(sex));
    };
    Bytes both;
    both.put_u32(2);
    for_sex(&both, { true, false, false }, 0);
    for_sex(&both, { false }, 1);
    Obj stall { "StallInstance", 500, { } };
    stall.s("StallSymbolName", u"MadeUpTees:sta").i("State", 2).refs("ShopItems", { 501, 502 });
    Obj shirt { "ShopItemInstance", 501, { } };
    shirt.i("Price", 900).r("Stall", 500).raw("PeepSpecificInventory", Bytes().blob(&both));
    Obj snack { "ShopItemInstance", 502, { } };
    snack.i("Price", 100).r("Stall", 500);
    const auto w = build(&schema, { stall, shirt, snack });
    REQUIRE(w->model.stalls.size() == 1);
    const auto& items = w->model.stalls[0].items;
    REQUIRE(items.size() == 2);
    REQUIRE(items[0].stock_by_sex.size() == 2);
    CHECK(items[0].stock_by_sex[0].sex == 0);
    CHECK(items[0].stock_by_sex[0].available == std::vector<bool> { true, false, false });
    CHECK(items[0].stock_by_sex[1].sex == 1);
    CHECK(items[0].stock_by_sex[1].available == std::vector<bool> { false });
    CHECK(items[1].stock_by_sex.empty());
}

TEST_CASE("a custom stall keeps the kind it sells as; an unset one has none and nothing on sale")
{
    Schema schema;
    schema.classes["StallInstance"] = { str("StallSymbolName"), attr_i32("State"), ref("ApparentStallAIDEntry"), ref_list("ShopItems") };
    schema.classes["ShopItemInstance"] = { attr_i32("Price"), ref("Stall") };
    schema.classes["AIDDatabaseEntry"] = { str("SYMBOLNAME"), str("OVERLAYFILENAME") };
    Obj set { "StallInstance", 400, { } };
    set.s("StallSymbolName", u"PlainFront:sta").i("State", 2).r("ApparentStallAIDEntry", 410).refs("ShopItems", { 401 });
    Obj item { "ShopItemInstance", 401, { } };
    item.i("Price", 70).r("Stall", 400);
    Obj kind { "AIDDatabaseEntry", 410, { } };
    kind.s("SYMBOLNAME", u"KiteStall").s("OVERLAYFILENAME", u"Style\\Themed\\Sky\\style");
    Obj unset { "StallInstance", 420, { } };
    unset.s("StallSymbolName", u"PlainFront:sta").i("State", 0).r("ApparentStallAIDEntry", kStale);
    const auto w = build(&schema, { set, item, kind, unset });
    REQUIRE(w->model.stalls.size() == 2);
    const Stall& a = w->model.stalls[0];
    CHECK(a.sells_as == "KiteStall:sta");
    CHECK(a.sells_as_overlay == "Style\\Themed\\Sky\\style");
    REQUIRE(a.items.size() == 1);
    CHECK(a.items[0].price.value == 70);
    const Stall& b = w->model.stalls[1];
    CHECK(b.sells_as.empty());
    CHECK(b.sells_as_overlay.empty());
    CHECK(b.items.empty());
    CHECK(b.base.state == AttractionState::Closed);
}

TEST_CASE("a save without any rides loads an empty model")
{
    Schema s;
    s.classes["Other"] = { attr_i32("x") };
    const auto w = build(&s, { Obj { "Other", 1, { } } });
    CHECK(w->model.rides.empty());
    CHECK(w->model.stalls.empty());
}

TEST_CASE("placement records give where an attraction's parts stand, fence entries their assets, and the music its file")
{
    Schema s;
    const Attr stations = { "RideStations", "list", 0, { ref("Entrance"), ref("Exit") } };
    s.classes["AnimatedRideInstance"] = { ref("Scenery"), ref("Fence"), ref("OverrideFence"), stations, str("RideMusicSelection") };
    s.classes["Placement"] = { ref("SceneryItem"), structure("SceneryItemDataField", { attr_i32("POSX"), attr_i32("POSZ"), attr_i32("HEIGHT"), attr_i32("DIRECTION"), attr_i32("CORNER") }) };
    s.classes["SceneryItem"] = { attr_i32("Unused") };
    s.classes["SIDDatabaseEntry"] = { str("SYMBOLNAME"), str("OVERLAYFILENAME") };

    const auto placement = [](u64 id, u64 item, i32 col, i32 row, i32 height, i32 direction) {
        Obj p { "Placement", id, { } };
        p.r("SceneryItem", item).raw("SceneryItemDataField", Bytes().put_u32(static_cast<u32>(col)).put_u32(static_cast<u32>(row)).put_u32(static_cast<u32>(height)).put_u32(static_cast<u32>(direction)).put_u32(0));
        return p;
    };
    Obj ride { "AnimatedRideInstance", 5, { } };
    ride.r("Scenery", 30).r("Fence", 40).r("OverrideFence", kStale).s("RideMusicSelection", u"Tea Party.wma");
    Bytes list;
    list.put_u32(1).put_u64(31).put_u64(kStale);
    ride.raw("RideStations", Bytes().blob(&list));
    Obj fence { "SIDDatabaseEntry", 40, { } };
    fence.s("SYMBOLNAME", u"Picket:sid").s("OVERLAYFILENAME", u"Fences\\Picket");
    const auto w = build(&s, { ride, placement(30, 50, 12, 9, 3, 1), placement(31, 51, 17, 10, -2, 6), Obj { "SceneryItem", 50, { } }, Obj { "SceneryItem", 51, { } }, fence });

    REQUIRE(w->model.rides.size() == 1);
    const Ride& r = w->model.rides[0];
    CHECK(r.kind == RideKind::Flat);
    REQUIRE(r.base.spot.has_value());
    CHECK(r.base.spot->object == 50);
    CHECK(r.base.spot->col == 12);
    CHECK(r.base.spot->row == 9);
    CHECK(r.base.spot->height == 3);
    CHECK(r.base.spot->direction == 1);
    REQUIRE(r.stations.size() == 1);
    REQUIRE(r.stations[0].entrance_spot.has_value());
    CHECK(r.stations[0].entrance_spot->object == 51);
    CHECK(r.stations[0].entrance_spot->height == -2);
    CHECK(r.stations[0].entrance_spot->direction == 2); // Only the quarter turn is kept
    CHECK_FALSE(r.stations[0].exit_spot.has_value());   // A stale reference has no spot
    CHECK(r.fence_symbol == "Picket:sid");
    CHECK(r.fence_overlay == "Fences\\Picket");
    CHECK(r.override_fence_symbol.empty());
    CHECK(r.music == "Tea Party.wma");
}

TEST_CASE("a show ride's show loads its known tricks and the order they are put on in")
{
    Schema s;
    s.classes["ShowController"] = { ref("Ride"), ref_list("AvailableAnimations"), ref_list("AnimationSequence") };
    s.classes["InventibleAnimation"] = { str("Name"), attr_f32("Duration"), flag("IsHidden"), flag("IsAvailable"), flag("IsInvented") };
    Obj show { "ShowController", 10, { } };
    show.r("Ride", 3).refs("AvailableAnimations", { 20, 21, 22, kStale }).refs("AnimationSequence", { 22, 21, 22, kStale });
    Obj idle { "InventibleAnimation", 20, { } };
    idle.s("Name", u"PonyShowIdle").f("Duration", 4).b("IsAvailable", true).b("IsInvented", true);
    Obj hop { "InventibleAnimation", 21, { } };
    hop.s("Name", u"PonyShowHop").f("Duration", 12.5f).b("IsAvailable", true);
    Obj spin { "InventibleAnimation", 22, { } };
    spin.s("Name", u"PonyShowSpin").f("Duration", -3).b("IsHidden", true);
    Obj empty { "ShowController", 11, { } };
    empty.r("Ride", 4);
    const auto w = build(&s, { show, idle, hop, spin, empty });
    const auto shows = load_shows(&w->file, &*w->index);
    REQUIRE(shows);
    REQUIRE(shows->size() == 1); // One that knows no tricks is left out
    const RideShow& got = shows->front();
    CHECK(got.ride == 3);
    REQUIRE(got.tricks.size() == 3); // The stale one is left out
    CHECK(got.tricks[0].name == "PonyShowIdle");
    CHECK(got.tricks[0].invented);
    CHECK(got.tricks[1].seconds == 12.5f);
    CHECK(got.tricks[1].available);
    CHECK_FALSE(got.tricks[1].invented);
    CHECK(got.tricks[2].hidden);
    CHECK(got.tricks[2].seconds == 0); // Never negative
    CHECK(got.order == std::vector<u32> { 2, 1, 2 });
}

TEST_CASE("a boat out on open water keeps where it is, its turn, the marks it has still to pass and where it comes back on; one at its dock none")
{
    auto objs = basic_track(kStale, kStale);
    objs[0].refs("Trains", { 50, 51 });
    const auto boat = [](u64 id, i32 which, i32 state) {
        Obj t { "RideTrainInstance", id, { } };
        t.r("TrackedRideInstance", kRide).i("WhichTrain", which).i("State", state).f("OffTrackWayPointTime", 1.5f);
        t.raw("OffTrackPosition", Bytes().put_f32(-26).put_f32(-2).put_f32(-78.5f)).raw("OffTrackOrient", Bytes().put_f32(0).put_f32(3.1f).put_f32(0));
        t.raw("OffTrackDestinationBackOnTrack", Bytes().put_f32(-30).put_f32(-2).put_f32(-69));
        // Three marks, the first passed already.
        Bytes marks;
        marks.put_u16(3).put_u16(1).put_u16(2).put_u16(0xffff);
        for (const f32 z : { -38.0f, -42.0f, -46.0f })
            marks.put_f32(-30).put_f32(-2).put_f32(z);
        t.raw("OffTrackWayPoint", Bytes().blob(&marks));
        return t;
    };
    objs.push_back(boat(50, 0, 47));
    objs.push_back(boat(51, 1, 22));
    auto schema = ride_schema();
    for (const Attr& a : { vec3("OffTrackPosition"), Attr { "OffTrackOrient", "orientation", 12, { } }, Attr { "OffTrackWayPoint", "waypointlist", 0, { } }, attr_f32("OffTrackWayPointTime"), vec3("OffTrackDestinationBackOnTrack") })
        schema.classes["RideTrainInstance"].push_back(a);
    const auto w = build(&schema, objs);
    const auto& trains = w->model.rides[0].trains;
    REQUIRE(trains.size() == 2);
    REQUIRE(trains[0].off_track);
    const auto& off = *trains[0].off_track;
    CHECK(off.position == std::array { -26.0f, -2.0f, -78.5f });
    CHECK(off.turn == std::array { 0.0f, 3.1f, 0.0f });
    REQUIRE(off.marks.size() == 2);
    CHECK(off.marks[0] == std::array { -30.0f, -2.0f, -42.0f });
    CHECK(off.on_mark.value == doctest::Approx(1.5f));
    CHECK(off.back_on == std::array { -30.0f, -2.0f, -69.0f });
    CHECK_FALSE(trains[1].off_track); // Arriving at its dock: the fields are leftovers
}

TEST_CASE("a tracked ride keeps its low friction tick, its mechanic's time on the way and the values kept for later")
{
    Schema schema = ride_schema();
    auto& tracked = schema.classes["TrackedRideInstance"];
    tracked.push_back(attr_f32("FrictionMultiplier"));
    tracked.push_back(attr_i32("DepartureIntervalSecs"));
    tracked.push_back(colours("CarLightFlexiColours"));
    tracked.push_back(attr_f32("TimeSinceMechanicAssignment"));
    tracked.push_back(attr_u32("FixableFlags"));
    schema.classes["TrackPiece"].push_back(attr_i32("TunnelLightColours"));
    schema.classes["ViewingGalleryInstance"] = { ref("AIDDatabaseEntry"), attr_i32("InspectionInterval") };
    auto objs = basic_track(kStale, kStale);
    objs[0].f("FrictionMultiplier", 0.3f).i("DepartureIntervalSecs", 5).f("TimeSinceMechanicAssignment", 42.5f).u("FixableFlags", 4);
    objs[0].raw("CarLightFlexiColours", Bytes().put_u32(7).put_u32(18).put_u32(28));
    objs[3].i("TunnelLightColours", -63744); // Piece kC, painted red
    Obj gallery { "ViewingGalleryInstance", 70, { } };
    gallery.i("InspectionInterval", 6);
    objs.push_back(gallery);
    const auto w = build(&schema, objs);
    REQUIRE(w->model.rides.size() == 2);
    const Ride& r = w->model.rides[0];
    CHECK(r.options.low_friction);
    CHECK(r.options.departure_interval == 5); // A pool slide's
    CHECK(r.car_light_colours == RideColours { 7, 18, 28 });
    CHECK(r.base.since_mechanic_sent.value == 42.5f);
    CHECK(r.base.raw_fixable_flags == 4);
    REQUIRE(r.track);
    CHECK(r.track->pieces.back().tunnel_light_colour == -63744);
    CHECK(w->model.rides[1].kind == RideKind::Gallery);
    CHECK(w->model.rides[1].breakdown.inspection_interval == 6);

    objs[0].f("FrictionMultiplier", 1).i("DepartureIntervalSecs", -2);
    const auto unticked = build(&schema, objs);
    CHECK_FALSE(unticked->model.rides[0].options.low_friction);
    CHECK_FALSE(unticked->model.rides[0].options.departure_interval); // Off, as most rides keep it
}

TEST_CASE("a stall's thought keeps the item on sale it is about")
{
    Schema schema = ride_schema();
    schema.classes["StallInstance"].push_back({ "ThoughtsAbout", "list", 0, { ref("GuestReference"), attr_i32("Thought"), attr_f32("Time"), attr_i32("Variant"), ref("About") } });
    schema.classes["Guest"] = { attr_i32("Unused") };
    Obj stall { "StallInstance", 300, { } };
    stall.refs("ShopItems", { 301 });
    Bytes list;
    list.put_u32(2);
    list.put_u64(400).put_u32(26).put_f32(12).put_u32(0).put_u64(301);    // About the item
    list.put_u64(400).put_u32(26).put_f32(13).put_u32(0).put_u64(kStale); // About nothing the file holds
    stall.raw("ThoughtsAbout", Bytes().blob(&list));
    Obj item { "ShopItemInstance", 301, { } };
    item.r("Stall", 300);
    const auto w = build(&schema, { stall, item, Obj { "Guest", 400, { } } });
    REQUIRE(w->model.stalls.size() == 1);
    const auto& thoughts = w->model.stalls[0].thoughts;
    REQUIRE(thoughts.size() == 2);
    CHECK(thoughts[0].about == 301);
    CHECK(thoughts[1].about == 0);
}

TEST_CASE("a racing kart keeps the row it has made up its mind to park in, and a train on wide water its lane values")
{
    Schema schema = ride_schema();
    schema.classes["RideTrainInstance"].push_back(structure("Racing", { flag("IsRacing"), attr_f32("TopSpeed"), flag("WantLeftOnRaceOver"), flag("DecidedWantLeftOnRaceOver"), attr_f32("SlowOnCornerTimer"), attr_f32("StationaryTimer") }));
    schema.classes["RideTrainInstance"].push_back(structure("WideWater", { flag("Active"), attr_f32("CarRadius"), attr_f32("ExternalLanePos"), attr_f32("LaneOffset"), attr_f32("LaneVel"), attr_f32("SpinTimer"), attr_f32("SpinTorque") }));
    auto objs = basic_track(kStale, kStale);
    objs[0].refs("Trains", { 50, 51, 52 });
    const auto train = [](u64 id, i32 which, bool racing, bool wants_left, bool decided) {
        Obj t { "RideTrainInstance", id, { } };
        t.r("TrackedRideInstance", kRide).i("WhichTrain", which);
        t.raw("Racing", Bytes().put_u8(racing ? 1 : 0).put_f32(9).put_u8(wants_left ? 1 : 0).put_u8(decided ? 1 : 0).put_f32(0.25f).put_f32(1.5f));
        return t;
    };
    objs.push_back(train(50, 0, true, false, true));
    objs.push_back(train(51, 1, true, true, false));
    objs.push_back(train(52, 2, false, true, true));
    objs.back().raw("WideWater", Bytes().put_u8(1).put_f32(1).put_f32(0.5f).put_f32(0.25f).put_f32(0.125f).put_f32(-1).put_f32(2));
    const auto w = build(&schema, objs);
    const auto& trains = w->model.rides[0].trains;
    REQUIRE(trains.size() == 3);
    REQUIRE(trains[0].racing);
    CHECK(trains[0].racing->coming_in_row == std::optional<u8>(1)); // Not wanting the left: the right row
    CHECK(trains[0].racing->raw_slow_on_corner_timer == 0.25f);
    CHECK(trains[0].racing->raw_stationary_timer == 1.5f);
    REQUIRE(trains[1].racing);
    CHECK_FALSE(trains[1].racing->coming_in_row); // Not made up its mind yet
    CHECK_FALSE(trains[2].racing);
    CHECK_FALSE(trains[0].raw_wide_water);
    CHECK(trains[2].raw_wide_water == std::optional(std::array<f32, 6> { 1, 0.5f, 0.25f, 0.125f, -1, 2 }));
}

TEST_CASE("a train, its cars and a spiral lift piece keep the values kept for later")
{
    Schema schema = ride_schema();
    schema.classes["RideTrainInstance"].push_back(attr_u32("Flags"));
    schema.classes["RideTrainInstance"].push_back(flag("Reversed"));
    schema.classes["RideTrainInstance"].push_back(attr_i32("WhichRideCarSIVVariant"));
    schema.classes["RideCarInstance"].push_back(attr_u32("Flags"));
    schema.classes["RideCarInstance"].push_back(vec3("TrackWaterWaveFactors"));
    schema.classes["TrackPiece"].push_back(attr_f32("SpiralLiftHillDistance"));
    auto objs = basic_track(kStale, kStale);
    objs[0].refs("Trains", { 50 });
    objs[5].f("SpiralLiftHillDistance", 4.25f); // Piece kB; kA keeps none
    objs[4].f("SpiralLiftHillDistance", -1);
    Obj t { "RideTrainInstance", 50, { } };
    t.r("TrackedRideInstance", kRide).refs("Cars", { 60 }).u("Flags", 3).b("Reversed", true).i("WhichRideCarSIVVariant", 1);
    Obj c { "RideCarInstance", 60, { } };
    c.r("RideTrainInstance", 50).i("NCars", 1).u("Flags", 129).raw("TrackWaterWaveFactors", Bytes().put_f32(1).put_f32(0.5f).put_f32(0.25f));
    objs.push_back(t);
    objs.push_back(c);
    const auto w = build(&schema, objs);
    const Train& train = w->model.rides.at(0).trains.at(0);
    CHECK(train.raw_flags == 3);
    CHECK(train.raw_reversed);
    CHECK(train.raw_car_variant == 1);
    REQUIRE(train.cars.size() == 1);
    CHECK(train.cars[0].raw_flags == 129);
    CHECK(train.cars[0].raw_water_waves == std::array<f32, 3> { 1, 0.5f, 0.25f });
    const auto& pieces = w->model.rides[0].track->pieces;
    REQUIRE(pieces.size() == 3);
    CHECK_FALSE(pieces[0].raw_spiral_lift_distance);
    CHECK(pieces[1].raw_spiral_lift_distance == std::optional(4.25f));
}

TEST_CASE("a piece's facing reads from the angle its file holds its cars at and writes back to it")
{
    CHECK(facing_of(-1) == kSpinsFreely);
    CHECK(facing_of(0) == kFacesForwards);
    CHECK(facing_of(std::numbers::pi_v<f32>) == kFacesBackwards);
    CHECK(facing_of(0.2f) == kFacesForwards);
    CHECK(facing_of(6.1f) == kFacesForwards);
    for (const u8 facing : { kFacesForwards, kFacesBackwards, kSpinsFreely })
        CHECK(facing_of(spin_lock_of(facing)) == facing);
}
