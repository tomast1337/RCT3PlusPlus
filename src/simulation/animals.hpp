// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Animal enclosures at work. Each animal house stands in an enclosure with its troughs and a keeper's hut; the
// keeper hired with it looks after that enclosure, walking about inside it off the paths.
//
// An animal bought into an enclosure comes in a crate, which opens after a while. Out of it, the animal grows
// hungry, thirsty and tired, lonely without others of its kind in the enclosure, and now and then leaves dung.
// It eats and drinks at the troughs of a house in its enclosure, sleeps beside them, and otherwise strolls
// about. It walks round trees, rocks and whatever else keeps it off on its way, goes in and out of a house by the
// door the house's model marks, and steps aside from another animal standing where it stands. Empty troughs, a long
// thirst or hunger, and dung piling up wear its health down; it mends otherwise.
// The keepers of an enclosure fill its houses' troughs again after a while, or sooner once they run low, and clear
// its dung, each as their tasks allow; one with a patrol fills only the houses it takes in. Each keeper's window
// counts the troughs they filled and the dung they cleared. The park's inspector, if it has one, tells the player
// of a house nobody can fill, of an animal that keeps finding its food trough empty, and of an enclosure deep in
// dung.
//
// An animal standing where there is no enclosure has escaped: one let out of its crate there, or one whose
// enclosure was taken from under it. The park posts a message as it gets out. It roams about, and a keeper
// goes after it, shuts it in a crate where it stands and takes it back to their own enclosure, where the crate
// opens again. Guests keep to the paths, where a loose animal does not scare them off; those on open ground run from a
// dangerous one near them, as do those standing in an enclosure from its own dangerous animals.
//
// The player may lift an animal into its crate, carry it and set the crate down elsewhere: in any enclosure, which
// it then lives in once out, or outside every one, where it escapes.
//
// A meat-eater hunts the species its species' data names as its prey. Grown, hungry or not, it runs after the nearest
// of them in reach in its enclosure, which runs from it, and kills it once caught, which feeds it. The park posts a
// message, guests near enough to see it are upset, the dead animal's adoptions end with it, and its body lies where it
// fell, sinking slowly away.
//
// Now and then an adult male, content enough, looks for a mate: an adult female of his kind in his enclosure, as
// content, not carrying young and rested since her last birth. With room left in the enclosure for the young they
// mate, and she carries a litter about the species' average size for the months its data says. When she is due
// she sets off for a house in her enclosure, which the park announces, and her young are born there one at a time,
// each a son or a daughter at even odds; one who keeps finding no house to go to gives birth where she stands, at
// a cost to her health for each young. Then she rests before she breeds again. Her first son
// by a father who has no other is named after him, with the next generation's suffix; the others get names of
// their own. A young animal keeps near its mother while she lives in its enclosure, and grows up about two years
// after it came to the park, or its parents' age at growing up give or take a tenth for one born here; its model
// changes to the adult's. The rates are chosen by eye unless they say otherwise.

#include "core/types.hpp"
#include "save/model/people.hpp"
#include "simulation/components.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/park/state.hpp"
#include "simulation/sim_world.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::save::model
{
    struct ObjectiveSet;
}

namespace rct3::simulation
{

    /// A calendar month of the park, in game time.
    inline constexpr units::Seconds kAnimalMonth { save::model::GameClock::kUnitsPerMonth / park::kCalendarUnitsPerHour * kSecondsPerHour };

    /// How the animals of a species breed.
    struct AnimalBreeding
    {
        units::Share contentment { }; ///< The least either parent needs
        /// Tiles each animal of the species takes up; a pair breeds only with this much of their enclosure left over.
        i32 room = 0;
        units::Seconds rest { };      ///< After a birth, before the mother breeds again
        i32 litter = 0;               ///< Young in an average litter
        units::Seconds pregnancy { }; ///< From mating to the birth
    };

    struct Animal;

    /// What the animals and their keepers walk over.
    struct AnimalGround
    {
        std::function<f32(glm::vec2)> height;                   ///< Of the ground, at a point across the park
        std::function<std::optional<i32>(glm::vec2)> enclosure; ///< The enclosure a point is in
        /// Whether animals may walk at a point; none, or a point outside every enclosure, is walkable.
        std::function<bool(glm::vec2)> walkable;
        /// A point picked at random on walkable ground in enclosure `which`, or with none outside every enclosure;
        /// nothing when it has no such ground.
        std::function<std::optional<glm::vec2>(std::optional<i32> which, random::RandomState&)> somewhere;
        /// How the animals of `species` breed; nothing for a species that does not.
        std::function<std::optional<AnimalBreeding>(std::string_view species)> breeding;
        std::function<i32(i32 which)> tiles; ///< Of enclosure `which`
        /// A name for the newborn `young`, after its father when `father` is given.
        std::function<std::string(const Animal& young, std::optional<const Animal&> father)> name;
        /// The tiles `enclosure` and `walkable` go by. With no columns, animals walk straight at their goals.
        struct Tiles
        {
            glm::vec2 origin { 0.0f }; ///< Across the park, the corner of tile (0, 0)
            glm::vec2 size { 1.0f };   ///< Of a tile, along x and z
            i32 cols = 0, rows = 0;
        };
        Tiles grid { };
    };

    /// An animal house, standing in an enclosure.
    /// How often a house's keepers fill its troughs, whether or not they run low. In the order the house's window
    /// lists them, which is also the number an original park keeps.
    enum class FeedingSchedule : u8
    {
        Infrequent,
        Normal,
        Often,
    };

    struct AnimalHouse
    {
        u64 object = 0;                   ///< The house as placed
        u64 hut = 0;                      ///< Its keeper's hut as placed; 0 for none
        std::optional<i32> enclosure { }; ///< The one it stands in
        glm::vec3 troughs { 0.0f };       ///< Where its animals eat, drink and sleep, beside it
        /// The ground the house stands on, across the park from its least corner to its greatest; nobody
        /// strolls to a spot on it.
        glm::vec2 low { 0.0f }, high { 0.0f };
        /// The middle of its door, on its wall, as its model marks it: its animals go in and out there. None for a
        /// model that marks none, walked into from any side.
        std::optional<glm::vec3> door { };
        units::Share food { 1 };      ///< Left in its food trough
        units::Share water { 1 };     ///< Left in its water trough
        units::Seconds since_fed { }; ///< Since its keeper last filled the troughs
        FeedingSchedule schedule { FeedingSchedule::Normal };
    };

    enum class KeeperJob : u8
    {
        Idle,      ///< Stands about
        Strolling, ///< On the way to `goal`, about the enclosure
        Filling,   ///< On the way to the troughs, or filling them
        Clearing,  ///< On the way to dung, or clearing it
        Swapping,  ///< On the way to their house's hut, or changing tools there (animal_care.hpp)
    };

    /// A keeper's work, beside their Staff with the Keeper role.
    struct KeeperDuty
    {
        entt::entity house = entt::null; ///< The house whose enclosure they keep
        KeeperJob job = KeeperJob::Idle;
        glm::vec3 goal { 0.0f };
        entt::entity target = entt::null; ///< The dung they are clearing, or the house whose troughs they fill
        units::Seconds busy { };          ///< Left at the job in hand where it is done, or standing about
    };

    enum class AnimalJob : u8
    {
        Crated,         ///< Still in the crate it came in
        Idle,           ///< Stands about
        Strolling,      ///< On the way to `goal`
        Feeding,        ///< On the way to the troughs, or eating and drinking there
        Sleeping,       ///< On the way to the troughs, or asleep beside them
        Birthing,       ///< Due: on the way to a house, or giving birth there or where it stands
        Playing,        ///< With `partner`: on the way to it, or playing beside it once both stand
        Tranquilised,   ///< Escaped and darted, falling asleep where it was hit
        AwaitingPickup, ///< Asleep outside in the crate that came round it, till the player carries it home
        PlayingWithToy, ///< Called by a toy (toys.hpp): going after it to `goal`, or hitting or biting it there
    };

    /// How an animal came to the park; a rescued one is bought.
    enum class AnimalOrigin : u8
    {
        Bought,
        Bred, ///< Born in the park
    };

    /// An animal of a species, bought into an enclosure.
    struct Animal
    {
        std::string species { }; ///< The symbol of its species
        std::string overlay { }; ///< The overlay its species is in
        std::string name { };    ///< As the park's messages call it
        bool adult = true;
        bool male = false;
        std::optional<i32> enclosure { }; ///< The one it lives in
        AnimalJob job = AnimalJob::Crated;
        glm::vec3 goal { 0.0f };
        units::Seconds busy { }; ///< Left in its crate, at what it is doing, or standing about
        units::Share hunger { };
        units::Share thirst { };
        units::Share tiredness { };
        units::Share loneliness { };
        units::Share health { 1 };
        units::Seconds dung_in { }; ///< Till it next leaves dung
        i32 empty_troughs = 0;      ///< Times in a row it went hungry to its house and found the food trough empty
        bool escaped = false;       ///< Out of every enclosure
        bool rescued = false;       ///< Bought as a rescued animal, which came in poor health
        units::Seconds flying { };  ///< Left of the helicopter lowering its crate; the crate's own wait starts after

        std::optional<units::Seconds> due { }; ///< While pregnant: left till it gives birth
        i32 litter = 0;                        ///< While pregnant: young still to be born
        entt::entity mate = entt::null;        ///< While pregnant: the father of its young
        units::Seconds rest { };               ///< Left before it breeds again
        entt::entity mother = entt::null;      ///< Born in the park: its parents
        entt::entity father = entt::null;
        i32 generation = 1;                         ///< Named after its father: one more than his; else 1
        units::Seconds age { };                     ///< Since it came to the park, or was born in it
        std::optional<units::Seconds> grows_up { }; ///< The age a young one grows up at
        /// While due: tries in a row that found no house to give birth at; from AnimalRates::missed_houses on, it
        /// gives birth where it stands.
        u8 missed_house = 0;
        AnimalOrigin origin = AnimalOrigin::Bought; ///< Kept after its parents are gone, for goals on bred animals
        entt::entity partner = entt::null;          ///< While playing: the animal it plays with
    };

    /// An animal's build, from its model, beside its Animal: how much room it takes and how fast its turn motions turn it.
    struct AnimalBuild
    {
        units::Distance half_width { 0.5f }; ///< Two animals standing nearer than their half widths together step apart
        /// By turn_step: how fast it turns on the spot, its turn motion's angle over the motion's length.
        std::array<units::TurnRate, 3> turning { units::TurnRate { 2 }, units::TurnRate { 2 }, units::TurnRate { 2 } };
        std::optional<usize> turn_step { }; ///< While turning on the spot, the step it began with; its motion plays on
    };

    /// The angles of an animal's three turn motions, smallest first.
    inline constexpr std::array<units::Radians, 3> kTurnSteps { units::Radians { 20 * std::numbers::pi_v<f32> / 180 }, units::Radians { 45 * std::numbers::pi_v<f32> / 180 }, units::Radians { 90 * std::numbers::pi_v<f32> / 180 } };

    /// Of kTurnSteps, the turn an animal with `left` still to turn on the spot plays, as the original picks it: the
    /// smallest under 45 degrees, the middle under 90 and the largest beyond.
    [[nodiscard]] usize turn_step(units::Radians left);

    /// The way an animal takes round what stands in its enclosure to its goal, beside its Animal.
    struct AnimalRoute
    {
        std::optional<glm::vec3> goal { }; ///< The goal it was found for; none before any
        std::vector<glm::vec2> turns { };  ///< Points to walk through before the goal, the next last; none when straight
    };

    /// A meat-eater's hunting, beside its Animal.
    struct Hunter
    {
        std::vector<std::string> prey { }; ///< The species it hunts, as their data spells them, in any case
        entt::entity quarry = entt::null;  ///< The animal it is running after
    };

    /// How dangerous an animal is to people, from its species' data: from 0, harmless, to 3, the most dangerous, for
    /// each age and sex in ovl::animal::AnimalAge's order, so a young one grows into the adults' danger.
    struct Danger
    {
        std::array<u8, 4> by_age { };
    };

    /// The body of an animal a predator killed, lying where it fell till cleared.
    struct Carcass
    {
        std::string species { }; ///< The symbol of its species
        bool adult = true;
        bool male = false;
        units::Seconds left { };  ///< Till it is gone
        units::Distance sunk { }; ///< Into the ground so far
    };

    /// Dung an animal left in its enclosure.
    struct Dung
    {
        std::optional<i32> enclosure { };
        u8 size = 0; ///< Its look, smallest 0 to largest 2
    };

    /// Values for how animals and keepers live.
    struct AnimalRates
    {
        units::Seconds crated { 8 };      ///< In the crate before it opens
        units::Seconds delivery { 6 };    ///< The helicopter lowering a bought animal's crate
        units::Share rescued { 0.3f };    ///< The health a rescued animal comes in with
        units::Pace animal_pace { 1.4f }; ///< An animal walks at
        /// And a keeper, by training 0 to staff::kMostTraining, as measured from the original's saves (#384)
        std::array<units::Pace, 4> keeper_pace { units::Pace { 0.77f }, units::Pace { 0.85f }, units::Pace { 0.92f }, units::Pace { 1.0f } };
        units::Seconds idle { 6 }; ///< Longest anybody stands about between strolls
        // shortcut: hunger and thirst grow at one pace; the original slows both below half full, add that once its pace is measured.
        units::Seconds hungry { 1200 };   ///< From fed to starving, whatever its appetite, as measured from the original's saves (#384)
        units::Seconds thirsty { 1200 };  ///< From watered to parched, likewise
        units::Seconds sleepy { 720 };    ///< From rested to worn out, likewise
        units::Share asleep { 0.1f };     ///< Of the waking pace, how fast hunger and thirst grow while it sleeps, likewise
        units::Share wants { 0.5f };      ///< A need this high sends it to the troughs or to sleep
        units::Seconds eating { 6 };      ///< At the troughs
        units::Seconds sleeping { 20 };   ///< Beside them
        units::Share meal { 1.0f / 6 };   ///< Of a trough an animal empties as it eats or drinks: six meals to a filling, as measured from the original's saves (#384)
        units::Seconds dung { 120 };      ///< Between one dung and the next
        i32 dung_limit = 3;               ///< Dung in an enclosure for each animal in it, beyond which it wears their health down
        units::Seconds sickening { 300 }; ///< From well to dead, starving, parched or among too much dung
        units::Seconds mending { 600 };   ///< From dying to well again, while nothing ails it
        /// Between the keeper's rounds filling the troughs, by FeedingSchedule
        std::array<units::Seconds, 3> feeding { units::Seconds { 600 }, units::Seconds { 300 }, units::Seconds { 150 } };
        units::Share refill { 0.3f };                          ///< Either trough this low calls the keeper at once
        units::Seconds filling { 5 };                          ///< The keeper at the troughs
        units::Money food { 5000 };                            ///< Charged on Animal food for each filling of the troughs, as measured from the original's saves (#384)
        units::Seconds clearing { 3 };                         ///< The keeper at a dung
        i32 stroll_tries = 8;                                  ///< Spots picked for a stroll before giving up till later
        units::Distance roam { 4 };                            ///< Farthest an escaped animal wanders at a time
        i32 empty_tries = 3;                                   ///< Times in a row an animal finds its food trough empty before the inspector tells
        units::Pace chase_pace { 3.5f };                       ///< A predator runs after its prey at
        units::Pace flee_pace { 2.5f };                        ///< And its prey runs from it at
        units::Distance pounce { 0.8f };                       ///< A predator this near its prey has caught it
        units::Distance hunt_reach { 36 };                     ///< A grown predator goes after prey this near
        units::Distance flee_reach { 50 };                     ///< And prey runs from a grown predator this near
        units::Seconds carcass { 600 };                        ///< A killed animal's body lies this long, sinking away
        units::Seconds sinking { 5 };                          ///< Its body sinks in steps this far apart
        units::Distance sunk { 1 };                            ///< As far as it sinks by the time it is gone
        units::Distance seen { 20 };                           ///< Guests this near a kill see it
        units::Seconds courting { 60 };                        ///< On average between a willing male's tries to breed
        units::Seconds cheat_courting { 12 };                  ///< And with the breeding cheat on: five times as often, as the original's cheat
        units::Seconds growing_up { 24 * kAnimalMonth.value }; ///< A young one's age when it grows up, give or take a tenth
        units::Distance following { 2 };                       ///< Farthest a young one strolls from its mother
        units::Seconds birth_tries { 3 };                      ///< Between a due mother's tries to set off for a house
        u8 missed_houses = 4;                                  ///< Tries that find no house before she gives birth where she stands
        u8 birth_reminder = 3;                                 ///< Setting off after this many missed tries is announced again
        units::Seconds birth_gap { 5 };                        ///< Between one young of a litter and the next
        units::Share birth_toll { 0.3f };                      ///< Health a mother loses for each young born away from a house
        units::Seconds getting_up { 2 };                       ///< Standing still after eating, drinking or sleeping, while it gets up
        units::Radians facing_slack { 0.08f };                 ///< Setting off on a stroll facing further from its way, it first turns on the spot
        units::Share play_chance { 0.3f };                     ///< Of a standing animal's choices, that it seeks another to play with
        units::Distance play_reach { 35 };                     ///< Farthest across, either way, an animal it plays with stands
        units::Distance play_height { 1 };                     ///< And farthest up or down
        units::Distance play_apart { 2 };                      ///< The pair stand at least this far apart as they play, and farther for big ones
        units::Seconds playing { 4 };                          ///< Together, once both stand
        units::Seconds dozing { 3 };                           ///< A darted animal falling asleep before its crate comes
        units::Seconds crate_fade { 1 };                       ///< The crate coming round a darted animal fades in over
        /// By its danger, how near an animal people on open ground where it stands run from it, as in the original
        /// game; nobody runs from one of danger 1 or less.
        std::array<units::Distance, 4> scare_reach { units::Distance { 0 }, units::Distance { 0 }, units::Distance { 20 }, units::Distance { 30 } };
        f32 calm_beyond = 1.5f;      ///< Once running, they run on till this many times its reach away
        units::Seconds scared { 5 }; ///< And then this much longer
    };

    inline constexpr AnimalRates kAnimalRates { };

    /// The dice an animal or keeper `e` of `world` throws.
    [[nodiscard]] Dice dice_for(const SimWorld* world, entt::entity e);

    /// A house for `house` and a keeper for it, standing at `at`. Returns the keeper.
    entt::entity add_animal_house(SimWorld* world, const AnimalHouse* house, glm::vec3 at);

    /// Another keeper for the house `home`, standing at `at`. Returns them.
    entt::entity add_keeper(SimWorld* world, entt::entity home, glm::vec3 at);

    /// `animal` in its crate at `at`. Returns it.
    entt::entity add_animal(SimWorld* world, const Animal* animal, glm::vec3 at);

    /// Lets `animal` out of its crate now, as the player opening it does, unless it is carried or the helicopter is
    /// still lowering it.
    /// Returns whether it came out.
    bool open_crate(SimWorld* world, entt::entity animal);

    /// The player lifts `animal` into its crate to carry it elsewhere (Held), out of whatever it was doing; the crate
    /// stays shut while carried. False, and nothing done, for one carried already or one the helicopter is
    /// still lowering.
    bool lift_animal(SimWorld* world, entt::entity animal);

    /// The player sets the carried `animal`'s crate down at `at`, in `enclosure`, or with none outside every
    /// enclosure, where the animal escapes once out; one escaped set down in an enclosure is home again, captured,
    /// counted on the escaped-animals goals of `goals` taken on. The crate opens after its usual wait. False for one
    /// not carried.
    bool set_down_animal(SimWorld* world, entt::entity animal, glm::vec3 at, std::optional<i32> enclosure, std::optional<save::model::ObjectiveSet&> goals = std::nullopt);

    /// A tranquiliser dart hits `animal`: an escaped one, awake and out of its crate, falls asleep where it stands
    /// (Tranquilised), and a crate comes round it to wait for the player (AwaitingPickup). Returns whether it took.
    bool tranquilise(SimWorld* world, entt::entity animal);

    /// The message posted as an animal escapes; its subject's name is the animal's.
    inline constexpr std::string_view kAnimalEscaped = "Thought_PI_AnimalEscaped1";
    /// The message posted as a predator kills an animal; its subject's name is the killed animal's.
    inline constexpr std::string_view kAnimalKilled = "WildAnimalMessage_Killed";
    /// Posted as a female falls pregnant; its subject's name is hers.
    inline constexpr std::string_view kAnimalPregnant = "WildAnimalMessage_Pregnant";
    /// Posted as a due female sets off for a house to give birth; its subject's name is hers.
    inline constexpr std::string_view kAnimalAboutToGiveBirth = "WildAnimalMessage_AboutToGiveBirth";
    /// Posted as a young one is born; its subject's name is the mother's, its other name the young one's.
    inline constexpr std::string_view kAnimalBorn = "WildAnimalMessage_GiveBirth";
    /// Posted as a young one grows up; its subject's name is the animal's.
    inline constexpr std::string_view kAnimalGrownUp = "WildAnimalMessage_GrownToAdult";

    /// A keeper, the enclosure the park gave them and the tool in their hands, if any.
    struct KeeperPost
    {
        entt::entity keeper = entt::null;
        i32 enclosure { };
        std::optional<KeeperJob> holding { }; ///< Filling for the trough container, Clearing for the dung shovel
    };

    /// Sends the nearest keeper in `house`'s enclosure who is free (standing about or strolling) and fills troughs to
    /// fill its troughs at once. Returns the keeper, or the one already on the way; entt::null when nobody is free.
    entt::entity call_keeper(SimWorld* world, entt::entity house);

    /// A park's own animal houses, and its keepers: each keeper, with the enclosure the park gave them, keeps
    /// the nearest house in it that no other keeper has yet, else the nearest in it. A keeper with no house in
    /// their enclosure is left without work.
    void import_animal_houses(SimWorld* world, std::span<const AnimalHouse> houses, std::span<const KeeperPost> keepers);

    /// The zoo animals a park was saved with, where they stood, each in the enclosure `enclosure` says its spot is in
    /// and named as `name` makes its saved name in the player's language, with their ages as of the park's calendar
    /// time `now` (in its units), the young's age at growing up, the young the mothers carry, the rest after a birth,
    /// which were born in the park, and their families. Each keeps its adoption fee, its adopters and guests' latest
    /// thoughts about it, those guests found among `saved_guests` and brought over as `guests` (import_guests's
    /// answer); one not found keeps only their name.
    void import_animals(SimWorld* world, std::span<const save::model::ZooAnimal> saved, const std::function<std::optional<i32>(glm::vec2)>& enclosure, const std::function<std::string(const save::model::ZooAnimal&)>& name, f32 now, std::span<const save::model::Guest> saved_guests = { }, std::span<const entt::entity> guests = { });

    /// The dung among the litter a park was saved with, lying where it lay, each in the enclosure `enclosure` says
    /// its spot is in; returns how many pieces.
    usize import_dung(SimWorld* world, std::span<const save::model::Litter> litter, const std::function<std::optional<i32>(glm::vec2)>& enclosure);

    /// Moves the animals and their keepers on by `dt`, posting to `messages` as animals escape, are killed, breed, are
    /// born and grow up, and leaving what the park's inspector finds among the Findings. Returns how many animals were
    /// born or grew up, whose looks the park must take in.
    usize step_animals(SimWorld* world, const AnimalGround* ground, units::Seconds dt, park::ParkMessages* messages);

} // namespace rct3::simulation
