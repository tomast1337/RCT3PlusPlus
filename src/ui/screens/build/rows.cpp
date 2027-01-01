// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/rows.hpp"

#include "core/types.hpp"
#include "park/track/rules.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <map>
#include <string_view>
#include <utility>

namespace rct3::ui::screens::build
{

    namespace
    {

        constexpr std::string_view kCustomTrack = "RideSelectionWindow_BuildCustomTrack";
        constexpr std::string_view kPlaceAttraction = "RideSelectionWindow_BuildAttraction";
        constexpr std::string_view kDesignsAvailable = "RideSelectionWindow_DesignsAvailable";
        constexpr std::string_view kLocked = "Rct3pp_Research_Locked";
        constexpr std::string_view kUnderWay = "Rct3pp_Research_UnderWay";
        constexpr std::u16string_view kNumber = u"%NUMBER%";
        /// The badge of items that came with an expansion, by the expansion's number less one.
        constexpr std::string_view kBadgePrefix = "ObjectSelectionWindow_AOPBadge_";
        constexpr i32 kBadges = 2;

        /// What each way of sitting on the grid is called, from 1; the rest give their footprint.
        constexpr std::array<std::string_view, 8> kPlacements = {
            "SceneryPlacement_PathEdgeInner", "SceneryPlacement_PathEdgeOuter", "SceneryPlacement_Wall", "SceneryPlacement_QuarterTile", "SceneryPlacement_HalfTile", "SceneryPlacement_PathCenter", "SceneryPlacement_Corner", "SceneryPlacement_PathInternalEdgeOuter",
        };

        /// The parts of the enclosure list: the icon and name of each heading, in the order they show.
        struct PartHeading
        {
            park::EnclosurePart part;
            std::string_view icon;
            std::string_view text;
        };
        constexpr std::array<PartHeading, 3> kEnclosureParts = { {
            { park::EnclosurePart::Fences, "EnclosureMaster_FenceIcon", "EnclosureMaster_FenceTT" },
            { park::EnclosurePart::Shelters, "EnclosureMaster_ShelterIcon", "EnclosureMaster_ShelterTT" },
            { park::EnclosurePart::Toys, "AnimalItems_General_Icon", "EnclosureMaster_ItemsTT" },
        } };

        constexpr std::string_view kRarity = "WildAnimalRarity";
        constexpr std::string_view kShelterNeeded = "WildAnimal_ShelterRequired";
        constexpr std::string_view kRescued = "WildAnimal_Rescued";
        constexpr std::string_view kShelterName = "%SHELTERNAME%";
        /// Fences sort by strength; this keeps two places of it.
        constexpr f32 kStrengthRank = 100;

        /// Rows by rank, then in name order whatever the case; headings among them by their own.
        void sort_rows(std::vector<PickerRow>* rows)
        {
            const auto lower = [](std::u16string_view s) {
                std::u16string out(s);
                std::ranges::transform(out, out.begin(), [](char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c - u'A' + u'a') : c; });
                return out;
            };
            std::ranges::stable_sort(*rows, [&](const PickerRow& a, const PickerRow& b) { return a.rank != b.rank ? a.rank < b.rank : lower(a.name) < lower(b.name); });
            for (PickerRow& r : *rows)
                sort_rows(&r.children);
        }

        std::u16string name_of(const StringTable* strings, std::string_view key, std::string_view fallback)
        {
            const std::u16string_view text = strings->get_ignoring_case(key);
            return text.empty() ? strings::to_utf16(fallback) : std::u16string(text);
        }

        /// The weakest offered fence at least as strong as `strength`; nothing when none is.
        const park::BuildItem* fence_for(f32 strength, std::span<const park::BuildItem> items, const park::BuildOffer* offer)
        {
            const park::BuildItem* best = nullptr;
            for (const park::BuildItem& f : items)
            {
                if (f.kind == park::BuildKind::EnclosureFence && f.strength >= strength && offer->offers(&f) && (best == nullptr || f.strength < best->strength))
                    best = &f;
            }
            return best;
        }

        std::u16string name_text(const StringTable* strings, std::string_view key)
        {
            return std::u16string(strings->get_ignoring_case(key));
        }

        /// The name of the shelter called `symbol`, whatever its case; empty when it is not installed.
        std::string_view shelter_text(std::string_view symbol, std::span<const park::BuildItem> items)
        {
            for (const park::BuildItem& s : items)
            {
                if (s.kind == park::BuildKind::Shelter && strings::equals_ignoring_case(s.symbol, symbol))
                    return s.name_text;
            }
            return { };
        }

        /// What a species' heading adds to its name: the fence it needs.
        std::u16string fence_note(const park::BuildItem* animal, std::span<const park::BuildItem> items, const park::BuildOffer* offer, const StringTable* strings)
        {
            const park::BuildItem* fence = fence_for(animal->strength, items, offer);
            return fence == nullptr ? std::u16string { } : u" (" + name_text(strings, fence->name_text) + u")";
        }

        /// The line under a species' heading: the shelter it needs.
        std::u16string shelter_note(const park::BuildItem* animal, std::span<const park::BuildItem> items, const StringTable* strings)
        {
            const std::string_view shelter = shelter_text(animal->needs, items);
            if (shelter.empty())
                return { };
            std::u16string needs(strings->get(kShelterNeeded));
            const std::u16string field = strings::to_utf16(kShelterName);
            if (const auto at = needs.find(field); at != std::u16string::npos)
                needs.replace(at, field.size(), name_text(strings, shelter));
            return needs;
        }

    } // namespace

    bool has_theme_filters(park::BuildList list) noexcept
    {
        using enum park::BuildList;
        switch (list)
        {
            case JuniorRides:
            case ThrillRides:
            case GentleRides:
            case FoodShops:
            case DrinkShops:
            case Stalls:
            case Trees:
            case Fences:
            case Walls:
            case PathExtras:
            case Props:
            case ParkEntrances:
                return true;
            default:
                return false;
        }
    }

    std::vector<PickerTheme> picker_themes(std::span<const park::BuildItem> items)
    {
        std::map<i32, PickerTheme> by_number;
        for (const park::BuildItem& item : items)
        {
            if (item.style_index && !item.style.empty())
                by_number.try_emplace(*item.style_index, PickerTheme { item.style, strings::to_utf16(item.style_title) });
        }
        std::vector<PickerTheme> themes;
        for (auto& [_, theme] : by_number)
            themes.push_back(std::move(theme));
        return themes;
    }

    std::string_view object_filter(const park::BuildItem* item) noexcept
    {
        // Matched to the filters' names by the items of each kind or category in the install: kind 16 holds
        // the inverted and suspended coasters, category 6 the lamps, 31 the benches, 36 the towers and so on.
        const bool ride = item->kind == park::BuildKind::TrackedRide || item->kind == park::BuildKind::FlatRide;
        if (ride)
        {
            switch (item->type)
            {
                case 0:
                    return "Transport_Standard";
                case 3:
                    return "Coaster_Steel";
                case 15:
                    return "Coaster_Wooden";
                case 16:
                    return "Coaster_Suspended";
                case 17:
                    return "Coaster_Water";
                case park::track::kSafariType:
                    return "Transport_Safari";
                default:
                    return { };
            }
        }
        if (item->kind != park::BuildKind::Scenery || item->list == park::BuildList::Billboards)
            return { };
        switch (item->type)
        {
            case 0:
                return "Scenery_Tree";
            case 1:
                return "Scenery_Plant";
            case 2:
                return "Scenery_Shrub";
            case 3:
                return "Scenery_Flower";
            case 5:
                return "Scenery_Misc";
            case 6:
                return "Scenery_Lamp";
            case 7:
                return "Scenery_SmallProp";
            case 8:
                return "Scenery_MediumProp";
            case 9:
                return "Scenery_LargeProp";
            case 10:
                return "Scenery_AnimatronicProp";
            case 30:
                return "Scenery_Bin";
            case 31:
                return "Scenery_Seat";
            case 32:
                return "Scenery_Sign";
            case 33:
                return "Scenery_PhotoSpot";
            case 34:
                return "Scenery_Walls";
            case 35:
                return "Scenery_Roof";
            case 36:
                return "Scenery_Corners";
            default:
                return { };
        }
    }

    std::string_view rarity_text(f32 rarity) noexcept
    {
        constexpr f32 kEndangered = 0.79f; ///< Rarity past which an animal reads as endangered
        constexpr f32 kRare = 0.64f;       ///< Past which as rare
        constexpr f32 kModerate = 0.40f;   ///< From which as neither rare nor common
        if (rarity > kEndangered)
            return "WildAnimalRarity_Endangered";
        if (rarity > kRare)
            return "WildAnimalRarity_Rare";
        if (rarity >= kModerate)
            return "WildAnimalRarity_Moderate";
        return "WildAnimalRarity_Common";
    }

    std::optional<park::BuildList> build_list(park_view::ToolItem item) noexcept
    {
        using park::BuildList;
        switch (item)
        {
            case park_view::ToolItem::Coasters:
                return BuildList::Coasters;
            case park_view::ToolItem::JuniorRides:
                return BuildList::JuniorRides;
            case park_view::ToolItem::ThrillRides:
                return BuildList::ThrillRides;
            case park_view::ToolItem::WaterRides:
                return BuildList::WaterRides;
            case park_view::ToolItem::GentleRides:
                return BuildList::GentleRides;
            case park_view::ToolItem::TransportRides:
                return BuildList::TransportRides;
            case park_view::ToolItem::OtherRides:
                return BuildList::OtherRides;
            case park_view::ToolItem::PoolRides:
                return BuildList::PoolRides;
            case park_view::ToolItem::Enclosures:
                return BuildList::Enclosures;
            case park_view::ToolItem::Animals:
                return BuildList::Animals;
            case park_view::ToolItem::Pools:
                return BuildList::Pools;
            case park_view::ToolItem::FoodShops:
                return BuildList::FoodShops;
            case park_view::ToolItem::DrinkShops:
                return BuildList::DrinkShops;
            case park_view::ToolItem::Stalls:
                return BuildList::Stalls;
            case park_view::ToolItem::Facilities:
                return BuildList::Facilities;
            case park_view::ToolItem::Plants:
                return BuildList::Trees;
            case park_view::ToolItem::Fences:
                return BuildList::Fences;
            case park_view::ToolItem::Buildings:
                return BuildList::Walls;
            case park_view::ToolItem::PathExtras:
                return BuildList::PathExtras;
            case park_view::ToolItem::SceneryItems:
                return BuildList::Props;
            case park_view::ToolItem::RideEvents:
                return BuildList::RideEvents;
            case park_view::ToolItem::Fireworks:
                return BuildList::Fireworks;
            case park_view::ToolItem::GroundSurfaces:
                return BuildList::GroundSurfaces;
            case park_view::ToolItem::Billboards:
                return BuildList::Billboards;
            default:
                return std::nullopt;
        }
    }

    std::optional<park_view::ToolItem> list_item(park::BuildList list) noexcept
    {
        for (usize i = 0; i < park_view::kToolItemNames.size(); ++i)
            if (const auto item = static_cast<park_view::ToolItem>(i); build_list(item) == list)
                return item;
        return std::nullopt;
    }

    std::u16string placement_text(const park::BuildItem* item, const StringTable* strings)
    {
        if (item->placement >= 1 && item->placement <= kPlacements.size())
            return std::u16string(strings->get(kPlacements[item->placement - 1]));
        return strings::to_utf16(std::format("{} x {}", item->width, item->length));
    }

    std::vector<PickerRow> picker_rows(park::BuildList list, std::span<const park::BuildItem> items, const park::BuildOffer* offer, const StringTable* strings, const Currency* currency, const std::map<std::string, usize, strings::LessIgnoringCase>* design_counts, std::optional<std::pair<usize, f32>> researching, park::AnimalRules animals)
    {
        std::vector<PickerRow> rows;
        std::map<std::pair<std::string, std::string>, usize> headings; // by set icon and name
        for (usize i = 0; i < items.size(); ++i)
        {
            const park::BuildItem& item = items[i];
            const park::BuildOffer::State state = offer->state(&item);
            if (item.list != list || state == park::BuildOffer::State::Hidden || !park::sold(&item, animals))
                continue;
            PickerRow row;
            row.name = name_of(strings, item.name_text, item.symbol);
            row.key = item.symbol;
            row.icon = item.icon;
            row.item = i;
            switch (item.kind)
            {
                case park::BuildKind::TrackedRide:
                    row.size = std::u16string(strings->get(kCustomTrack));
                    if (const auto designs = design_counts->find(item.symbol); designs != design_counts->end())
                    {
                        std::u16string available(strings->get(kDesignsAvailable));
                        if (const auto at = available.find(kNumber); at != std::u16string::npos)
                            available.replace(at, kNumber.size(), strings::to_utf16(std::to_string(designs->second)));
                        row.size = std::move(available);
                    }
                    break;
                case park::BuildKind::FlatRide:
                    row.size = std::u16string(strings->get(kPlaceAttraction));
                    break;
                case park::BuildKind::Shop:
                case park::BuildKind::Scenery:
                case park::BuildKind::Shelter:
                    row.size = placement_text(&item, strings);
                    break;
                case park::BuildKind::EnclosureFence:
                    row.rank = static_cast<i32>(item.strength * kStrengthRank);
                    break;
                case park::BuildKind::AnimalToy:
                    break;
                case park::BuildKind::PoolSquare:
                case park::BuildKind::PoolExtra:
                case park::BuildKind::PoolRoom:
                    row.rank = item.price.value; // Taking up first, then tiles, then water from the shallowest
                    break;
                case park::BuildKind::Animal:
                    row.key = item.name_text; // Its species' four share the symbol
                    row.size = std::u16string(strings->get(kRarity)) + u' ' + std::u16string(strings->get(rarity_text(item.rarity)));
                    if (animals.rescued)
                        row.name += u' ' + std::u16string(strings->get(kRescued));
                    break;
            }
            if (item.price > units::Money { })
                row.price = money_text(currency, item.price);
            row.cost = item.price;
            row.style = item.style;
            row.addon = item.addon;
            row.kind = object_filter(&item);
            if (state == park::BuildOffer::State::Locked)
            {
                row.locked = true;
                if (researching && researching->first == i)
                    row.progress = researching->second;
                row.size = std::u16string(strings->get(row.progress ? kUnderWay : kLocked));
            }
            if (item.addon >= 1 && item.addon <= kBadges)
                row.badge = std::string(kBadgePrefix) + std::to_string(item.addon - 1);

            // Enclosure items sit under the heading of their part, in the parts' order.
            std::string group_icon = item.group_icon;
            std::string group_text = item.group_text;
            i32 heading_rank = 0;
            for (usize p = 0; p < kEnclosureParts.size(); ++p)
            {
                if (kEnclosureParts[p].part == item.part)
                {
                    group_icon = kEnclosureParts[p].icon;
                    group_text = kEnclosureParts[p].text;
                    heading_rank = static_cast<i32>(p);
                }
            }
            if (group_icon.empty() && group_text.empty())
            {
                rows.push_back(std::move(row));
                continue;
            }
            const auto key = std::pair { group_icon, group_text };
            auto at = headings.find(key);
            if (at == headings.end())
            {
                PickerRow heading;
                heading.name = name_of(strings, group_text, group_icon);
                heading.key = group_text.empty() ? group_icon : group_text;
                heading.icon = group_icon;
                heading.item = i;
                heading.rank = heading_rank;
                if (item.kind == park::BuildKind::Animal)
                {
                    heading.name += fence_note(&item, items, offer, strings);
                    heading.size = shelter_note(&item, items, strings);
                }
                at = headings.emplace(key, rows.size()).first;
                rows.push_back(std::move(heading));
            }
            rows[at->second].children.push_back(std::move(row));
        }
        sort_rows(&rows);
        return rows;
    }

} // namespace rct3::ui::screens::build
