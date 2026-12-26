// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic saves only: class and attribute identifiers are the format's own, every number is invented.
#include "save/model/people.hpp"

#include "core/types.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <doctest/doctest.h>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace rct3::save;
using namespace rct3::save::model;

namespace
{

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
    };

    constexpr u32 kFill = 0xCDCDCDCDu;

    struct Attr
    {
        std::string name, type;
        u32 size = 0;
        std::vector<Attr> children;
    };

    void write_attr(Bytes* b, Attr a)
    {
        b->name(a.name).name(a.type).put_u32(a.size).put_u32(static_cast<u32>(a.children.size()));
        for (const auto& c : a.children)
            write_attr(b, c);
    }

    /// One synthetic object: its class name, id and attributes in declaration order.
    struct Obj
    {
        std::string cls;
        u64 id;
        std::vector<Attr> attrs;
        Bytes payload;

        Obj(std::string c, u64 i)
            : cls(std::move(c))
            , id(i)
        {
        }

        Obj& put_i32(std::string n, i32 x)
        {
            attrs.push_back({ n, "int32", 4, { } });
            payload.put_u32(static_cast<u32>(x));
            return *this;
        }
        Obj& put_u8(std::string n, u8 x)
        {
            attrs.push_back({ n, "uint8", 1, { } });
            payload.put_u8(x);
            return *this;
        }
        Obj& put_f32(std::string n, f32 x)
        {
            attrs.push_back({ n, "float32", 4, { } });
            payload.put_f32(x);
            return *this;
        }
        Obj& boolean(std::string n, bool x)
        {
            attrs.push_back({ n, "bool", 1, { } });
            payload.put_u8(x ? 1 : 0);
            return *this;
        }
        Obj& ref(std::string n, u64 x)
        {
            attrs.push_back({ n, "reference", 8, { } });
            payload.put_u64(x);
            return *this;
        }
        Obj& vec3(std::string n, f32 x, f32 y, f32 z)
        {
            attrs.push_back({ n, "vector3", 12, { } });
            payload.put_f32(x).put_f32(y).put_f32(z);
            return *this;
        }
        Obj& matrix(std::string n, f32 x, f32 y, f32 z)
        {
            attrs.push_back({ n, "matrix44", 64, { } });
            for (i32 i = 0; i < 12; ++i)
                payload.put_f32(i % 5 == 0 ? 1.0f : 0.0f);
            payload.put_f32(x).put_f32(y).put_f32(z).put_f32(1);
            return *this;
        }
        Obj& str(std::string n, std::u16string s)
        {
            attrs.push_back({ n, "string", 0, { } });
            Bytes p;
            p.put_u32(0xEFEFEFEFu);
            for (const auto c : s)
                p.put_u16(c);
            payload.blob(&p);
            return *this;
        }
        Obj& refs(std::string n, std::vector<u64> ids)
        {
            attrs.push_back({ n, "list", 0, { { "r", "reference", 8, { } } } });
            Bytes p;
            p.put_u32(static_cast<u32>(ids.size()));
            for (const auto id_ : ids)
                p.put_u64(id_);
            payload.blob(&p);
            return *this;
        }
        Obj& ints(std::string n, std::vector<i32> xs)
        {
            attrs.push_back({ n, "list", 0, { { "i", "int32", 4, { } } } });
            Bytes p;
            p.put_u32(static_cast<u32>(xs.size()));
            for (const i32 x : xs)
                p.put_u32(static_cast<u32>(x));
            payload.blob(&p);
            return *this;
        }
        /// A list that claims `count` elements but carries no data.
        Obj& hostile_refs(std::string n, u32 count)
        {
            attrs.push_back({ n, "list", 0, { { "r", "reference", 8, { } } } });
            Bytes p;
            p.put_u32(count);
            payload.blob(&p);
            return *this;
        }
        Obj& vec3s(std::string n, std::vector<PeopleVec3> pts)
        {
            attrs.push_back({ n, "list", 0, { { "p", "vector3", 12, { } } } });
            Bytes p;
            p.put_u32(static_cast<u32>(pts.size()));
            for (const auto& q : pts)
                p.put_f32(q.x).put_f32(q.y).put_f32(q.z);
            payload.blob(&p);
            return *this;
        }
        struct T
        {
            u64 about = 0, other = 0;
            i32 id = 0;
            f32 time = -1;
            i32 variant = 0;
        };
        Obj& thoughts(std::string n, std::vector<T> ts)
        {
            attrs.push_back({ n, "list", 0, { { "About", "reference", 8, { } }, { "GuestReference", "reference", 8, { } }, { "Thought", "int32", 4, { } }, { "Time", "float32", 4, { } }, { "Variant", "int32", 4, { } } } });
            Bytes p;
            p.put_u32(static_cast<u32>(ts.size()));
            for (const auto& t : ts)
                p.put_u64(t.about).put_u64(t.other).put_u32(static_cast<u32>(t.id)).put_f32(t.time).put_u32(static_cast<u32>(t.variant));
            payload.blob(&p);
            return *this;
        }
        struct Adopted
        {
            u64 guest = 0;
            std::u16string name { };
            i32 fee = 0;
        };
        Obj& adopters(std::string n, std::vector<Adopted> as)
        {
            attrs.push_back({ n, "list", 0, { { "GuestPtr", "reference", 8, { } }, { "PeepName", "string", 0, { } }, { "InitialFee", "int32", 4, { } } } });
            Bytes p;
            p.put_u32(static_cast<u32>(as.size()));
            for (const auto& a : as)
            {
                Obj name("", 0); // Its payload is the name as a string attribute is kept
                name.str("", a.name);
                p.put_u64(a.guest).cat(&name.payload).put_u32(static_cast<u32>(a.fee));
            }
            payload.blob(&p);
            return *this;
        }
        /// A list of attractions with a number each: a mechanic's jobs and their tasks, an inspector's looks and their flags.
        Obj& jobs(std::string n, std::vector<std::pair<u64, i32>> js, std::string number = "Tasks")
        {
            attrs.push_back({ n, "list", 0, { { "Attraction", "reference", 8, { } }, { number, "int32", 4, { } } } });
            Bytes p;
            p.put_u32(static_cast<u32>(js.size()));
            for (const auto& [attraction, tasks] : js)
                p.put_u64(attraction).put_u32(static_cast<u32>(tasks));
            payload.blob(&p);
            return *this;
        }
        /// A way of points: how many, three words, then the points.
        Obj& way(std::string n, std::array<u16, 3> words, std::vector<PeopleVec3> pts)
        {
            attrs.push_back({ n, "waypointlist", 0, { } });
            Bytes p;
            p.put_u16(static_cast<u16>(pts.size())).put_u16(words[0]).put_u16(words[1]).put_u16(words[2]);
            for (const auto& q : pts)
                p.put_f32(q.x).put_f32(q.y).put_f32(q.z);
            payload.blob(&p);
            return *this;
        }
        /// Things seen: what and when.
        Obj& seen(std::string n, std::vector<std::pair<u64, f32>> xs)
        {
            attrs.push_back({ n, "array", 0, { { "Object", "reference", 8, { } }, { "Time", "float32", 4, { } } } });
            Bytes p;
            p.put_u32(static_cast<u32>(xs.size()));
            for (const auto& [object, time] : xs)
                p.put_u64(object).put_f32(time);
            payload.blob(&p);
            return *this;
        }
        struct Stop
        {
            i32 entry = 0, exit = 0;
            u64 target = 0;
        };
        Obj& way_points(std::string n, std::vector<Stop> stops)
        {
            attrs.push_back({ n, "list", 0, { { "EntryIndex", "int32", 4, { } }, { "ExitIndex", "int32", 4, { } }, { "Target", "reference", 8, { } } } });
            Bytes p;
            p.put_u32(static_cast<u32>(stops.size()));
            for (const auto& stop : stops)
                p.put_u32(static_cast<u32>(stop.entry)).put_u32(static_cast<u32>(stop.exit)).put_u64(stop.target);
            payload.blob(&p);
            return *this;
        }
        /// Fixed-size struct of int32 and float32 children, written in order.
        struct Field
        {
            std::string name;
            bool is_float;
            u32 bits;
        };
        static Field fi(std::string n, i32 v)
        {
            return { n, false, static_cast<u32>(v) };
        }
        static Field ff(std::string n, f32 v)
        {
            return { n, true, std::bit_cast<u32>(v) };
        }
        static Field ffill(std::string n)
        {
            return { n, true, kFill };
        }
        Obj& group(std::string n, std::vector<Field> fs)
        {
            Attr a { n, "struct", static_cast<u32>(fs.size() * 4), { } };
            for (const auto& f : fs)
            {
                a.children.push_back({ f.name, f.is_float ? "float32" : "int32", 4, { } });
                payload.put_u32(f.bits);
            }
            attrs.push_back(std::move(a));
            return *this;
        }
    };

    struct World
    {
        std::vector<std::byte> bytes;
        SaveFile file;
        std::unique_ptr<ObjectIndex> index;
    };

    std::unique_ptr<World> make_world(std::vector<Obj> objs)
    {
        // One class per distinct class name, taking the attribute set of its first object.
        std::vector<std::string> names;
        for (const auto& o : objs)
            if (!std::ranges::contains(names, o.cls))
                names.push_back(o.cls);
        Bytes b;
        b.put_u32(static_cast<u32>(names.size()));
        for (const auto& n : names)
        {
            const auto first = std::find_if(objs.begin(), objs.end(), [&](const Obj& o) { return o.cls == n; });
            b.name(n).put_u32(static_cast<u32>(first->attrs.size()));
            for (const auto& a : first->attrs)
                write_attr(&b, a);
        }
        b.put_u32(static_cast<u32>(objs.size()));
        for (const auto& o : objs)
        {
            const auto idx = std::find(names.begin(), names.end(), o.cls) - names.begin();
            b.put_u32(static_cast<u32>(idx)).put_u64(o.id).cat(&o.payload);
        }
        auto w = std::make_unique<World>();
        w->bytes = std::move(b.v);
        auto f = read_save(w->bytes);
        REQUIRE(f);
        w->file = std::move(*f);
        w->index = std::make_unique<ObjectIndex>(&w->file);
        return w;
    }

    /// Decodes the object with this id and runs `builder` on it.
    template<class F> auto build(const World* w, u64 id, F builder)
    {
        const auto o = w->index->find(id);
        REQUIRE(o);
        const auto d = decode_object(&w->file, &*o);
        REQUIRE(d);
        return builder(&*d, w->index.get());
    }

    Obj blank(std::string cls, u64 id)
    {
        return Obj(cls, id);
    }

} // namespace

TEST_CASE("a minimal guest decodes into typed fields")
{
    Obj g("Guest", 10);
    g.put_i32("PersonType", 1).put_u8("SubType", 1).put_i32("State", 16).put_i32("SubState", 2).put_f32("FacingAngle", 1.5f);
    g.matrix("WorldMatrix", 3, 4, 5).vec3("PathOffset", 0.25f, 0, -0.5f).str("NameS", u"Ann B");
    g.ref("StateTarget", 11).ref("GuestGroup", 12).ref("MyHolders", 13).ref("FavouriteRide", 11);
    g.group("CashInfo", { Obj::fi("ATMCash", 9000), Obj::fi("CurrentCash", 800), Obj::fi("SpentOnDrink", 10), Obj::fi("SpentOnFood", 20), Obj::fi("SpentOnParkEntry", 30), Obj::fi("SpentOnRides", 40), Obj::fi("SpentOnSouvenirs", 50), Obj::fi("TotalSpent", 150), Obj::fi("WithdrawnCash", 5) });
    g.group("Consumption", { Obj::ff("FoodF", 0.75f), Obj::ff("DrinkF", 0.5f), Obj::ff("ToiletF", 0.125f) });
    g.group("CurrentHealth", { Obj::ff("EnergyF", 0.25f), Obj::ff("HappinessF", 0.5f), Obj::ff("NauseaF", 0.0f), Obj::ff("SunBurnF", 0.0625f) });
    g.group("TargetHealth", { Obj::ff("EnergyF", 0.75f), Obj::ff("HappinessF", 1.0f), Obj::ff("NauseaF", 0.5f) });
    g.put_u8("PreferedRideIntensity", 2).put_f32("PreferedIntensityMin", -1).put_f32("PreferedIntensityMax", 7.5f);
    g.put_u8("NauseaTolerance", 3).put_i32("NumRidesDone", 4).put_i32("TimeInPark", 90).boolean("IsInPark", true);
    g.thoughts("RecentThoughts", { { 11, 0, 5, 12.5f, 777 }, { } });
    g.refs("AttractionsVisited", { 11, 99999 });
    g.put_u8("SkinPalette", 3).put_u8("UpperClothingPalette", 255).put_i32("HeadOptionals", 6).ref("HeadPartGroup", 11);
    g.put_f32("QueueingTime", 42.5f).put_f32("Wetness", 1.5f).put_i32("StationToGetOffAt", 2).boolean("ThoughtsToConsole", true).boolean("DoAvatarStyleHighlight", false);
    const auto w = make_world({ g, blank("GuestGroup", 12), blank("GuestHolders", 13), blank("Ride", 11) });

    const auto guest = build(&*w, 10, make_guest);
    REQUIRE(guest);
    const auto& p = guest->person;
    CHECK(p.id == 10);
    CHECK(p.type == PersonType::Teen);
    CHECK(p.sub_type == static_cast<u8>(Sex::Female));
    CHECK(p.name == "Ann B");
    CHECK(p.state == static_cast<PersonState>(16));
    CHECK(p.guest_state() == GuestState::FollowingGroup);
    CHECK(p.sub_state == 2);
    CHECK(p.heading.value == 1.5f);
    CHECK(p.position == PeopleVec3 { 3, 4, 5 });
    CHECK(p.world[0] == 1.0f);
    CHECK(p.world[1] == 0.0f);
    CHECK(p.world[12] == 3.0f);
    CHECK(p.world[14] == 5.0f);
    CHECK(p.lane_offset == PeopleVec3 { 0.25f, 0, -0.5f });
    CHECK(p.state_target.id == 11);
    CHECK(p.holder.id == 13);
    CHECK(guest->group.id == 12);
    CHECK(guest->favourite_ride.id == 11);
    CHECK(guest->cash.bank == 9000);
    CHECK(guest->cash.current == 800);
    CHECK(guest->cash.total_spent == 150);
    CHECK(guest->needs.food == 0.75f);
    CHECK(guest->needs.toilet == 0.125f);
    CHECK(guest->mood_now.sunburn == 0.0625f);
    CHECK(guest->mood_target.energy == 0.75f);
    CHECK_FALSE(guest->mood_target.sunburn.has_value());
    CHECK(guest->ride_preference.intensity == RideIntensity::High);
    CHECK(guest->ride_preference.min == -1.0f);
    CHECK(guest->ride_preference.max == 7.5f);
    CHECK(guest->nausea_tolerance == NauseaTolerance::VeryHigh);
    CHECK(guest->counters.rides == 4);
    CHECK(guest->counters.minutes_in_park == 90);
    CHECK(guest->in_park);
    CHECK(p.thoughts[0].id == 5);
    CHECK(p.thoughts[0].about.id == 11);
    CHECK(p.thoughts[0].time == 12.5f);
    CHECK(p.thoughts[0].variant == 777);
    CHECK(p.thoughts[1].empty());
    CHECK(p.thoughts[5].empty());
    REQUIRE(p.attractions_visited.size() == 2);
    CHECK(p.attractions_visited[0].id == 11);
    CHECK(p.attractions_visited[1].is_none()); // dangling
    CHECK(p.appearance.palettes[0] == 3);
    CHECK(p.appearance.palettes[1] == 255);
    CHECK(p.appearance.optionals[0] == 6);
    CHECK(p.appearance.head.id == 11);
    CHECK(guest->queued.value == 42.5f);
    CHECK(guest->wetness == 1.0f); // Held to soaked
    CHECK(guest->get_off_at == std::optional<u8> { 2 });
    CHECK(p.thoughts_to_console);
    CHECK_FALSE(p.highlight);
}

TEST_CASE("a person keeps their ride visit, where they have been about and the flags not yet used")
{
    Obj g("Guest", 10);
    g.put_f32("AvgTileCol", 12.5f).put_f32("AvgTileRow", 30).put_f32("AvgTileCounter", 7).put_u8("OnRideTime", 3).put_i32("AttractionEntryIndex", 2);
    g.way_points("TransportWayPoints", { { .entry = 1, .exit = 3, .target = 11 } }).boolean("QueueingForceGetOn", true).boolean("PerformInterupt", true);
    g.put_i32("NumTimesLooped", 2).put_f32("BadFoodTime", 6.5f).str("SwimsuitDefaultBody", u"xm01_swimbody").str("SwimsuitDefaultLegs", u"xm01_swimlegs").put_i32("SwimsuitDefaultDesign", 4);
    Obj staff("Handyman", 12);
    staff.put_f32("AvgTileCol", -1).put_f32("AvgTileRow", -1).put_f32("AvgTileCounter", 0); // Never walked
    const auto w = make_world({ g, staff, blank("Ride", 11) });

    const auto guest = build(&*w, 10, make_guest);
    REQUIRE(guest);
    const Person& p = guest->person;
    REQUIRE(p.average_tile);
    CHECK(p.average_tile->col == 12.5f);
    CHECK(p.average_tile->row == 30.0f);
    CHECK(p.average_tile->steps == 7.0f);
    CHECK(p.raw_on_ride_time == 3);
    CHECK(p.raw_attraction_entry_index == 2);
    REQUIRE(p.transport_way_points.size() == 1);
    CHECK(p.transport_way_points[0].target.id == 11);
    CHECK(p.transport_way_points[0].entry_index == 1);
    CHECK(p.transport_way_points[0].exit_index == 3);
    CHECK(p.raw_queueing_force_get_on);
    CHECK(p.raw_perform_interrupt);
    CHECK(guest->raw_times_looped == 2);
    CHECK(guest->raw_bad_food_time == 6.5f);
    REQUIRE(guest->default_swimsuit);
    CHECK(guest->default_swimsuit->body == "xm01_swimbody");
    CHECK(guest->default_swimsuit->legs == "xm01_swimlegs");
    CHECK(guest->default_swimsuit->raw_design == 4);
    const auto handyman = build(&*w, 12, make_staff);
    REQUIRE(handyman);
    CHECK_FALSE(handyman->person.average_tile);
}

TEST_CASE("missing attributes take defaults")
{
    Obj g("Guest", 1);
    g.put_i32("State", 4);
    const auto w = make_world({ g });
    const auto guest = build(&*w, 1, make_guest);
    REQUIRE(guest);
    CHECK(guest->person.state == PersonState::Wandering);
    CHECK(guest->person.name.empty());
    CHECK(guest->person.appearance.visible);
    CHECK(guest->person.look_at.distance.value == 1.5f);
    CHECK_FALSE(guest->person.animation.anim_type);
    CHECK(guest->needs.food == 1.0f);
    CHECK(guest->needs.toilet == 0.0f);
    CHECK(guest->ride_preference.intensity == RideIntensity::Medium);
    CHECK(guest->in_park);
    CHECK_FALSE(guest->is_avatar);
    CHECK_FALSE(guest->pool_need.has_value());
    CHECK_FALSE(guest->price_modifier.has_value());
    CHECK(guest->group.is_none());
    CHECK(guest->cash.bank == 0);
    CHECK_FALSE(guest->get_off_at);
    CHECK(guest->wetness == 0.0f);
}

TEST_CASE("uninitialised fill becomes the default or none")
{
    Obj g("Guest", 1);
    g.put_f32("FacingAngle", std::bit_cast<f32>(kFill)).put_i32("NumRidesDone", static_cast<i32>(kFill));
    g.group("Consumption", { Obj::ffill("FoodF"), Obj::ff("DrinkF", 0.25f), Obj::ffill("ToiletF") });
    g.put_f32("PoolNeed", std::bit_cast<f32>(kFill)).put_f32("PriceModifier", 1.5f);
    g.matrix("WorldMatrix", std::bit_cast<f32>(kFill), 2, 3);
    g.put_f32("MoveSpeed", std::numeric_limits<f32>::quiet_NaN());
    const auto w = make_world({ g });
    const auto guest = build(&*w, 1, make_guest);
    REQUIRE(guest);
    CHECK(guest->person.heading.value == 0.0f);
    CHECK(guest->counters.rides == 0);
    CHECK(guest->needs.food == 1.0f);
    CHECK(guest->needs.drink == 0.25f);
    CHECK(guest->needs.toilet == 0.0f);
    CHECK_FALSE(guest->pool_need.has_value());
    CHECK(guest->price_modifier == 1.5f);
    CHECK(guest->person.position == PeopleVec3 { 0, 2, 3 });
    CHECK(guest->person.animation.walk_speed == 0.0f);
}

TEST_CASE("dangling references are none, live ones kept")
{
    Obj g("Guest", 1);
    g.ref("GuestGroup", 424242).ref("StateTarget", 2).ref("RouteController", 0).ref("LookAtTarget", 3);
    g.put_i32("FavouriteRide", 2); // a reference stored under an integer type still resolves
    const auto w = make_world({ g, blank("Bench", 2) });
    const auto guest = build(&*w, 1, make_guest);
    REQUIRE(guest);
    CHECK(guest->group.is_none());
    CHECK(guest->person.state_target.id == 2);
    CHECK(resolve(guest->person.state_target, &*w->index));
    CHECK(!resolve(guest->group, &*w->index));
    CHECK(guest->person.route_controller.is_none());
    CHECK(guest->person.look_at.target.is_none());
    CHECK(guest->favourite_ride.id == 2);
}

TEST_CASE("values stored under the wrong declared type are reinterpreted")
{
    Obj g("Guest", 1);
    g.put_i32("TimeToNextThink", std::bit_cast<i32>(2.5f));           // float seconds in an int slot
    g.put_f32("ThinksToNextBigThink", std::bit_cast<f32>(i32 { 7 })); // small count in a float slot
    g.put_i32("IsInPark", 0).put_i32("PersonType", 2).put_i32("LookAtExtra", std::bit_cast<i32>(0.5f));
    g.put_i32("NameS", 5).put_f32("StateTarget", 1.0f).str("PhotosTaken", u"x");
    const auto w = make_world({ g });
    const auto guest = build(&*w, 1, make_guest);
    REQUIRE(guest);
    CHECK(guest->person.time_to_next_think.value == 2.5f);
    CHECK(guest->person.thinks_to_big_think == 7);
    CHECK_FALSE(guest->in_park);
    CHECK(guest->person.type == PersonType::Adult);
    CHECK(guest->person.look_at.extra_bits == std::bit_cast<u32>(0.5f));
    CHECK(guest->person.name.empty());           // not a string: ignored
    CHECK(guest->person.state_target.is_none()); // not a reference: ignored
    CHECK(guest->counters.photos == 0);
}

TEST_CASE("unknown enumeration values are kept")
{
    Obj g("Guest", 1);
    g.put_i32("State", 9999).put_i32("SubState", -3).put_i32("PersonType", 77).put_u8("PreferedRideIntensity", 9).put_u8("NauseaTolerance", 200);
    const auto w = make_world({ g });
    const auto guest = build(&*w, 1, make_guest);
    REQUIRE(guest);
    CHECK(static_cast<i32>(guest->person.state) == 9999);
    CHECK(guest->person.sub_state == -3);
    CHECK_FALSE(guest->person.guest_state().has_value());
    CHECK(static_cast<u8>(guest->person.type) == 77);
    CHECK(static_cast<u8>(guest->ride_preference.intensity) == 9);
    CHECK(static_cast<u8>(guest->nausea_tolerance) == 200);
    CHECK(std::string(to_string(guest->person.state)) == "other");
    CHECK(std::string(to_string(PersonState::Lost)) == "lost");
}

TEST_CASE("builders reject objects of another class")
{
    const auto w = make_world({ blank("Ride", 1) });
    CHECK_FALSE(build(&*w, 1, make_guest).has_value());
    CHECK_FALSE(build(&*w, 1, make_staff).has_value());
    CHECK_FALSE(build(&*w, 1, make_animal).has_value());
    CHECK_FALSE(build(&*w, 1, make_guest_group).has_value());
    CHECK_FALSE(build(&*w, 1, make_litter).has_value());
}

TEST_CASE("staff roles carry their own data")
{
    Obj h("Handyman", 1);
    h.put_i32("PersonType", 4).put_i32("State", 14).put_i32("StaffTypeId", 2).put_i32("WageLevel", 2).put_i32("Training", 3);
    h.put_f32("Laziness", 0.5f).put_f32("Happiness", 0.75f).put_f32("ThinkTimer", 3.5f).put_i32("ThinksSinceHappy", -1);
    h.put_u8("StartCol", 10).put_u8("StartRow", 20).put_u8("GridSizeX", 5).put_u8("GridSizeY", 6).boolean("StartState", true);
    h.put_i32("BinsEmptied", 3).put_i32("PathsSwept", 8).vec3("DutyWayPoint", 1, 2, 3);
    Obj v("Vendor", 2);
    v.put_i32("PersonType", 8).ref("SceneryItem", 1).ref("AttractionInstance", 555).ref("Customer", 0);
    Obj m("Mechanic", 3);
    m.put_i32("ObjectsFixed", 4).put_f32("StateTimer", 1.5f).ref("ObjectMechanicInfo", 1).jobs("Jobs", { { 2, 2 }, { 1, 1 } });
    Obj k("AnimalKeeper", 4);
    k.put_i32("PersonType", 9).refs("SheltersToFill", { 1, 1, 777 }).put_i32("EnclosureID", 3).put_i32("Holding", 1);
    Obj l("LifeGuard", 5);
    l.ref("LifeGuardChair", 1).boolean("ChairBeenSet", true);
    Obj i("ParkInspector", 6);
    i.put_i32("PersonType", 3).put_i32("StaffTypeId", -1).put_i32("CurrentTask", 3).put_f32("TaskGapTime", 1.5f).put_i32("NumRidesDone", 3).put_f32("QueueingTime", 12.5f);
    // Looked at lately is the second flag; the first alone is a report held back.
    i.jobs("EvaluationHandler", { { 2, 2 }, { 3, 1 }, { 1, 3 } }, "EvaluatedRecentlyFlags");
    Obj e("Entertainer", 7);
    e.put_u8("SubType", 5).put_i32("ShowPieceIndex", 2).boolean("Bad", true);
    Obj s("SecurityGuard", 8);
    const auto w = make_world({ h, v, m, k, l, i, e, s });

    const auto hs = build(&*w, 1, make_staff);
    REQUIRE(hs);
    CHECK(hs->kind == StaffKind::Handyman);
    CHECK(hs->person.type == PersonType::Handyman);
    CHECK(hs->type_id == 2);
    CHECK(hs->wage_level == 2);
    CHECK(hs->training == 3);
    CHECK(hs->laziness == 0.5f);
    CHECK(hs->happiness == 0.75f);
    CHECK_FALSE(hs->thinks_since_happy);
    CHECK(hs->patrol.start_col == 10);
    CHECK(hs->patrol.size_y == 6);
    CHECK(hs->patrol.start_state);
    const auto* hw = std::get_if<HandymanWork>(&hs->work);
    REQUIRE(hw != nullptr);
    CHECK(hw->bins_emptied == 3);
    CHECK(hw->paths_swept == 8);
    CHECK(hw->duty_waypoint == PeopleVec3 { 1, 2, 3 });

    const auto vs = build(&*w, 2, make_staff);
    REQUIRE(vs);
    const auto* vw = std::get_if<VendorWork>(&vs->work);
    REQUIRE(vw != nullptr);
    CHECK(vw->scenery_item.id == 1);
    CHECK(vw->attraction_instance.is_none());
    CHECK(vs->wage_level == 1);   // default
    CHECK(vs->happiness == 0.5f); // default

    const auto ms = build(&*w, 3, make_staff);
    REQUIRE(ms);
    CHECK(ms->person.type == PersonType::Mechanic); // from the class when the attribute is absent
    const auto* mw = std::get_if<MechanicWork>(&ms->work);
    REQUIRE(mw != nullptr);
    CHECK(mw->objects_fixed == 4);
    CHECK(mw->state_timer == 1.5f);
    CHECK(mw->info.id == 1);
    REQUIRE(mw->jobs.size() == 2); // In turn, the one they are on first
    CHECK(mw->jobs[0].attraction.id == 2);
    CHECK(mw->jobs[0].tasks == 2);
    CHECK(mw->jobs[1].attraction.id == 1);
    CHECK(mw->jobs[1].tasks == 1);

    const auto ks = build(&*w, 4, make_staff);
    REQUIRE(ks);
    const auto* kw = std::get_if<KeeperWork>(&ks->work);
    REQUIRE(kw != nullptr);
    REQUIRE(kw->shelters_to_fill.size() == 3);
    CHECK(kw->shelters_to_fill[2].is_none());
    CHECK(kw->enclosure_id == 3);
    CHECK(kw->holding == KeeperTool::Shovel);

    const auto ls = build(&*w, 5, make_staff);
    REQUIRE(ls);
    CHECK(ls->kind == StaffKind::LifeGuard);
    CHECK(std::get<LifeGuardWork>(ls->work).chair_been_set);

    const auto is = build(&*w, 6, make_staff);
    REQUIRE(is);
    CHECK(is->kind == StaffKind::ParkInspector);
    CHECK(is->person.type == PersonType::Special);
    const auto* iw = std::get_if<InspectorWork>(&is->work);
    REQUIRE(iw != nullptr);
    CHECK(iw->task == 3);
    CHECK(iw->task_gap.value == 1.5f);
    CHECK(iw->rides_done == 3);
    CHECK(iw->queued.value == 12.5f);
    REQUIRE(iw->evaluated.size() == 2);
    CHECK(iw->evaluated[0].id == 2);
    CHECK(iw->evaluated[1].id == 1);

    const auto es = build(&*w, 7, make_staff);
    REQUIRE(es);
    CHECK(es->person.sub_type == 5);
    CHECK(std::get<EntertainerWork>(es->work).bad);

    const auto ss = build(&*w, 8, make_staff);
    REQUIRE(ss);
    CHECK(ss->kind == StaffKind::SecurityGuard);
    CHECK(std::string(to_string(ss->kind)) == "security-guard");
}

TEST_CASE("animals of each kind")
{
    Obj d("Duck", 1);
    d.matrix("WorldMatrix", 7, 8, 9).put_i32("AnimType", 2).put_i32("State", 512).put_i32("SubState", 1).put_u8("Palette", 3);
    d.boolean("Leader", true).ref("LeftDuck", 2).ref("RightDuck", 888).put_f32("StateTimer", 4.5f).put_f32("TimeInPark", 100);
    d.vec3("TargetPos", 1, 2, 3);
    Obj f("Fish", 2);
    f.put_i32("FishType", 2).put_f32("SwimRadius", 0.5f).ref("LeftFish", 1).put_f32("SwimSpeedPerStep", 0.25f).put_f32("NormalSwimSpeed", 3);
    f.put_f32("SwimSlowAtTarget", std::bit_cast<f32>(kFill));
    Obj g("Seagull", 3);
    g.ref("Victim", 1).put_i32("LitterPecked", 4).put_i32("GuestsAttacked", 1);
    const auto w = make_world({ d, f, g });

    const auto da = build(&*w, 1, make_animal);
    REQUIRE(da);
    CHECK(da->kind == AnimalKind::Duck);
    CHECK(da->position == PeopleVec3 { 7, 8, 9 });
    CHECK(da->state == 512);
    CHECK(da->palette == 3);
    CHECK(da->leader);
    CHECK(da->left.id == 2);
    CHECK(da->right.is_none());
    CHECK(da->state_timer == 4.5f);
    CHECK(da->target == PeopleVec3 { 1, 2, 3 });

    const auto fa = build(&*w, 2, make_animal);
    REQUIRE(fa);
    CHECK(fa->kind == AnimalKind::Fish);
    CHECK(fa->fish_type == 2);
    CHECK(fa->left.id == 1);
    CHECK(fa->swim_speed_per_step == 0.25f);
    CHECK(fa->normal_swim_speed == 3.0f);

    const auto ga = build(&*w, 3, make_animal);
    REQUIRE(ga);
    CHECK(ga->kind == AnimalKind::Seagull);
    CHECK(ga->victim.id == 1);
    CHECK(ga->litter_pecked == 4);
}

TEST_CASE("zoo animal")
{
    Obj z("WildAnimal", 1);
    z.str("FirstAndMiddleName", u"Rex the").boolean("IsMale", true).boolean("IsAdult", false).put_f32("DateOfBirth", -50);
    z.put_f32("Health", 0.5f).put_i32("AdoptionFee", 100).put_i32("SSHunger", 12).put_f32("PregnancyTimer", -1);
    z.ref("Entry", 2).ref("FamilyMembership", 31337).thoughts("ThoughtsAbout", { { 0, 0, 250, 3, 9 } });
    z.put_f32("LowHealthTimer", 200).put_f32("ColonFullness", 0.25f).put_i32("FoodTroughsEmptyCounter", 2).put_i32("AllFoodTroughsOccupiedCounter", 3);
    z.put_i32("FailedToReachShelterCounter", 4).put_i32("FailedToGiveBirthAtShelterCounter", 1).put_f32("Greed", 0.55f);
    // One adopter still in the park, one long gone.
    z.adopters("AdoptionList", { { 3, u"Ann B", 125 }, { 31337, u"Cy D", 100 } });
    const auto w = make_world({ z, blank("Entry", 2), blank("Guest", 3) });
    const auto a = build(&*w, 1, make_zoo_animal);
    REQUIRE(a);
    CHECK(a->first_names == "Rex the");
    CHECK(a->is_male);
    CHECK_FALSE(a->is_adult);
    CHECK(a->date_of_birth == -50.0f);
    CHECK(a->health == 0.5f);
    CHECK(a->adoption_fee == 100);
    CHECK(a->species_hunger == 12);
    CHECK(a->low_health_time == 200.0f);
    CHECK(a->colon_fullness == 0.25f);
    CHECK(a->troughs_found_empty == 2);
    CHECK(a->troughs_found_taken == 3);
    CHECK(a->greed == doctest::Approx(0.55f));
    CHECK(a->house_out_of_reach == 4);
    CHECK(a->births_away_from_house == 1);
    CHECK_FALSE(a->pregnancy_timer);
    CHECK(a->entry.id == 2);
    CHECK(a->family_membership.is_none());
    CHECK(a->thoughts[0].id == 250);
    REQUIRE(a->adopters.size() == 2);
    CHECK(a->adopters[0].guest.id == 3);
    CHECK(a->adopters[0].name == "Ann B");
    CHECK(a->adopters[0].fee == 125);
    CHECK(a->adopters[1].guest.is_none());
    CHECK(a->adopters[1].name == "Cy D");
}

TEST_CASE("a zoo animal takes its species from its entry and its place from its visual")
{
    Obj z("WildAnimal", 1);
    z.ref("Entry", 2).ref("Visual", 3);
    Obj e("WASDatabaseEntry", 2);
    e.str("SYMBOLNAME", u"wombat");
    Obj v("WildAnimalVisual", 3);
    v.matrix("WorldMatrix", 4, 5, 6);
    const auto w = make_world({ z, e, v });
    const auto model = load_people(&w->file, &*w->index);
    REQUIRE(model);
    REQUIRE(model->zoo_animals.size() == 1);
    const auto& a = model->zoo_animals[0];
    CHECK(a.species == "wombat");
    CHECK(a.world[0] == 1.0f);
    CHECK(a.world[12] == 4.0f);
    CHECK(a.world[14] == 6.0f);
}

TEST_CASE("a zoo animal finds its parents and its young's father through its family members")
{
    // A young one (1) whose member (2) names its mother's member (4) and its father's animal (5) straight; its mother
    // (3) carries young by the father, named through his member (6); a dangling member reference names nobody.
    // Objects of one class share their fields, as in a save.
    const auto animal = [](u64 id, u64 member, u64 mate, i32 flags, f32 rest) {
        Obj a("WildAnimal", id);
        a.ref("FamilyMembership", member).ref("FatherFamilyMember", mate).put_i32("Flags", flags).put_f32("DontBreedTimer", rest);
        return a;
    };
    const auto family_member = [](u64 id, u64 who, u64 mother, u64 father) {
        Obj m("WildAnimalFamilyMember", id);
        m.ref("Member", who).ref("Mother", mother).ref("Father", father);
        return m;
    };
    const Obj young = animal(1, 2, 0, 3, -1);
    const Obj member = family_member(2, 1, 4, 5);
    const Obj mother = animal(3, 4, 6, 0, 720);
    const Obj her_member = family_member(4, 3, 77, 77);
    const Obj father = animal(5, 6, 0, 0, 0);
    const Obj his_member = family_member(6, 5, 0, 0);
    const auto w = make_world({ young, member, mother, her_member, father, his_member });
    const auto model = load_people(&w->file, &*w->index);
    REQUIRE(model);
    REQUIRE(model->zoo_animals.size() == 3);
    const auto& y = model->zoo_animals[0];
    CHECK(y.flags == 3);
    CHECK(y.dont_breed_timer == -1.0f);
    CHECK(y.mother.id == 3);
    CHECK(y.father.id == 5);
    CHECK(y.mate.is_none());
    const auto& m = model->zoo_animals[1];
    CHECK(m.dont_breed_timer == 720.0f);
    CHECK(m.mate.id == 5);
    CHECK(m.mother.is_none());
    CHECK(m.father.is_none());
}

TEST_CASE("an animal house's care names the placed house and how often it is fed")
{
    Obj h("AnimalShelter", 1);
    h.ref("Shelter", 2).put_i32("FeedingInterval", 2).put_f32("TimeSinceFeeding", 90).ref("FoodTrough", 3);
    // Two food items in its trough, one eaten down to a third.
    Obj trough("FoodTrough", 3);
    trough.refs("Foods", { 4, 5 });
    Obj half("TroughFood", 4);
    half.put_i32("Eats", 1).put_i32("EatsTotal", 3);
    Obj whole("TroughFood", 5);
    whole.put_i32("Eats", 3).put_i32("EatsTotal", 3);
    const auto w = make_world({ h, blank("SceneryItem", 2), trough, half, whole });
    const auto model = load_people(&w->file, &*w->index);
    REQUIRE(model);
    REQUIRE(model->animal_houses.size() == 1);
    CHECK(model->animal_houses[0].house.id == 2);
    CHECK(model->animal_houses[0].feeding == 2);
    CHECK(model->animal_houses[0].since_fed == 90.0f);
    REQUIRE(model->animal_houses[0].food);
    CHECK(*model->animal_houses[0].food == doctest::Approx(4.0f / 6));
}

TEST_CASE("a guest keeps what they have seen, and the park its player made families")
{
    Obj g("Guest", 1);
    g.ref("SeenSpeciesList", 2);
    Obj seen("PersistentObjectsSeen", 2);
    seen.seen("ObjectsSeen", { { 3, 120.5f }, { 0, 0 } }).put_i32("ObjectsSeenSize", 3);
    Obj family("AvatarDatabaseEntry", 4);
    family.str("AvatarName", u"The Smiths").ref("GuestGroup", 5).put_i32("Version", 2);
    const auto w = make_world({ g, seen, blank("SceneryItem", 3), family, blank("GuestGroup", 5) });
    const auto model = load_people(&w->file, &*w->index);
    REQUIRE(model);
    REQUIRE(model->guests.size() == 1);
    const auto& objects = model->guests[0].objects_seen;
    REQUIRE(objects.size() == 2);
    CHECK(objects[0].object.id == 3);
    CHECK(objects[0].time == 120.5f);
    CHECK(objects[1].object.is_none());
    CHECK(model->guests[0].raw_objects_seen_size == 3);
    REQUIRE(model->families.size() == 1);
    CHECK(model->families[0].name == "The Smiths");
    CHECK(model->families[0].group.id == 5);
    CHECK(model->families[0].raw_version == 2);
}

TEST_CASE("guest groups, holders, items and litter")
{
    Obj g("GuestGroup", 1);
    g.put_i32("GuestGroupType", 4).put_i32("NumMembers", 3).ref("Leader", 10).refs("Members", { 10, 11, 9999, 0 });
    g.put_i32("FlockState", 16).put_f32("MinFood", 0.5f).put_f32("AvgSunBurn", 0.25f).put_i32("SetPieceType", 2);
    g.vec3s("SetPiecePos", { { 1, 2, 3 }, { 4, 5, 6 } }).boolean("SetPieceTakePhoto", true);
    g.put_f32("SetPiecePause", -1.25f).vec3("SetPiecePhotoF", 0, 0, 1).ref("SetPieceVistaPoint", 10).put_i32("NumMembersAlignedForPhoto", 2).ref("InPoolTarget", 11);
    g.put_i32("NextChooser", 3).put_i32("DesiredObjects", 512).put_i32("NextActorAnim", 35).boolean("FirstDecision", true);
    Obj hands("HoldHandsRouteController", 7);
    hands.put_f32("Angle", 1.5f).put_i32("AnimLeft", 191).put_i32("AnimMiddle", 0).put_i32("AnimRight", 190).put_f32("OffsetLeft", -0.25f).put_f32("OffsetRight", 0.25f);
    hands.ref("PeepLeft", 10).ref("PeepMiddle", 0).ref("PeepRight", 11).vec3("Position", 3, 0, 4).put_f32("Radius", 2).put_i32("Size", 2);
    hands.put_f32("Speed", 0.75f).put_f32("SpeedLeft", 0.5f).put_f32("SpeedMiddle", 1).put_f32("SpeedRight", 0.25f).way("WayPoints", { 1, 2, 0xffff }, { { 1, 0, 2 }, { 3, 0, 4 }, { 5, 0, 6 } });
    Obj h("GuestHolders", 2);
    h.ref("Person", 10).put_i32("ConsumingItem", -1).ref("LHandHolder", 3).ref("RHandHolder", 4040).put_i32("HiddenBits", 88);
    Obj c("CarriedItemInstance", 3);
    c.ref("CIDEntry", 10).str("Name", u"Thing").put_f32("Drink", -0.5f).boolean("Bad", true).put_u8("FlexiColour1", 4);
    Obj s("ShopItemInstance", 4);
    s.str("Name", u"Item").put_i32("Price", 150).put_i32("TotalSold", 12).ref("Stall", 10);
    Obj x("ShopExtraInstance", 5);
    x.put_i32("Setting", 3);
    Obj t("Litter", 6);
    t.vec3("Position", 1, 0, 2).vec3("Orientation", 0, 1.5f, 0).put_u8("LitterType", 3).put_u8("LitterState", 1).put_f32("CreateTime", 9).ref("PathTile", 10);
    const auto w = make_world({ g, h, c, s, x, t, hands, blank("Guest", 10), blank("Guest", 11) });

    const auto grp = build(&*w, 1, make_guest_group);
    REQUIRE(grp);
    CHECK(grp->group_type == 4);
    CHECK(grp->num_members == 3);
    CHECK(grp->leader.id == 10);
    REQUIRE(grp->members.size() == 4);
    CHECK(grp->members[2].is_none());
    CHECK(grp->live_members() == 2);
    CHECK(grp->flock_state == 16);
    CHECK(grp->average_mood.sunburn == 0.25f);
    CHECK(grp->set_piece_positions.size() == 2);
    CHECK(grp->set_piece_positions[1] == PeopleVec3 { 4, 5, 6 });
    CHECK(grp->set_piece_take_photo);
    CHECK(grp->set_piece_pause == -1.25f);
    CHECK(grp->set_piece_photo_f == PeopleVec3 { 0, 0, 1 });
    CHECK(grp->set_piece_vista_point.id == 10);
    CHECK(grp->members_aligned_for_photo == 2);
    CHECK(grp->in_pool_target.id == 11);
    CHECK(grp->raw_next_chooser == 3);
    CHECK(grp->raw_desired_objects == 512);
    CHECK(grp->raw_next_actor_anim == 35);
    CHECK(grp->raw_first_decision);

    const auto route = build(&*w, 7, make_hand_hold_route);
    REQUIRE(route);
    CHECK(route->left.id == 10);
    CHECK(route->middle.is_none());
    CHECK(route->right.id == 11);
    CHECK(route->position == PeopleVec3 { 3, 0, 4 });
    CHECK(route->angle.value == 1.5f);
    CHECK(route->radius == 2.0f);
    CHECK(route->size == 2);
    CHECK(route->offset_left == -0.25f);
    CHECK(route->speeds == std::array { 0.5f, 1.0f, 0.25f });
    CHECK(route->raw_anims == std::array { 191, 0, 190 });
    REQUIRE(route->way_points.size() == 3);
    CHECK(route->way_points[2] == PeopleVec3 { 5, 0, 6 });
    CHECK(route->raw_way_point_words == std::array<u16, 3> { 1, 2, 0xffff });

    const auto hold = build(&*w, 2, make_item_holder);
    REQUIRE(hold);
    CHECK(hold->owner.id == 10);
    CHECK_FALSE(hold->consuming_slot);
    CHECK(hold->left_hand.id == 3);
    CHECK(hold->right_hand.is_none());
    CHECK(hold->hidden_parts == 88u);

    const auto item = build(&*w, 3, make_carried_item);
    REQUIRE(item);
    CHECK(item->definition.id == 10);
    CHECK(item->name == "Thing");
    CHECK(item->drink == -0.5f);
    CHECK(item->bad);
    CHECK(item->colours[1] == 4);
    CHECK_FALSE(item->inventory_choice);

    const auto shop = build(&*w, 4, make_shop_item);
    REQUIRE(shop);
    CHECK(shop->price == 150);
    CHECK(shop->total_sold == 12);
    CHECK(shop->stall.id == 10);

    const auto extra = build(&*w, 5, make_shop_extra);
    REQUIRE(extra);
    CHECK(extra->setting == 3);

    const auto lit = build(&*w, 6, make_litter);
    REQUIRE(lit);
    CHECK(lit->position == PeopleVec3 { 1, 0, 2 });
    CHECK(lit->orientation.y == 1.5f);
    CHECK(lit->type == 3);
    CHECK(lit->state == LitterState::Carried);
    CHECK(lit->create_time == 9.0f);
    CHECK(lit->path_tile.id == 10);
}

TEST_CASE("hostile list counts do not allocate or fail")
{
    Obj g("GuestGroup", 1);
    g.hostile_refs("Members", 0xFFFFFFFFu).put_i32("NumMembers", -5);
    Obj p("Guest", 2);
    p.hostile_refs("AttractionsVisited", 0x7FFFFFFFu).hostile_refs("RecentThoughts", 0xFFFFFFF0u);
    Obj k("AnimalKeeper", 3);
    k.hostile_refs("SheltersToFill", 0x10000000u);
    const auto w = make_world({ g, p, k });
    const auto model = load_people(&w->file, &*w->index);
    REQUIRE(model);
    REQUIRE(model->groups.size() == 1);
    CHECK(model->groups[0].live_members() == 0);
    CHECK(model->groups[0].num_members == -5);
    REQUIRE(model->guests.size() == 1);
    CHECK(model->guests[0].person.attractions_visited.empty());
    CHECK(model->guests[0].person.thoughts[0].empty());
    CHECK(model->staff.size() == 1);
    // A negative stored count is reported, not trusted.
    const auto issues = validate(&*model);
    CHECK(std::any_of(issues.begin(), issues.end(), [](const Issue& i) { return i.kind == IssueKind::GroupMemberCountMismatch; }));
}

TEST_CASE("oversized member lists are truncated")
{
    std::vector<u64> many(kMaxGroupMembers + 20, 2);
    Obj g("GuestGroup", 1);
    g.refs("Members", many);
    const auto w = make_world({ g, blank("Guest", 2) });
    const auto grp = build(&*w, 1, make_guest_group);
    REQUIRE(grp);
    CHECK(grp->members.size() == kMaxGroupMembers);
}

namespace
{
    Obj consistent_guest(u64 id, u64 group, u64 holder, f32 food = 0.5f, i32 drink_spent = 10, i32 total = 10)
    {
        Obj g("Guest", id);
        g.put_i32("PersonType", 2).ref("GuestGroup", group).ref("MyHolders", holder);
        g.group("CashInfo", { Obj::fi("ATMCash", 100), Obj::fi("CurrentCash", 50), Obj::fi("SpentOnDrink", drink_spent), Obj::fi("SpentOnFood", 0), Obj::fi("SpentOnParkEntry", 0), Obj::fi("SpentOnRides", 0), Obj::fi("SpentOnSouvenirs", 0), Obj::fi("TotalSpent", total), Obj::fi("WithdrawnCash", 0) });
        g.group("Consumption", { Obj::ff("FoodF", food), Obj::ff("DrinkF", 0.5f), Obj::ff("ToiletF", 0.5f) });
        return g;
    }
} // namespace

TEST_CASE("a consistent population validates cleanly")
{
    Obj grp("GuestGroup", 20);
    grp.put_i32("NumMembers", 2).refs("Members", { 1, 2, 0 });
    Obj h1("GuestHolders", 30), h2("GuestHolders", 31), hs("GuestHolders", 32);
    h1.ref("Person", 1);
    h2.ref("Person", 2);
    hs.ref("Person", 40);
    Obj st("Handyman", 40);
    st.put_i32("PersonType", 4).ref("MyHolders", 32);
    const auto w = make_world({ consistent_guest(1, 20, 30), consistent_guest(2, 20, 31), grp, h1, h2, hs, st });
    const auto model = load_people(&w->file, &*w->index);
    REQUIRE(model);
    CHECK(model->guests.size() == 2);
    CHECK(model->staff.size() == 1);
    CHECK(model->holders.size() == 3);
    CHECK(model->groups.size() == 1);
    CHECK(validate(&*model).empty());
}

TEST_CASE("validation reports broken invariants")
{
    auto bad = consistent_guest(1, 777, 30); // group does not exist
    const auto out_of_range = consistent_guest(2, 20, 99, 1.5f, 50, 10);
    Obj grp("GuestGroup", 20);
    grp.put_i32("NumMembers", 1).refs("Members", { 1, 40 }); // member 40 is not a guest, count wrong
    Obj h("GuestHolders", 30);
    h.ref("Person", 1);
    Obj orphan("GuestHolders", 31);
    orphan.ref("Person", 40);
    Obj notperson("Ride", 40);
    const auto w = make_world({ bad, out_of_range, grp, h, orphan, notperson });
    const auto model = load_people(&w->file, &*w->index);
    REQUIRE(model);
    const auto issues = validate(&*model);
    const auto has = [&](IssueKind k, u64 id) { return std::any_of(issues.begin(), issues.end(), [&](const Issue& i) { return i.kind == k && i.id == id; }); };
    CHECK(has(IssueKind::GuestWithoutGroup, 1));
    CHECK(has(IssueKind::PersonWithoutHolder, 2));
    CHECK(has(IssueKind::StatOutOfRange, 2));
    CHECK(has(IssueKind::SpendingBelowCategories, 2));
    CHECK(has(IssueKind::GroupMemberNotGuest, 20));
    CHECK(has(IssueKind::GroupMemberCountMismatch, 20));
    CHECK(has(IssueKind::HolderOwnerNotPerson, 31));
    CHECK(std::string(to_string(IssueKind::StatOutOfRange)) == "stat-out-of-range");
}

TEST_CASE("part groups name the sets people are dressed from")
{
    Obj g("PPGDatabaseEntry", 7);
    g.str("SymbolName", u"XY01_BODY").put_u8("PartGroup", 1).put_u8("PeopleSex", 1).put_u8("PeopleType", 2);
    const auto w = make_world({ g, blank("Ride", 1) });
    CHECK_FALSE(build(&*w, 1, [](const auto* d, const auto*) { return make_part_group(d); }).has_value());
    const auto group = build(&*w, 7, [](const auto* d, const auto*) { return make_part_group(d); });
    REQUIRE(group);
    CHECK(group->id == 7);
    CHECK(group->symbol == "XY01_BODY");
    CHECK(group->section == 1);
    CHECK(group->sex == 1);
    CHECK(group->type == 2);

    const auto model = load_people(&w->file, &*w->index);
    REQUIRE(model);
    REQUIRE(model->part_groups.size() == 1);
    CHECK(model->part_groups[0].symbol == "XY01_BODY");
}

TEST_CASE("an empty save gives an empty model")
{
    const auto w = make_world({ blank("Ride", 1) });
    const auto model = load_people(&w->file, &*w->index);
    REQUIRE(model);
    CHECK(model->guests.empty());
    CHECK(model->staff.empty());
    CHECK(model->animals.empty());
    CHECK(validate(&*model).empty());
}

TEST_CASE("patrol area: runs of tiles in and out along the walk")
{
    // The walk's grid, 3 wide and 2 tall, goes (0,0) (1,0) (0,1) (1,1) (2,0) (2,1), places 0 1 3 4 2 5 counted
    // row by row; the box is 2 columns by 3 rows, its rows counted from the last: places 0 and 1 are its third row.
    PatrolArea area { .start_col = 10, .start_row = 20, .size_x = 3, .size_y = 2, .start_state = false, .runs = { 1, 2, 3 } };
    CHECK(patrol_tiles(&area) == std::vector<PatrolTile> { { 11, 22 }, { 11, 21 } });
    area.start_state = true;
    CHECK(patrol_tiles(&area) == std::vector<PatrolTile> { { 10, 22 }, { 10, 20 }, { 10, 21 }, { 11, 20 } });
    area.runs = { 6 };
    CHECK(patrol_tiles(&area)->size() == 6);
    // 2 wide and 3 tall: (0,0) (1,0) (0,1) (0,2) (1,1) (1,2), places 0 1 2 4 3 5; a box of 3 columns by 2 rows.
    area = { .start_col = 0, .start_row = 0, .size_x = 2, .size_y = 3, .start_state = false, .runs = { 3, 1, 2 } };
    CHECK(patrol_tiles(&area) == std::vector<PatrolTile> { { 1, 0 } });
    area.runs = { };
    CHECK(patrol_tiles(&area)->empty());
}

TEST_CASE("patrol area: runs that do not fit the box are an error")
{
    PatrolArea area { .start_col = 1, .start_row = 1, .size_x = 3, .size_y = 2, .start_state = true };
    area.runs = { 2, 1 };
    CHECK(patrol_tiles(&area).error() == PatrolError::RunsShort);
    area.runs = { 6, 1 };
    CHECK(patrol_tiles(&area).error() == PatrolError::RunsTooLong);
    area.runs = { 4, 3 };
    CHECK(patrol_tiles(&area).error() == PatrolError::RunsTooLong);
    area.runs = { 0, 6 };
    CHECK(patrol_tiles(&area).error() == PatrolError::BadRun);
    area.runs = { 6, -1 };
    CHECK(patrol_tiles(&area).error() == PatrolError::BadRun);
    area.size_x = 0;
    area.runs = { 1 };
    CHECK(patrol_tiles(&area).error() == PatrolError::EmptyBox);
}

TEST_CASE("make_staff reads the patrol area's runs")
{
    Obj h("Handyman", 1);
    h.put_u8("StartCol", 4).put_u8("StartRow", 5).put_u8("GridSizeX", 2).put_u8("GridSizeY", 2).boolean("StartState", true).ints("PatrolZoneEncoded", { 1, 2, 1 });
    const auto w = make_world({ h });
    const auto s = build(&*w, 1, make_staff);
    REQUIRE(s);
    CHECK(s->patrol.runs == std::vector<i32> { 1, 2, 1 });
    CHECK(patrol_tiles(&s->patrol) == std::vector<PatrolTile> { { 4, 6 }, { 5, 5 } });
}
