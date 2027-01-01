// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guests: who they are, what they need and feel, what they have to spend, and the steps that move them through
// a tick (needs, walking, following their party, spacing out and arriving where they head). The components
// here, the helpers the other systems share, and those steps.
#pragma once

#include "core/types.hpp"
#include "profiling/profiler.hpp"
#include "simulation/components.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace rct3::simulation::tuning
{
    struct TasteBand;
}

namespace rct3::simulation::staff
{
    struct Patrol;
}

namespace rct3::simulation
{

    struct SimWorld;
    class Workers;
    struct Ware;

    enum class AgeGroup : u8
    {
        Child,
        Teen,
        Adult,
    };

    struct Visitor
    {
        AgeGroup age = AgeGroup::Adult;
        bool female = false;
        std::string name;
        i64 arrived = 0;      ///< Tick the visitor entered the park; below nought for one already in a park loaded
        bool avatar = false;  ///< Made by the player, who keeps the photos taken of them
        bool leaving = false; ///< Decided to go home: goes, with their party, at the next chance
    };

    struct Needs
    {
        units::Share hunger { };
        units::Share thirst { };
        units::Share bladder { };
        units::Share swim { }; ///< Wish to go swimming, grown by how much they like pools
    };

    struct Mood
    {
        units::Share happiness { 0.5f };
        units::Share energy { 0.5f };
        units::Share nausea { };
        units::Share tolerance { 0.5f }; ///< How well the guest's stomach takes rides: the higher, the wilder the rides they go on and the slower they sicken
        units::Share wet { };            ///< From dry (0) to soaked (1)
        units::Share heat { };           ///< From cool (0) to sweltering (1), out in the hot sun
        units::Share sunburn { };        ///< From none (0) to burnt red (1), out in the warm sun
    };

    /// A place outside the park, mostly where its road leaves the map, where arriving guests appear and walk to
    /// the gate from, and where those going home walk off.
    struct GuestSpawn
    {
        NodeId node { };
    };

    /// A guest on the paths outside the park, between a spawn point and the gate.
    struct Outside
    {
        enum class Way : u8
        {
            In,         ///< Walking to the gate, not paid yet
            TurnedAway, ///< Could not pay at the gate, walking back
            Home,       ///< Walking home from the gate
        };
        Way way = Way::In;
    };

    /// Guests in and out of the gate so far, in the registry's context, by AgeGroup.
    struct Turnstile
    {
        std::array<u32, 3> in { };
        std::array<u32, 3> out { };
        u32 turned_away = 0; ///< Parties that could not pay to come in
    };

    /// The intensity of rides a guest likes, 0..1 as rides are rated; any when they have none.
    struct Taste
    {
        units::Share least { };
        units::Share most { 1 };
        units::Share pools { 0.5f }; ///< How much they like swimming, which their wish to swim grows by
    };

    /// A guest carrying an umbrella, up while it rains.
    struct Umbrella
    {
    };

    /// A guest wearing sun cream, which slows their burning in the sun by its protection factor.
    // shortcut: it lasts until they go home; upgrade when how long it lasts in the original is seen.
    struct SunCream
    {
        f32 spf = 1;
    };

    /// A guest carrying a park map. Their party goes for rides more often, and they look at it on picking one.
    struct ParkMap
    {
    };

    /// Food or drink a guest carries from a stall, in their left hand: eaten or drunk a bite at a time, then
    /// held as an empty (a wrapper, a cup) until they are rid of it: in a bin, in a pocket, or on the path.
    struct Carried
    {
        static constexpr u8 kPockets = 2; ///< As saved guests have: a left and a right one

        entt::entity stall = entt::null; ///< Where it came from, for what it looks like
        u8 ware = 0;                     ///< Its place on that stall's menu
        u8 kind = 0;                     ///< As Litter::kind, once dropped
        bool food = true;                ///< Else drink
        u8 bites = 0;                    ///< Left; none once it is an empty
        units::Share fill { };           ///< Hunger or thirst each bite takes away
        units::Seconds since { };        ///< Since the last bite, or since it was finished
        bool held = true;                ///< In hand; else only empties in their pockets are left
        u8 pocketed = 0;                 ///< Empties in their pockets, up to kPockets
    };

    /// The stall, facility or ride a guest was at last; not a stall they left with nothing. Their party does not go back to a stall or
    /// toilet for as long as it is the last place one of them was.
    struct LastVisit
    {
        entt::entity at = entt::null;
    };

    /// A look a guest gives something they walk on past, their head turned towards it a moment.
    struct Glance
    {
        entt::entity at = entt::null; ///< The path item looked at: jumping fountains
        units::Seconds left { };
    };

    /// What brings guests to the park, in the registry's context, kept up from the park as it runs. Guests
    /// come in at the plain weather rate when none is there.
    struct Draw
    {
        units::Money entrance_fee { };
        u32 pool_squares = 0;
        std::optional<f32> rating { }; ///< The park's, 0..1; none before it has one
        units::Money guest_cash { };   ///< What guests bring in on average; none for the tuning's
        units::Money guest_bank { };   ///< What cash machines can give them on average; none for the tuning's
        /// Parties marketing campaigns draw on top of these, as a share of them (simulation::park::campaign_pull),
        /// and of that the shares coming with a coupon for free entry and with one for a free ride on
        /// `coupon_ride`.
        f32 advertised = 0;
        f32 entry_coupons = 0;
        f32 ride_coupons = 0;
        std::optional<u64> coupon_ride { }; ///< The attraction's saved id (Attraction::saved)
        bool free_rides = false;            ///< The park charges for entry only: its rides, pools and galleries let everyone in free
        /// The park's own settings for guests coming in, 0..1, each none for the tuning's: their happiness, and how
        /// full of food and of drink they are (1 neither hungry nor thirsty). Guests come in a little over each.
        std::optional<f32> start_happiness { };
        std::optional<f32> start_food { };
        std::optional<f32> start_drink { };
        f32 generation_rate = 1; ///< The park's own setting, on how often parties come
    };

    /// What a ride, pool or viewing gallery charges a guest: its ticket price, or nothing in a park with free rides.
    [[nodiscard]] inline units::Money ride_price(const entt::registry* r, const Attraction* ride)
    {
        const auto* draw = r->ctx().find<Draw>();
        return draw != nullptr && draw->free_rides ? units::Money { } : ride->price;
    }

    /// A coupon from a marketing campaign that a guest came with: free entry to the park, or with a `ride` a free
    /// ride on it. Given up once used.
    /// shortcut: not kept in saves, so a guest saved holding one loses it; keep it once saved guests keep what
    /// they carry.
    struct Coupon
    {
        std::optional<u64> ride { }; ///< The attraction's saved id (Attraction::saved)
    };

    /// Coupons guests have used, in the registry's context.
    struct CouponsUsed
    {
        u32 entries = 0;
        u32 rides = 0;
    };

    /// Room in the park, in the registry's context, made by open rides that are not simulated yet (water
    /// slides, lazy rivers, rides with no timing): guests still come for them.
    struct RoomElsewhere
    {
        u32 guests = 0;
    };

    struct Wallet
    {
        units::Money cash { };
        units::Money bank { };      ///< What cash machines can still give them
        units::Money withdrawn { }; ///< What cash machines have given them
        /// What they have paid the park in all, and for each kind of thing; toilets and first aid count in all only.
        units::Money spent { };
        units::Money spent_entry { };
        units::Money spent_rides { };
        units::Money spent_food { };
        units::Money spent_drink { };
        units::Money spent_souvenirs { };
        bool needs_cash = false; ///< Could not afford something since they last drew cash
        f32 generosity = 1;      ///< How freely they give, from about 0.9 to 2.5: a generous guest adopts animals more readily
    };

    /// When a guest walking about next looks at an animal; on guests of parks with animals.
    struct AnimalWatch
    {
        units::Seconds next { };
    };

    /// `v` kept within 0..1.
    [[nodiscard]] f32 clamp01(f32 v);

    /// How much a guest must wish for a swim to go for one: more the cooler the day, less the hotter.
    [[nodiscard]] f32 swim_wish_needed(f32 temperature);

    /// Most a guest pays for `ware`: its item's worth for the weather, more in the cold for a hot drink and in
    /// the heat for an ice cream; `flat` where that is not known.
    [[nodiscard]] units::Money worth_of(const Ware* ware, units::Money flat, f32 temperature);

    /// The guest pays the park `price`, counted in all and under `on` (none: in all only), whether they
    /// could. The rest of their party makes up what they are short of, the richest first. The park takes it in
    /// on `line` of its Receipts.
    bool pay(entt::registry* r, entt::entity guest, units::Money price, units::Money Wallet::* on, park::LedgerLine line);

    /// The next tile for `who` wandering at `at`, not back where they came from unless it is the only way.
    [[nodiscard]] NodeId wander(const PathNetwork* paths, NodeId at, std::optional<NodeId> came, Dice* dice, Walker who, const staff::Patrol* patrol = nullptr);

    /// A lane near `was`, so walkers drift across the path rather than zigzag from tile to tile. A party
    /// member keeps `slot` off their party's middle, and the middle drifts so the whole ring stays on the path.
    [[nodiscard]] glm::vec2 new_lane(Dice* dice, glm::vec2 was, glm::vec2 slot = { });

    /// How far a walker on `s` goes from tile to tile, lane to lane.
    [[nodiscard]] f32 step_length(const PathNetwork* paths, const Stride* s);

    /// Takes a step just begun `left` world units along, what the tick's walk had left past the tile, so
    /// walkers keep their pace through tiles.
    void walk_on(const PathNetwork* paths, Stride* s, f32 left);

    /// Walkers turn half way towards the way they moved this tick, so a step aside every other tick does not
    /// swing them to and fro, and no faster than turn_rate.
    void face_moved(Pose* pose, f32 dt);

    /// Whether a guest is still eating what they bought.
    [[nodiscard]] bool eating(const entt::registry* r, entt::entity guest);

    /// Whether a guest is still eating or drinking what they bought.
    [[nodiscard]] bool munching(const entt::registry* r, entt::entity guest);

    /// Frees a guest's hand of the empty in it: into a pocket, or onto path tile `at` when both are full.
    /// Their carried rubbish is gone once nothing is left of it.
    void free_hand(entt::registry* r, entt::entity guest, Carried* carried, NodeId at);

    /// A guest puts the empty in their hand, then those in their pockets, into `bin`, as many as it has room for.
    /// Their carried rubbish is gone once nothing is left of it.
    void bin_empties(entt::registry* r, entt::entity guest, Carried* carried, entt::entity bin);

    /// A guest is sick on the path tile `at`, and feels better for it. Returns the mess.
    entt::entity be_sick(entt::registry* r, entt::entity guest, NodeId at);

    /// A guest's age group; adults' for one without a Visitor.
    [[nodiscard]] AgeGroup age_of(const entt::registry* r, entt::entity guest);

    /// A guest's taste in rides; any ride for one without a Taste.
    [[nodiscard]] Taste taste_of(const entt::registry* r, entt::entity guest);

    /// The time of day the guests feel, from the Daylight in the registry's context.
    [[nodiscard]] f32 time_of_day(const entt::registry* r);

    /// The weather the guests feel, from the registry's context.
    [[nodiscard]] Weather weather_in(const entt::registry* r);

    /// How far right of a line's middle a guest stands: to the other side from `ahead`, the one before them,
    /// so a line of people fills its width two abreast.
    [[nodiscard]] f32 side_after(random::RandomState* dice, f32 ahead);

    /// One tick of the guests: needs and moods, walking, followers keeping to their leader, spacing out on the
    /// paths and in queues, and arriving where they headed. Times each phase on `phase`.
    void step_guests(SimWorld* world, std::optional<Workers&> workers, Weather weather, bool night, std::optional<profiling::Scope>* phase);

    /// One tick at the park's gates, in `weather`: guests outside with nowhere to go walk to the gate to come in,
    /// or off to the nearest spawn point; new parties come, families by day and mostly teens after dark, at a
    /// spawn point to walk to the gate, or at the gate itself. Run as part of the "Tidy" phase.
    void step_gates(SimWorld* world, Weather weather);

    /// The gait a guest of `age`, feeling as `mood` and `needs` have them, goes on in from a tile: worn out,
    /// sick or bursting they show it, and otherwise now and then they run, children most and the fresher the
    /// likelier. Drawn with `dice`.
    [[nodiscard]] Gait pick_gait(AgeGroup age, const Mood* mood, Needs needs, random::RandomState* dice);

    /// The ground covered in a second by a guest whose own walk is `walk`, with `energy` left, in `gait`.
    [[nodiscard]] units::Pace gait_pace(units::Pace walk, units::Share energy, Gait gait);

    /// Guests a second coming in at a gate in `weather`: fewer in rain, storms and the cold, more on sunny days.
    [[nodiscard]] f64 arrivals_per_second(Weather weather);

    /// Guests the park has room for, with some to spare: what its open rides that are not broken down make
    /// room for (or a share for each seat, where a ride's data does not say), and a share for each square of
    /// pool water, and the room of rides not simulated (RoomElsewhere).
    [[nodiscard]] u32 ideal_guests(const SimWorld* world);

    /// The entrance fee guests think fair: what the open rides are worth to them over what they
    /// charge.
    [[nodiscard]] units::Money fair_entrance_fee(const SimWorld* world);

    /// How many guests come in against a plain park, from the park's rating, how crowded it is (`guests`
    /// against `ideal`) and its entrance fee against `fair_fee`.
    [[nodiscard]] f64 drawn(const Draw* draw, u32 guests, u32 ideal, units::Money fair_fee);

    /// Gives guest `guest` what it needs to walk, standing on path node `at` with nothing to do. Its dice are
    /// seeded from the world's seed and its id, so the same park always plays out the same way.
    void start_walking(SimWorld* world, entt::entity guest, NodeId at);

    /// Brings a whole party in on path node `at`, of a kind the park's mix picks, as the gate does: a lone guest
    /// or a party, each walking with nothing to do yet; while one of the player's DesignedParties is away, that one
    /// instead, with their names, marked Designed. Returns its members, the leader first.
    std::vector<entt::entity> admit_party(SimWorld* world, random::RandomState* dice, NodeId at);

    /// One guest of a party coming in.
    struct Newcomer
    {
        AgeGroup age { };
        bool is_female { };
    };

    /// Brings in `who` on path node `at` as one party, the first its leader, with tastes from `band`. Returns its
    /// members.
    std::vector<entt::entity> admit_guests(SimWorld* world, random::RandomState* dice, NodeId at, std::span<const Newcomer> who, const tuning::TasteBand* band);

} // namespace rct3::simulation
