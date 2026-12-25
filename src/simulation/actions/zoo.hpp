// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on the zoo (simulation/animals.hpp): buying an animal, drawing enclosures, selling, releasing, moving
// and darting animals, opening crates, toys for the animals, and an animal house's keeper and feeding times. An animal is named by its
// entity, as a guest is, whose version tells one gone; a house by its placed object's id. What the build lists
// price an animal or a fence at is what it costs. An animal house placed as scenery brings its keeper's hut and
// its troughs with it (scenery.hpp's PlaceScenery).
#pragma once

#include "core/function_ref.hpp"
#include "ovl/animal/species.hpp"
#include "save/model/world.hpp"
#include "simulation/actions/world.hpp"
#include "simulation/animals.hpp"
#include "simulation/entt.hpp"

#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::simulation::actions
{

    /// Buys the animal of `age` of the species `symbol` of `overlay` and lowers it in its crate onto `at`, on the
    /// park's own land, by helicopter unless the game runs at its fastest; `rescued` from the rescue list, in
    /// poor health. It is named one of `names` at random, or `plain_name` when there are none, and the park says
    /// when its enclosure's fence is too weak for it or it lacks the house its kind needs.
    struct BuyAnimal
    {
        std::string symbol { };
        std::string overlay { };
        ovl::animal::AnimalAge age = ovl::animal::AnimalAge::AdultMale;
        save::model::Tile at { };
        bool rescued = false;
        std::vector<std::string> names { };
        std::string plain_name { };
    };

    /// Takes the tiles from `from` to `to` into enclosures fenced with `fence`, or with kEnclosureDelete out of
    /// them, the fence put up paid for and the fence taken down paid back (park/enclosures.hpp). Tiles that may not
    /// go in or out are left as they are: see enclosure_kept_tiles.
    struct Enclose
    {
        std::string fence { };
        save::model::Tile from { };
        save::model::Tile to { };
    };

    /// Sells `animal` at what its kind costs by its health, with a third on top (simulation/animal_sale.hpp).
    struct SellAnimal
    {
        entt::entity animal = entt::null;
    };

    /// Releases `animal` into the wild, for the publicity its rarity brings (simulation/animal_release.hpp).
    struct ReleaseAnimal
    {
        entt::entity animal = entt::null;
    };

    /// A tranquiliser dart hits `animal`, an escaped one, which falls asleep (simulation::tranquilise).
    struct TranquiliseAnimal
    {
        entt::entity animal = entt::null;
    };

    /// Opens `animal`'s crate, set down, to let it out.
    struct OpenCrate
    {
        entt::entity animal = entt::null;
    };

    /// Names `animal` `name`; a blank name keeps the old one.
    struct RenameAnimal
    {
        entt::entity animal = entt::null;
        std::string name { };
    };

    /// Sends a keeper of the enclosure of the animal house `house` (a placed object's id) to fill its troughs.
    struct CallKeeper
    {
        u64 house = 0;
    };

    /// Fills the troughs of the animal house `house` (a placed object's id) as often as `schedule`.
    struct FeedAnimals
    {
        u64 house = 0;
        FeedingSchedule schedule = FeedingSchedule::Normal;
    };

    /// Told when the person to pick up has not come in through the park's gate.
    inline constexpr std::string_view kOutsideParkKey = "Pincer_NotOwned";

    /// Picks up `who`, a person walking in the park or an animal out of its crate, which goes into it; whoever
    /// holds them carries them, without the park seeing it, until they are set down. Given back, they go to
    /// `back`, or where they were picked up.
    struct PickUp
    {
        entt::entity who = entt::null;
        std::optional<glm::vec3> back { };
    };

    /// Lets go of `who`, held, at `at` on land the park owns: a person falls there and walks on from the nearest
    /// path; an animal's crate is set down there, into the enclosure of the tile under it, if any.
    struct SetDown
    {
        entt::entity who = entt::null;
        glm::vec3 at { 0.0f };
    };

    /// Buys the animal toy `symbol` of `overlay` and drops it in the middle of `at`, a tile in an enclosure.
    struct PlaceToy
    {
        std::string symbol { };
        std::string overlay { };
        save::model::Tile at { };
    };

    /// Takes the toy `toy` (simulation/toys.hpp) away, paying nothing back.
    struct RemoveToy
    {
        entt::entity toy = entt::null;
    };

    /// Sets the monthly fee to adopt `animal` (simulation/animal_looks.hpp) to `fee`, one of the fees from
    /// kAnimalLookRates.fee_least to fee_most in steps of fee_step; adopters signed up below it may quit.
    struct SetAdoptionFee
    {
        entt::entity animal = entt::null;
        units::Money fee { };
    };

    /// Sets how often mechanics look over the fence of enclosure `enclosure`: `every` of kInspectionSeconds.
    struct SetFenceInspection
    {
        i32 enclosure = 0;
        usize every = kRoomInspection;
    };

    /// Calls a mechanic to the fence of enclosure `enclosure`, to look it over at once.
    struct CallFenceMechanic
    {
        i32 enclosure = 0;
    };

    /// The tiles an Enclose with `fence` may not change, row by row: taking tiles in, land the park does not own
    /// outright, paths, and what keeps enclosures out (rides, shops, entrances, buildings' floors and roofs);
    /// taking them out, what keeps enclosures out, animal houses and the animals.
    /// shortcut: lakes and the rest of an item over several tiles are not kept whole; keep them so once
    /// enclosures may hold water.
    [[nodiscard]] std::vector<bool> enclosure_kept_tiles(const World* world, std::string_view fence);

    /// Gives the animal house just placed as `house` (a placed object's id) its troughs and keeper, and its
    /// keeper's hut beside it, on a free tile of its enclosure, when its model is read.
    void house_animals(World* world, u64 house);

    [[nodiscard]] Outcome check(const World* world, const BuyAnimal* action);
    void apply(World* world, const BuyAnimal* action);
    [[nodiscard]] Outcome check(const World* world, const Enclose* action);
    void apply(World* world, const Enclose* action);
    [[nodiscard]] Outcome check(const World* world, SellAnimal action);
    void apply(World* world, SellAnimal action);
    [[nodiscard]] Outcome check(const World* world, ReleaseAnimal action);
    void apply(World* world, ReleaseAnimal action);
    [[nodiscard]] Outcome check(const World* world, TranquiliseAnimal action);
    void apply(World* world, TranquiliseAnimal action);
    [[nodiscard]] Outcome check(const World* world, OpenCrate action);
    void apply(World* world, OpenCrate action);
    [[nodiscard]] Outcome check(const World* world, const RenameAnimal* action);
    void apply(World* world, const RenameAnimal* action);
    [[nodiscard]] Outcome check(const World* world, CallKeeper action);
    void apply(World* world, CallKeeper action);
    [[nodiscard]] Outcome check(const World* world, FeedAnimals action);
    void apply(World* world, FeedAnimals action);
    [[nodiscard]] Outcome check(const World* world, const PickUp* action);
    void apply(World* world, const PickUp* action);
    [[nodiscard]] Outcome check(const World* world, SetDown action);
    void apply(World* world, SetDown action);
    [[nodiscard]] Outcome check(const World* world, const PlaceToy* action);
    void apply(World* world, const PlaceToy* action);
    [[nodiscard]] Outcome check(const World* world, RemoveToy action);
    void apply(World* world, RemoveToy action);
    [[nodiscard]] Outcome check(const World* world, SetAdoptionFee action);
    void apply(World* world, SetAdoptionFee action);
    [[nodiscard]] Outcome check(const World* world, SetFenceInspection action);
    void apply(World* world, SetFenceInspection action);
    [[nodiscard]] Outcome check(const World* world, CallFenceMechanic action);
    void apply(World* world, CallFenceMechanic action);

    /// Taking on a challenge to catch escaped animals lets its animals loose: as many as its goal counts, each a
    /// grown animal of a species picked at random from those listed, out on the park's own land outside every
    /// enclosure, named one of `names` gives for its kind at random (its symbol when none). A goal lets them out
    /// once, so a park saved and loaded again does not let out more.
    void let_loose(World* world, i32 challenge, std::function_ref<std::vector<std::string>(const rct3::park::BuildItem* kind)> names);

} // namespace rct3::simulation::actions
