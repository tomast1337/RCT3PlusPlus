// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pieces the simulation's entities are made of. Plain values with no behaviour, so systems can read and
// write them in parallel and the park file can store them field by field.
//
// A guest is an entity with a Visitor, a Pose, Needs, a Mood and a Wallet (simulation/guests.hpp); one the
// simulation moves also has an Errand, a Stride and Dice. Guests who go round together are Members of a Party, an entity of its own
// (simulation/parties.hpp).
// An attraction is an entity with an Attraction and either a Shop (simulation/stalls.hpp) or a
// CycleRide: a ride that loads its riders, runs for a while and lets them off, flat ride or coaster.
//
// Levels are fractions: needs run from 0 (satisfied) to 1 (desperate); mood values from 0 to 1. Times are
// simulation ticks (see simulation/systems.hpp).
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "physics/body.hpp"
#include "random/generator.hpp"
#include "simulation/entt.hpp"
#include "simulation/park/ledger_line.hpp"
#include "simulation/path_network.hpp"
#include "units/units.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace rct3::simulation
{

    /// Where an entity stands in the world.
    struct Pose
    {
        glm::vec3 position { 0.0f };
        units::Radians heading { }; ///< Round the vertical, 0 along +Z
        glm::vec3 was { 0.0f };     ///< Position when the last step began, to draw the entity between steps
        units::Radians was_heading { };
        units::Distance walked { }; ///< Ground covered up to `was`, across, for the feet to keep step with
    };

    /// The time of day the guests feel, in the registry's context; midday when none is there.
    struct Daylight
    {
        units::Share time { 0.5f }; ///< Of the day, from midnight
    };

    /// Where guests come into the park and leave it; none come in while the park is closed.
    struct ParkGate
    {
        NodeId node { };
        bool closed = false;
    };

    /// The path tiles under the park's entrances, in the registry's context: staff never step onto them, so they
    /// never walk out of the park.
    struct EntrancePaths
    {
        std::vector<NodeId> nodes;
    };

    /// A guest who has gone home. Kept a while, without what made them move, for whoever still shows them.
    struct Left
    {
        units::Seconds since { };
    };

    /// The weather the guests feel, in the registry's context; fair and mild when none is there.
    struct Weather
    {
        bool rain = false;
        bool storm = false;
        bool sunny = false; ///< Sun out, beating down on those not in the shade
        units::Degrees temperature { 20 };
    };

    // ----- guests on the move -----

    /// What a guest is doing.
    enum class ErrandKind : u8
    {
        Wandering, ///< Walking the paths with nowhere in mind
        Heading,   ///< Walking to `target`
        Queueing,  ///< In the queue of the ride `target`
        Riding,    ///< On the ride `target`
        Following, ///< Walking beside their party's leader, who chooses where to go
        Waiting,   ///< For the rest of their party, on a tile near where those still busy are
        Buying,    ///< At the stall `target`, served for `rest` ticks while the rest of their party waits
        Swimming,  ///< At the pool whose changing room is `target`, changing or in the pool (see Swimmer)
    };

    struct Errand
    {
        ErrandKind kind = ErrandKind::Wandering;
        entt::entity target = entt::null; ///< The attraction, when heading for one, queueing or riding
        u32 rest = 0;                     ///< Ticks until the guest next considers what to do
        units::Seconds queued { };        ///< In the queue so far, while queueing
        /// Of a ride with more than one station, the one queued at or boarded at (0 the first, k its k-th stop),
        /// and the one to get off at
        u8 station = 0;
        u8 off = 0;
        units::Seconds turn { }; ///< At a counter, how long their turn there lasts all told
    };

    /// What a guest thinks, numbered as saved parks number their guests' thoughts, so the game's language
    /// files hold the words for each.
    enum class ThoughtKind : i32
    {
        Lost = 1, ///< Cut off from their party
        Tired = 2,
        Litter = 3,
        ReallyTidy = 6,   ///< No litter or damage round them
        GreatScenery = 8, ///< Plenty of scenery round them
        JumpingFountainsGood = 189,
        NiceMusic = 29,     ///< About the loudspeaker they heard
        PhotoSpotGood = 85, ///< At a view with plenty of scenery round it
        Photographer = 88,  ///< Took a photo of the player's guest at a view
        Photographee = 89,  ///< The player's guest, photographed at one
        Watched = 127,      ///< Sure someone is watching them, set on edge by a cheat
        Bothered = 129,     ///< Fed up with being stared at by the player, set staring by a cheat
        Hungry = 4,
        Thirsty = 5,
        Toilet = 12,
        TooTame = 33,
        RainKeepsMeOff = 32,
        Vandalism = 14,
        Vomit = 15,
        NotHungry = 10,        ///< Along at a food stall without wanting anything
        NotThirsty = 11,       ///< Along at a drink stall without wanting anything
        AlreadyGot = 22,       ///< Along at an umbrella stall with one already
        HaventFinished = 23,   ///< At a stall while still eating or drinking
        GoodValue = 26,        ///< Bought something well under what it is worth to them
        StingyToppings = 59,   ///< Bought something that came without any of the extras it takes
        MassesOfToppings = 60, ///< Bought something that came with every extra it takes
        NotPaying = 27,        ///< Put off by a price over what it is worth to them
        NotPayingToilet = 44,  ///< Put off a toilet by a price over what their need makes it worth
        Sick = 20,
        VerySick = 21,
        Broke = 24,
        CantAfford = 25,
        QueueingForAges = 31,
        TooIntense = 34,
        Enjoyed = 42,
        GoHome = 19,
        Raining = 93,
        Thunder = 94,
        Cold = 95,
        Hot = 96,
        GaveUpQueue = 131,
        QueueTooLong = 201, ///< Put off a ride by its queue, before joining
        Barred = 63,        ///< A child turned away from a ride not for children
        AttackedBySeagull = 40,
        RideNotSafe = 45,
        MoreRides = 105, ///< Wishing the park had more rides
        Soaked = 191,
        Disaster = 62,  ///< Saw a ride crash
        RideEvent = 80, ///< On board when the train set off scenery beside the track
        SharkEvent = 81,
        TruckEvent = 82,
        PickedUpHappy = 71,
        PickedUpNeutral = 72,
        PickedUpSad = 73,
        BeenInjured = 163,     ///< Thrown from a crashed ride, or knocked over by its blast
        PoolGood = 179,        ///< Out of a pool kept clean
        PoolBad = 180,         ///< Out of a dirty one
        PoolOvercleaned = 181, ///< Out of one cleaned with too harsh a fluid
        NoPools = 182,         ///< Wanting a swim in a park with no pool open
        TooColdForPools = 198,
        TooBusy = 173, ///< At a stall or toilet with every place taken
        // A worker's (see staff_thought)
        StaffBored = 47,
        StaffTooBusy = 48,
        StaffTired = 49,
        StaffWantToQuit = 50,
        StaffMiserable = 51,
        StaffUnderpaid = 52,
        GreatFireworks = 36,    ///< After watching a firework display
        LasersGood = 185,       ///< After watching a display mostly of lasers
        WaterShowGood = 187,    ///< After watching a fountain show
        GreatEntertainer = 38,  ///< After watching a good show
        BoringEntertainer = 39, ///< After watching a poor one
        StaffHappy = 56,
        StaffMotivated = 57,
        AnimalKilled = 250,         ///< Saw a predator kill an animal
        SeeAnimal = 212,            ///< Enjoyed watching the animals at a viewing gallery
        AnimalIsBoring = 220,       ///< Watched animals with little to see
        AnimalLooksHealthy = 222,   ///< Watched animals in fine health
        AnimalLooksUnhealthy = 202, ///< Watched animals in poor health
        AnimalLooksHungry = 213,    ///< Saw an animal going hungry
        AnimalEating = 215,         ///< Saw an animal eat
        AnimalCuddly = 216,         ///< Saw a young animal
        AnimalCute = 217,           ///< Likewise
        AnimalUgly = 218,           ///< Did not care for the look of a grown animal
        AnimalFunny = 219,          ///< Found an animal funny to watch
        AnimalHavingFun = 224,      ///< Saw an animal at play
        AnimalDirty = 225,          ///< Saw an animal in a dirty enclosure
        AnimalClean = 226,          ///< Saw an animal in a clean enclosure
        AnimalPreference = 227,     ///< Liked an animal's kind
        AnimalLooksLike = 228,      ///< Saw an animal that looks like someone in their party
        AnimalAntiSocial = 248,     ///< Saw an animal annoyed by a crowd of others
        AnimalLonely = 249,         ///< Saw an animal short of company of its kind
        AnimalPregnant = 254,       ///< Saw an animal expecting young
        PandaPregnant = 255,        ///< Saw a panda expecting young
        BoringFireworks = 37,       ///< After a firework display cut short
        LasersBad = 186,            ///< After a display mostly of lasers cut short
        WaterShowBad = 188,         ///< After a fountain show cut short
        // rct3++'s own, numbered on past the game's, with texts of rct3++'s (ui/thought_text.hpp)
        WaitingForFriends = 256, ///< Waiting by a ride for the rest of their party
        RodeTogether = 257,      ///< Rode in one load with others of their party
    };

    struct Thought
    {
        ThoughtKind kind = ThoughtKind::Tired;
        entt::entity about = entt::null; ///< The attraction thought about, if any
        units::Seconds time { };         ///< Into the run
        u32 variant = 0;                 ///< Picks which of the ways to say it
    };

    /// A guest's recent thoughts, newest first.
    struct Thoughts
    {
        std::vector<Thought> recent;
        u32 had = 0; ///< Thoughts had so far, for the park to tell new ones apart
    };

    /// How a guest goes on foot: how fast, and how they look going.
    enum class Gait : u8
    {
        Walk,
        Run,      ///< Full of beans, or catching up with their party
        Weary,    ///< Worn out, dragging their feet
        Queasy,   ///< Feeling sick
        Bursting, ///< Needing the toilet badly
    };

    /// Where a guest is on the paths: on the way from node `from` to node `to`, `progress` of the way along.
    struct Stride
    {
        NodeId from { };
        NodeId to { };
        units::Share progress { };
        bool fresh = false;         ///< Came to `from` this tick
        units::Pace speed { 1.3f }; ///< Their own walk, before their gait's pace (gait_pace)
        Gait gait = Gait::Walk;
        /// How far off the tiles' middles, along x and z, the guest walks at `from` and at `to`, so people
        /// spread over the path instead of keeping to one line.
        glm::vec2 lane_from { 0.0f }, lane_to { 0.0f };
        units::Tiles along { };        ///< While queueing, from the front of the line
        units::Distance side { };      ///< While queueing, right of the line's middle
        std::vector<NodeId> route { }; ///< Nodes still to reach after `to`, when heading somewhere
    };

    /// The guest's own random numbers, so each guest's choices do not depend on the order guests are handled in.
    struct Dice
    {
        random::RandomState state;
    };

    // ----- attractions -----

    enum class AttractionKind : u8
    {
        Shop,
        Ride,
        Pool,    ///< A changing room of a pool, where guests pay to swim
        Gallery, ///< A viewing gallery, where guests pay to watch an enclosure's animals (galleries.hpp)
    };

    struct Attraction
    {
        AttractionKind kind = AttractionKind::Shop;
        std::string name;
        std::optional<NodeId> entrance { }; ///< The path node guests go to for it
        units::Money price { };
        bool open = true;
        bool testing = false;    ///< A ride run empty to try it out, guests kept off
        bool off_theme = false;  ///< Unlike the scenery round it, as the park last judged
        units::Money income { }; ///< Taken so far
        u32 customers = 0;
        u64 saved = 0;                 ///< The saved park's own id of it; 0 when not from a save
        units::Money running_cost { }; ///< Charged each week it is open; none for stalls and pools
    };

    /// How fast an attraction takes money and customers, an hour, for its window: a running mean at first, then
    /// smoothed over kTakingsSmoothing so it follows changes (park::step_charges).
    struct TakingsRate
    {
        f32 income = 0;    ///< Hundredths an hour
        f32 customers = 0; ///< An hour
        units::Seconds measured { };
        units::Money income_seen { }; ///< Attraction::income when last measured
        u32 customers_seen = 0;
    };

    /// A guest riding from one station of a ride to another on the way somewhere: what they were doing, and the
    /// rest of their way from the exit they get off at. Also a party's leader stopped on the way home for one of
    /// theirs, `ride` then being whoever or whatever keeps them, with no `route`.
    struct Crossing
    {
        entt::entity ride = entt::null;
        Errand errand { };
        std::vector<NodeId> route { };
    };

    // ----- litter, path items and staff -----

    /// A piece of litter lying on a path tile until a handyman sweeps it up.
    struct Litter
    {
        NodeId node { };
        /// What it looks like, numbered as saved parks number it (0..5).
        /// shortcut: which saved number is a cup or a wrapper is not known, so ours are 0 for food and 1 for
        /// drink; upgrade when litter is drawn.
        u8 kind = 0;
        units::Seconds age { }; ///< It has lain
        bool vomit = false;     ///< Left by a sick guest
    };

    enum class PathItemKind : u8
    {
        Bin,
        Bench,
        Sign,
        Sight,        ///< Something to look at: an effect or an animatronic
        PhotoSpot,    ///< A view to stop at, where a player's guest has their photo taken
        Fountain,     ///< Jumping fountains, which guests passing turn to look at
        WaterCannon,  ///< A cannon a guest may stop to fire at those passing
        Speaker,      ///< A loudspeaker whose music guests passing hear
        PassportPost, ///< A stamp machine
    };

    /// Whether a vandal breaks a path item of `kind`: what guests sit on, bin into or read, not the features.
    [[nodiscard]] constexpr bool breakable(PathItemKind kind) noexcept
    {
        return kind == PathItemKind::Bin || kind == PathItemKind::Bench || kind == PathItemKind::Sign;
    }

    /// Something standing on a path tile that guests use and vandals break.
    struct PathItem
    {
        NodeId node { };
        PathItemKind kind = PathItemKind::Bin;
        bool broken = false; ///< Of no use until a handyman mends it, or the player replaces it
        u64 object = 0;      ///< The placed object it stands as, 0 for none
        u8 seats = 2;        ///< On a bench, how many sit on it at once: its model's seats, two on the game's own
        f32 heading = 0;     ///< Where its model's +X points, round the vertical, 0 along +Z as Pose's: a water cannon's barrel at rest
    };

    /// On a passport post: the colour of the stamp it prints, as saved parks keep it, taken as 0xAARRGGBB. A post
    /// without one prints in one of tuning's stamp inks, picked by its object.
    struct StampColour
    {
        i32 value = 0;
    };

    /// The stamps in a guest's passport, one from each passport post they have been to, and whether the park has
    /// given them its gift for them.
    struct Passport
    {
        struct Stamp
        {
            u64 post = 0;     ///< The placed object that is the post, as PathItem::object
            i32 colour = 0;   ///< As StampColour
            glm::vec2 at { }; ///< Where on the page it sits, 0..1 each way
        };
        std::vector<Stamp> stamps;
        bool gift = false;
    };

    /// In the registry's context: what the park gives a guest whose passport has enough stamps. None of it is
    /// given when there is no such context.
    struct PassportRules
    {
        u32 stamps_for_gift = 0;
        std::string gift { };       ///< The item given, as rct3::park::CarriedKind::symbol; empty for none
        units::Money gift_cost { }; ///< To the park, for each one given
        /// The park's cash, kept up by whoever shows the park, so a gift it cannot pay for is not given; none
        /// when money never runs out.
        std::optional<units::Money> park_cash { };
    };

    /// In the registry's context: how much scenery stands round each path tile, by NodeId, as weighed by
    /// scenery_weight. Tiles laid since count as bare.
    struct SceneryNear
    {
        std::vector<f32> by_node;
    };

    /// A flower bed beside a path. It dries out, and a handyman waters it once dry.
    struct FlowerBed
    {
        NodeId node { };                    ///< The path it is watered from
        u64 object = 0;                     ///< The placed object it stands as
        f32 capacity = 0;                   ///< Water it holds when full, as its scenery data gives it
        f32 water = 0;                      ///< In the same measure as `capacity`
        entt::entity handyman = entt::null; ///< The one on the way to water it
    };

    /// A guest stopped on the path a while: sitting on a bench, or watching a sight.
    struct Linger
    {
        PathItemKind at = PathItemKind::Bench;
        units::Seconds left { };          ///< Watching: till they walk on. Sitting: till they may get up, then getting up
        entt::entity bench = entt::null;  ///< The bench they sit on, the water cannon they fire, or the view they take in
        u8 seat = 0;                      ///< Which of its seats, counting as its model numbers them
        units::Seconds sat { };           ///< Since they sat down, or firing a water cannon, since they turned it on whom they spray
        bool rising = false;              ///< Getting up, for what `left` holds
        entt::entity target = entt::null; ///< Firing a water cannon: who they spray, none while they aim about
        bool camera = false;              ///< At a view, taking the photo of the rest of their party
    };

    /// How a guest shows what they feel, standing a moment where they are.
    enum class GestureKind : u8
    {
        Cheer,       ///< Jumping for joy off a ride they loved
        Laugh,       ///< Off a ride they loved
        Nod,         ///< Off a ride they liked well enough
        Grumble,     ///< Shaking their head at a ride too tame for them
        Dizzy,       ///< Reeling off a ride too wild for them
        Retch,       ///< Being sick
        Down,        ///< Knocked over, lying on the ground till they get up
        HandOver,    ///< Putting their rubbish in a bin, or an autograph between a VIP and a fan
        Clap,        ///< At the end of a good show
        LookWatch,   ///< Looking at their watch after a poor show
        Disapproval, ///< Arms folded at a poor show
        Cry,         ///< A child crying after a poor show
        Horror,      ///< A child taking fright at a poor show
        LookMap,     ///< Looking at their park map, having picked a ride to go to
        LookRound,   ///< Turning to look behind them, set on edge by a cheat
        Photo,       ///< Taking a photo where they stand
        Stare,       ///< Standing still, staring at the player, set by a cheat
        Startled,    ///< Doubled over, a gull having just flown at their head
    };

    struct Gesture
    {
        GestureKind kind = GestureKind::Nod;
        units::Seconds left { };
        entt::entity at = entt::null; ///< What it is made at, if anything: the bin their rubbish goes in
    };

    /// A guest stopped to watch someone, the star: an entertainer's show, or a VIP they want an autograph from.
    /// They step across the path to a place on a ring round the star, at `angle` round it, and face them.
    struct Watching
    {
        entt::entity star = entt::null;
        units::Radians angle { };
        bool autograph = false; ///< Waiting for the star, a VIP, to sign for them
        bool chasing = false;   ///< A fan walking after the VIP over the paths, too far off to be signed yet
        units::Seconds waited { };
    };

    /// A person the player has picked up, hanging under the cursor: out of the simulation's walking and
    /// queueing till let go, their party waiting for them. Where they hang is the player's to move (Pose).
    struct Held
    {
        units::Distance height { }; ///< Over the ground under them
        bool happy = false;         ///< Enjoying it, or cross
        bool swimwear = false;      ///< Taken out of a pool in their swimwear, kept on till they land
    };

    /// A person let go of, thrown by a crash or sliding down ground grown too steep: falling to `ground`, then
    /// walking straight to `node` to go on from there. One thrown flies on across the ground as they fall, and
    /// lands knocked over; one sliding keeps to the ground, and falls over once they stop.
    struct Dropped
    {
        f32 ground = 0;          ///< World height they land at; under them as they fly, for one thrown
        units::Pace fall { };    ///< Downwards, now; below 0 while thrown upwards
        glm::vec2 drift { };     ///< World units a second across the ground, x and z
        bool thrown = false;     ///< Lands knocked over, and lies there a while before walking on
        bool sliding = false;    ///< Down the slope, along the ground
        units::Seconds slid { }; ///< Since they began sliding
        std::optional<NodeId> node { };
        bool swimwear = false;           ///< Taken out of a pool in their swimwear, kept on till they land
        entt::entity pool = entt::null;  ///< The changing room of the pool complex they fall into, to swim there
        entt::entity slide = entt::null; ///< The pool slide they came off the end of, splashing down
        units::Seconds fleeing { };      ///< Left of running from a dangerous animal, once out of its reach
        glm::vec2 fled { };              ///< Where that animal stood, x and z
        /// Thrown with tumbling crashes on: their body as it tumbles, till it comes to rest and they lie there.
        std::optional<physics::Body> tumble { };
        units::Seconds tumbled { }; ///< Since they were thrown so
    };

    /// What a bin holds, in pieces of rubbish.
    struct Bin
    {
        f32 capacity = 0;
        f32 contents = 0;
    };

    enum class StaffRole : u8
    {
        Handyman, ///< Sweeps, empties bins and mends what is broken
        Mechanic, ///< Mends what is broken
        Guard,    ///< Keeps vandals off the paths near them
        Other,    ///< A lifeguard: sits in their chair by a pool, off the paths
        Vendor,   ///< Sells at a stall or a ride's entrance, standing at their post off the paths
        Keeper,   ///< Looks after an animal enclosure, inside it off the paths
        /// Goes round the attractions in turn: rides them and stands at stalls, as a guest would but free, and
        /// tells the player what is wrong with them (see Rounds)
        Inspector,
        Entertainer, ///< Puts on shows for the guests near them (see Show)
    };

    /// A handyman's tasks among the task flags, numbered as saved parks number them.
    inline constexpr i32 kSweepTask = 1 << 0;
    inline constexpr i32 kWaterGardensTask = 1 << 1;
    inline constexpr i32 kEmptyBinsTask = 1 << 2;
    /// Our own task, kept the other way round: set, a handyman leaves broken path items alone. Parks the game
    /// saved never set it, so their handymen mend.
    inline constexpr i32 kLeaveBrokenTask = 1 << 3;
    /// A mechanic's tasks among the task flags, numbered as saved parks number them.
    inline constexpr i32 kInspectRidesTask = 1 << 0;
    inline constexpr i32 kFixRidesTask = 1 << 1;
    /// A keeper's tasks among the task flags, numbered as saved parks number them.
    inline constexpr i32 kClearDungTask = 1 << 0;
    inline constexpr i32 kFillTroughsTask = 1 << 1;
    /// What a handyman does when the park says nothing: every task of the game's.
    inline constexpr i32 kEveryTask = 0b111;
    /// An inspector's tasks among the task flags, numbered as saved parks number them, taken in this order.
    inline constexpr i32 kFlatRidesTask = 1 << 0;
    inline constexpr i32 kTrackedRidesTask = 1 << 1;
    inline constexpr i32 kRefreshmentsTask = 1 << 2; ///< Food and drink stalls, and how hungry, thirsty, tired and bursting the guests are
    inline constexpr i32 kSouvenirsTask = 1 << 3;
    inline constexpr i32 kVistasTask = 1 << 4; ///< Rides and stalls that do not fit the scenery round them
    inline constexpr i32 kStaffTask = 1 << 5;  ///< Watching a worker at work
    inline constexpr i32 kPoolsTask = 1 << 6;
    /// Viewing galleries, looked in through to judge the enclosures and their animals
    inline constexpr i32 kGalleriesTask = 1 << 7;

    /// What a worker's `busy` time goes on.
    enum class StaffJob : u8
    {
        None,     ///< Nothing, or an entertainer standing for a show
        Sweep,    ///< Litter or sick on the path
        EmptyBin, ///< A bin on the path
        Mend,     ///< A broken path item
        Water,    ///< A flower bed
        Fix,      ///< A broken-down ride (Staff::ride)
        Inspect,  ///< A ride (Staff::ride)
        Watch,    ///< A guard stopped on their rounds, keeping an eye on the paths
        Rest,     ///< A lazy worker's rest
    };

    struct Staff
    {
        StaffRole role = StaffRole::Other;
        i32 tasks = kEveryTask;         ///< Task flags, as save::model::Staff keeps them
        units::Seconds busy { };        ///< Left at the job in hand
        entt::entity ride = entt::null; ///< The ride a mechanic is going to, or working on, to repair or inspect
        units::Money wage { };          ///< A month
        i32 wage_level = 1;             ///< 0 to 2, what `wage` follows (staff/care.hpp); 1 as hired
        i32 training = 3;               ///< 0 untrained to 3; a hire's is set by hired_training (staff/care.hpp)
        i32 warnings = 0;
        units::Share happiness { 1 };
        units::Share laziness { };     ///< How much longer each job takes, and how often they stop to rest
        units::Share load { };         ///< Of the recent past, spent at work
        StaffJob job = StaffJob::None; ///< What `busy` is spent on
        units::Seconds job_length { }; ///< `busy` as the job began
        u32 mended = 0;                ///< Broken path items mended since the run began
        units::Seconds think { };      ///< To their next thought
        u32 miserable = 0;             ///< Thoughts in a row had while miserable
        // Work done since they were hired, as their window counts it.
        i32 swept = 0;
        i32 emptied = 0;
        i32 watered = 0;
        i32 fixed = 0;
        i32 inspected = 0;
        i32 cleared = 0; ///< Dung, by a keeper
        i32 filled = 0;  ///< Troughs, by a keeper
    };

    /// How a ride has broken down, numbered as saved parks number breakdowns.
    enum class Breakdown : i32
    {
        None = 0,
        EmergencyStop = 1,        ///< A coaster's trains halt where they are
        RestraintsFailToOpen = 2, ///< Riders cannot get off
        RestraintsFailToClose = 3,
        DoorsFailToOpen = 4, ///< Riders cannot get off
        DoorsFailToClose = 5,
        TrainStuckLeavingStation = 6,
        StationBrakesFail = 7,
        ControlFailure = 8,
    };

    /// The intervals the maintenance page lists, in its order, in seconds: every 10, 20, 30 and 45 minutes, every
    /// hour, every two hours, never.
    inline constexpr std::array<std::optional<units::Seconds>, 7> kInspectionSeconds {
        units::Seconds { 600 }, units::Seconds { 1200 }, units::Seconds { 1800 }, units::Seconds { 2700 }, units::Seconds { 3600 }, units::Seconds { 7200 }, std::nullopt,
    };
    /// The interval a new changing room is inspected at, of those: every 30 minutes, as the game's window shows.
    inline constexpr usize kRoomInspection = 2;

    /// A ride's wear. Each run wears it a little, and the less reliable it is the likelier a run ends in a
    /// breakdown, which closes it until a mechanic repairs it. Inspections win some reliability back. Stalls and
    /// cash machines wear with time instead (`break_in`), and are never inspected.
    struct Upkeep
    {
        units::Share reliability { 1 };
        bool broken = false;
        /// None when never inspected and no time has passed since it was built, as the game's parks keep a new one;
        /// the clock runs from its first tick on, inspected or not.
        std::optional<units::Seconds> since_inspection { };
        std::optional<units::Seconds> inspect_every { units::Seconds { 600 } }; ///< None never
        entt::entity mechanic = entt::null;                                     ///< Sent to it, or at work on it
        bool called = false;                                                    ///< The player asked for a mechanic, who inspects it as if due
        u32 breakdowns = 0;                                                     ///< Since the run began
        Breakdown kind = Breakdown::None;                                       ///< The breakdown going on
        Breakdown last = Breakdown::None;                                       ///< The latest one, going on or fixed
        /// Downtime: each window is sampled a set number of times, and counts the samples the ride was down
        /// in. Newest first; the oldest drops off as a new window starts.
        std::array<u8, 8> downtime { };
        u8 samples = 0;                  ///< Taken in the newest window
        units::Seconds sample_clock { }; ///< Since the last sample
        /// A stall's or cash machine's wear: what is left before it breaks down, counted down faster the fewer
        /// guards the park has for its guests. Zero for one to be rolled afresh; none for rides and pools.
        std::optional<units::Seconds> break_in { };

        /// Share of the samples in all windows taken while down, 0..1.
        [[nodiscard]] f32 downtime_share() const;
    };

    /// What the park has been charged as each week ends, kept in the registry's context: interest on its loan and
    /// open rides' and facilities' running costs. Whoever shows the park keeps the loan and its yearly rate up to date.
    struct Charges
    {
        units::Money loan { };
        f32 rate = 0; ///< Yearly, in percent
        units::Money interest { };
        units::Money running { };
        units::Seconds week { }; ///< Into the week, charged as it ends
    };

    /// What the park has paid its staff, kept in the registry's context.
    struct Payroll
    {
        units::Money paid { };
        units::Seconds week { }; ///< Into the week, paid as it ends
    };

    /// What the park has paid for supplies, such as pools' cleaning fluid and stalls' stock, by the ledger line it
    /// goes on (an index of park::LedgerLine), kept in the registry's context.
    struct Supplies
    {
        std::array<units::Money, park::kLedgerLines> paid { };
    };

    /// What guests bought at stalls since the park last counted it, kept in the registry's context while it is
    /// there: the stall, and the place of the ware on its shop's menu (the menu's size for a stall without one).
    struct Sales
    {
        struct Sale
        {
            entt::entity stall = entt::null;
            usize ware = 0;
        };
        std::vector<Sale> sold { };
    };

    /// What guests have paid the park for rides, shops and entry, by the ledger line it goes on (an index of
    /// park::LedgerLine), kept in the registry's context.
    struct Receipts
    {
        std::array<units::Money, park::kLedgerLines> paid { };
    };

    /// A photo taken of a player's guest, with their party, at a photo spot.
    struct Photo
    {
        entt::entity guest = entt::null; ///< The player's guest
        NodeId at { };                   ///< The spot's path tile
    };

    /// In the registry's context: photos taken since whoever shows the park last took them away to save.
    struct Photos
    {
        std::vector<Photo> taken;
    };

    /// What an inspector found wrong.
    enum class Finding : u8
    {
        TooDear,    ///< Something at a stall costs more than guests pay for it
        TooCheap,   ///< Something at a stall sells for far less than it is worth
        LongQueue,  ///< They queued for ages at a ride
        NoPath,     ///< The attraction's entrance is on no path
        NoMechanic, ///< A broken ride with no mechanic near
        OffTheme,   ///< A ride or stall unlike the scenery round it
        Lazy,       ///< A worker they watched (the finding's entity)
        Unhappy,    ///< Likewise
        DirtyPool,  ///< At the changing room of a pool they swam in
        FilthyPool,
        Hungry, ///< Many of the guests; with no entity, as are the next three
        Thirsty,
        Tired,
        Bursting,             ///< Needing the toilet
        NoMechanicCanReach,   ///< A broken attraction no free mechanic has a way to
        BadZones,             ///< A broken attraction outside every mechanic's patrol, all of them having one
        Breakdowns,           ///< Many of the attractions broken down at once; with no entity
        NoPathToStaff,        ///< A worker they found no way to
        NoKeeperCanReach,     ///< An animal house wanting its troughs filled that no keeper of its enclosure is set to fill
        KeeperBadZones,       ///< One that every such keeper has a patrol leaving out
        TroughsEmpty,         ///< A hungry animal (the finding's entity) finding its house's food trough empty, time and again
        TooMuchDung,          ///< An animal house whose enclosure has more dung than its animals put up with
        DangerousFlume,       ///< A pool slide that threw a rider onto hard ground, not into water; it is shut
        DangerousDivingBoard, ///< A diving board a swimmer dived off onto hard ground, not into water
        // Not the inspector's: a worker's own news (staff/care.hpp), with the worker
        WantsToQuit,
        Quit, ///< The park lets them go once told
        // The inspector's again, about an animal (animal_care.hpp)
        AnimalNeedsHouse,     ///< Hungry with no house of its kind in its enclosure
        HouseFull,            ///< Finding every trough of its house taken, time and again
        CannotReachHouse,     ///< Finding no way up to its house, time and again
        AnimalLonely,         ///< Wanting more of its kind about it
        AnimalAntiSocial,     ///< Annoyed by a crowd of other animals
        EnclosureTooSmall,    ///< Its enclosure has less room than one of its species wants; told once an enclosure
        EnclosureOvercrowded, ///< Its enclosure has less room than all its animals want; likewise
        KeeperCantReachHut,   ///< About a keeper who found no way to their house's hut to swap tools
    };

    /// The inspectors' findings and the workers' own news, oldest first, in the registry's context, for the park
    /// to tell the player.
    struct Findings
    {
        struct Found
        {
            Finding finding { };
            entt::entity about = entt::null; ///< The attraction or worker
            friend bool operator==(const Found&, const Found&) = default;
        };
        std::vector<Found> found { };
    };

    /// Riders thrown off a pool slide and swimmers dived off a diving board who came down on hard ground, not in
    /// water, in the registry's context; the park takes them each step as dangerous happenings for the awards.
    struct PoolDangers
    {
        u32 landings = 0;
    };

    /// The park's run of vandalism, kept in the registry's context.
    struct Vandalism
    {
        u32 broken = 0;                                  ///< Things broken since the run began
        f32 recent = 0;                                  ///< Things broken lately, each fading away over a game hour or so
        std::optional<units::Seconds> since_warning { }; ///< Since the player was last told; none before the first time
        u32 warnings = 0;                                ///< Times the player has been told, for the park to post as messages
    };

} // namespace rct3::simulation
