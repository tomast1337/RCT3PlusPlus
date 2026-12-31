// SPDX-License-Identifier: GPL-3.0-or-later
//
// Research: a park that sets a monthly budget for it invents, one at a time, the attractions it has not got
// yet. The budget leaves the park's cash in small parts through the month, each booked as research spending
// and counted towards the item being worked on; once what was spent covers the item's cost, the item is
// invented and the next is drawn, by how much the player cares for each research area. What is spent beyond a
// cost carries over to the next item.
//
// The player may also focus research on one item of their choosing: it is worked on at once, at a higher cost,
// and what it took the place of is taken up again once it is invented, from where it was left.
//
// Besides attractions, research invents the scenery that is put up for its looks (park::researchable), the
// path and queue styles other than the plain ones, the goods stalls sell that the park has still to invent
// (park::BuildOffer::goods), and the tricks animal shows may put on. A trick invented says nothing: the show
// rides that know it simply offer it from then on. Goods invented are offered from then on to the stalls that
// sell them, to put on their menus; no stall takes them up by itself.
//
// A park with no budget does no research: what it may build is what its file says, which in a sandbox is
// everything.
// shortcut: ride improvements stay as the park file has them; upgrade when improvements are invented over time.
#pragma once

#include "core/types.hpp"
#include "park/build_catalogue.hpp"
#include "park/path/styles.hpp"
#include "random/generator.hpp"
#include "save/model/park.hpp"
#include "simulation/park/state.hpp"
#include "units/units.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::simulation
{

    /// The research areas, in the order a park file keeps their priorities.
    enum class ResearchArea : u8
    {
        Coasters,
        JuniorRides,
        ThrillRides,
        WaterRides,
        GentleRides,
        TransportRides,
        OtherRides,
        Shops,
        Scenery,
        Paths,
        ShowElements,
        PoolRides,
    };
    inline constexpr usize kResearchAreas = 12;

    /// The messages telling the player something was invented: the game's own texts, naming what it was.
    inline constexpr std::string_view kInventedKey = "Invented_Attraction";
    inline constexpr std::string_view kInventedSceneryKey = "Invented_SceneryItem";
    inline constexpr std::string_view kInventedPathKey = "Invented_Path";
    inline constexpr std::string_view kInventedQueueKey = "Invented_Queue";
    inline constexpr std::string_view kInventedGoodsKey = "Invented_CarriedItem";

    /// Something the park may invent.
    struct ResearchItem
    {
        u64 id = 0; ///< Of its entry in the park's content (save::model::AssetRequirement::id)
        ResearchArea area = ResearchArea::OtherRides;
        units::Money cost { };
    };

    /// An item research was taken off for a focus, with what had been spent on it.
    struct SetAside
    {
        u64 id = 0; ///< ResearchItem::id
        units::Money spent { };
    };

    /// How far the park's research has got.
    struct Research
    {
        units::Money budget { };          ///< A month; nought when the park does no research
        units::Money spent { };           ///< Counted towards the current item
        units::Money boost { };           ///< What a prize gave, counted with the next part paid
        std::optional<u64> current { };   ///< The item being worked on (ResearchItem::id)
        std::optional<u64> previous { };  ///< The item invented last
        std::vector<f32> priorities { };  ///< A weight for each ResearchArea, in order; areas past its end weigh 1
        f32 since_part = 0;               ///< Calendar units since the last part of the budget was paid
        std::vector<u64> invented { };    ///< Items invented since the park file was made, oldest first
        std::vector<f32> invented_at { }; ///< The calendar's time each of `invented` was invented (park::ParkState::time)
        /// The item the player asked to research next, at its cost times tuning::Research::focus_cost; the current
        /// item while set.
        std::optional<u64> focus { };
        std::optional<u64> unfocused { }; ///< The item worked on when the focus began, taken up again once it ends
        /// Items research was taken off for a focus, oldest first; each starts from what was spent on it when it is
        /// worked on again.
        std::vector<SetAside> set_aside { };
    };

    /// The research ids of the park's show tricks: this plus the trick's place in RequiredContent::tricks, clear of
    /// every entry's id.
    inline constexpr u64 kTrickResearchIds = u64 { 1 } << 62;

    /// Marks the item `id` invented in `content`; a show trick in each of `shows` that knows it too.
    void mark_invented(save::model::RequiredContent* content, std::span<save::model::RideShow> shows, u64 id);

    /// Research as a park file leaves it.
    [[nodiscard]] Research start_research(const save::model::ResearchState* saved);

    /// What is left to invent, among what the park makes available and has not invented: each attraction it does
    /// not hide that `catalogue` knows, with the area of the list it is built from and what its kind costs; each
    /// researchable scenery item `catalogue` knows, costing by its price; each style of `paths` that names no
    /// research category; each carried item a stall kind of `catalogue` sells, under the shops; and each show trick
    /// the park offers but has not researched.
    [[nodiscard]] std::vector<ResearchItem> research_items(const save::model::RequiredContent* content, std::span<const rct3::park::BuildItem> catalogue, std::span<const rct3::park::path::PathStyle> paths);

    /// Moves research on by `units` of the calendar, a month at most. Once a part of the budget is due, it is
    /// taken from `park`'s cash and booked as research spending, and counts towards the current item with any
    /// boost waiting; a park that cannot pay it skips it, and one whose money never runs out researches for
    /// free. An item whose cost is covered leaves `items` and joins Research::invented, and the next is drawn
    /// from the areas that still have any, by their priorities. With nothing left to invent, nothing is paid.
    void step_research(Research* research, f32 units, std::vector<ResearchItem>* items, park::ParkState* park, save::model::Finance* finance, std::optional<i64>* kept, random::RandomState* dice);

    /// What `item` costs to invent: its cost, more when research is `focused` on it.
    [[nodiscard]] units::Money research_cost(const ResearchItem* item, bool focused);

    /// Focuses research on the item `id` of `items`, at once and at a higher cost, setting aside the item worked
    /// on with what was spent on it; with no `id`, ends the focus and takes up again the item worked on when it
    /// began. False, changing nothing, when `id` is not among `items`.
    bool focus_research(Research* research, std::optional<u64> id, std::span<const ResearchItem> items);

    /// What may come next in each area, in the areas' order: the `per_area` cheapest of `items` there, cheapest
    /// first, leaving out the item being worked on.
    [[nodiscard]] std::vector<ResearchItem> research_preview(const Research* research, std::span<const ResearchItem> items, usize per_area);

    /// How far the item being worked on has got.
    struct ResearchProgress
    {
        u64 id = 0;                    ///< ResearchItem::id
        f32 done = 0;                  ///< Of its cost, 0 to 1, with any boost waiting
        std::optional<i64> months { }; ///< Whole months the budget takes to cover the rest, at least one; none without a budget
    };

    /// The progress of the current item, if it is among `items`.
    [[nodiscard]] std::optional<ResearchProgress> research_progress(const Research* research, std::span<const ResearchItem> items);

} // namespace rct3::simulation
