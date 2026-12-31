// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the park's build menus offer: every ride, shop and piece of scenery the install holds, with what
// the lists that open from the tool row show of it, and the list it belongs in.
//
// Where they come from: each theme folder below "Style" has one overlay named "Style" that holds the
// theme's flat rides, shops, facilities and scenery; each folder below "Tracks/Coasters" and
// "Tracks/TrackedRides" holds one ride with a track. A ride folder has a single overlay; folders full of
// overlays hold track pieces instead and are passed over, unless one of their overlays is named after the
// folder.
//
// Which list an item goes in follows from a number it carries: the attraction kind for rides and shops,
// the item category for scenery. Scenery without an icon is never listed, and items flagged as billboards
// go in the billboard list besides their own.
//
// The pool list comes from the pool type's overlay, "Pool/Default/Default_Stub": tools for laying its
// squares, water at each depth and paved tiles, and for taking them up again.
//
// The enclosure and animal lists come from their own folders: "Enclosures" holds the kinds of enclosure
// fence and the animal shelters, "WildAnimals" the species and the toys. Each species gives one item per
// animal a park can buy: adult male and female, young male and female.
#pragma once

#include "core/types.hpp"
#include "ovl/animal/items.hpp"
#include "ovl/animal/species.hpp"
#include "ovl/overlay.hpp"
#include "save/model/park.hpp"
#include "strings/ascii.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::park
{

    /// The lists the build menus open.
    enum class BuildList : u8
    {
        // Rides
        Coasters,
        JuniorRides,
        ThrillRides,
        WaterRides,
        GentleRides,
        TransportRides,
        OtherRides,
        PoolRides,
        Enclosures, ///< Fences, shelters and toys for animal enclosures
        Animals,
        Pools, ///< Swimming pools: the tools laying their squares
        // Shops
        FoodShops,
        DrinkShops,
        Stalls,
        Facilities,
        // Scenery
        Trees,
        Fences,
        Walls,
        PathExtras,
        Props,
        ParkEntrances,
        RideEvents,
        Fireworks,
        GroundSurfaces,
        Billboards,
        RideDoors, ///< In no menu: the entrances and exits a ride's doors may take
    };

    /// The list of a ride by its attraction kind; nothing for kinds the rides menu leaves out.
    [[nodiscard]] std::optional<BuildList> ride_list(u32 kind) noexcept;
    /// The list of a shop or facility by its attraction kind; nothing for kinds the shops menu leaves out.
    [[nodiscard]] std::optional<BuildList> shop_list(u32 kind) noexcept;
    /// The attraction kind of the special attraction (a toilet, a cash machine and the like) named `name` in the
    /// overlay `file`; nothing when the file has no such attraction.
    [[nodiscard]] std::optional<u32> special_attraction_kind(const std::filesystem::path* file, std::string_view name);
    /// The list of a piece of scenery by its item category; nothing for categories no list shows.
    [[nodiscard]] std::optional<BuildList> scenery_list(u32 category) noexcept;

    /// Item flag of scenery that also goes in the billboard list.
    inline constexpr u32 kBillboardFlag = 1u << 25;

    enum class BuildKind : u8
    {
        TrackedRide, ///< Built piece by piece
        FlatRide,    ///< Placed whole: rides without a track and the attractions that stand alone
        Shop,
        Scenery,
        EnclosureFence, ///< Drawn round an area to make an enclosure
        Shelter,        ///< A scenery item placed inside an enclosure for its animals
        AnimalToy,      ///< Put inside an enclosure for the animals to play with
        Animal,         ///< One animal of a species, bought into an enclosure
        PoolSquare,     ///< A tool laying squares of a pool, or taking them up (park/pools/pools.hpp)
        PoolExtra,      ///< A scenery item put in a pool, against a side of one of its squares
        PoolRoom,       ///< A changing room, built beside a paved square of a pool
    };

    /// The symbols of the pool list's tools: water at each depth, paved tiles, and taking squares up. They are
    /// the keys of the texts that name them.
    inline constexpr std::array<std::string_view, 3> kPoolWater { "Pool_DepthShallow", "Pool_DepthNormal", "Pool_DepthDeep" };
    inline constexpr std::string_view kPoolTiles = "Pool_PlaceTiles";
    inline constexpr std::string_view kPoolDelete = "Pool_DeleteArea";
    /// The tool laying spa pools, listed with the extras.
    inline constexpr std::string_view kPoolJacuzzi = "SceneryItem_Jacuzzi";
    /// The tool laying high diving boards, listed with the extras.
    inline constexpr std::string_view kPoolHighDive = "SegmentTypeHighDive";
    /// The tool laying spiral staircases, listed with the paths. These three are named as the piece they are built from.
    inline constexpr std::string_view kPoolStairs = "SegmentTypeSpiralStairs";
    /// The tools of the pool panel's paths page: flat paths, laid along an L from where the drag began, and a
    /// slope or stairs on one square.
    inline constexpr std::string_view kPoolPath = "PoolPath";
    inline constexpr std::string_view kPoolPathSlope = "PoolPathSlope";
    inline constexpr std::string_view kPoolPathStairs = "PoolPathStairs";
    /// The overlay of the pool type, whose pieces pools are built of.
    inline constexpr std::string_view kPoolOverlay = "Pool/Default/Default_Stub";

    /// The symbol of the enclosure list's delete tool, listed first among the fences: it takes tiles out of
    /// enclosures as a fence puts them in.
    inline constexpr std::string_view kEnclosureDelete = "EnclosureDelete";

    /// The parts of the enclosure list, in the order it shows them.
    enum class EnclosurePart : u8
    {
        None, ///< Items of other lists
        Fences,
        Shelters,
        Toys,
    };

    struct BuildItem
    {
        units::Money price;  ///< Zero for rides with a track
        units::Money refund; ///< Enclosure fences: what taking a length down pays back; below 0
        /// Stalls: what a new one sells, each a carried item's name and the price it starts at, in hundredths;
        /// empty when the stall's overlay does not give them.
        struct Goods
        {
            std::string item;
            i32 price = 0;
        };
        std::vector<Goods> goods;
        /// Pool tools: the pool type's price list (ovl::PoolType::prices), what their squares cost.
        std::vector<i32> pool_prices { };
        std::vector<std::string> prey { }; ///< Animals: the own names of the species they hunt, in any case
        std::string symbol;                ///< Without its tag
        std::string overlay;               ///< Relative to the install, '/' separated, without ".common.ovl"
        /// Rides and shops: the scenery item they are placed as. Shelters: their keeper's hut. Animal toys: the shape they
        /// are drawn with.
        std::string scenery;
        /// Rides placed whole or built along a track: the scenery items of their entrance and exit, and the
        /// overlay they are in: their own theme's, else the plain theme's; empty when neither has one.
        std::string entrance, exit, door_overlay;
        std::string entrance_icon, exit_icon; ///< Skins of those doors; empty when they have none
        /// Rides: the fence new ones take, as their theme's overlay names it, and the overlay that holds it;
        /// the plain theme's for rides of no theme, empty when neither names one.
        std::string fence, fence_overlay;
        std::string name_text;        ///< String key
        std::string description_text; ///< String key; empty when there is none
        std::string icon;             ///< Skin
        /// Scenery shown together under one heading, such as the pieces of a building set; empty otherwise.
        std::string group_icon;
        std::string group_text;
        /// The theme the item belongs to, as the theme's overlay names it: its name for skins ("Space") and its
        /// title shown to the player ("Sci-fi"). Empty for items of no theme; its number is style_index.
        std::string style;
        std::string style_title;
        /// Animals: the symbol of the shelter their species needs, in any case; empty for other items.
        std::string needs;
        /// Animals: their species' own name as its data spells it, which the string keys of its facts start with.
        std::string species_name;
        std::string pool_extra { }; ///< Pool extras: the words of their setting, read by park::pools::pool_extra_fit
        /// The item's footprint in tiles; zero for rides with a track.
        u32 width = 0;
        u32 length = 0;
        u32 addon = 0; ///< 0 for the base game, else the expansion it came with
        /// The kind of attraction (ride_list's `kind`) or the scenery category (scenery_list's) that put the
        /// item in its list; 0 for others.
        u32 type = 0;
        /// Enclosure fences: how strong they are. Animals: the least strength of fence that holds them.
        f32 strength = 0;
        f32 wear = 0;   ///< Animal toys: of their condition, from 1 to 0, that each use takes
        f32 rarity = 0; ///< Animals: from 0, common, to 1, endangered
        /// The theme's number, as its overlay numbers it; none for items of no theme. Overlays that add to a theme
        /// give only this.
        std::optional<i32> style_index { };
        ovl::animal::SpeciesCare care { };                   ///< Animals: what keeps their species well
        std::optional<ovl::animal::AnimalBreeding> breeding; ///< Animals: how their species breeds
        u16 placement = 0;                                   ///< How the item sits on the grid; zero for rides with a track
        BuildList list = BuildList::Props;
        BuildKind kind = BuildKind::Scenery;
        bool water_only = false; ///< Stands only on water
        EnclosurePart part = EnclosurePart::None;
        /// Animals: which of its species' four it is, by age and sex.
        ovl::animal::AnimalAge age = ovl::animal::AnimalAge::AdultMale;
        /// Shops: whether placed as a stall, as against a special attraction such as a toilet.
        bool stall = false;
        bool names_category = false; ///< Scenery: names a research category, which keeps it out of research
        ovl::animal::ToyFit fit { }; ///< Animal toys: the animals they are for
        /// Animals: how dangerous each of their species' animals is to people, in ovl::animal::AnimalAge's order.
        std::array<u8, 4> danger { };
    };

    /// Names the theme of each item that has only its number, after another item of that number.
    void name_styles(std::vector<BuildItem>* items);

    /// Adds the items `overlay` offers. `path` is where it lies, in BuildItem::overlay's form.
    void add_build_items(const ovl::Overlay* overlay, std::string_view path, std::vector<BuildItem>* items);

    /// Reads every item the install under `root` offers, in no particular order. Overlays that cannot be
    /// read are skipped.
    [[nodiscard]] std::vector<BuildItem> read_build_catalogue(const std::filesystem::path* root);

    /// Whether research invents `item`: scenery of a kind put up for its looks (trees to animatronics, entrances
    /// and exits, ride events, path extras, building parts and effects) that has a price and names no research
    /// category. In a sandbox park file every such item is marked invented and no other scenery is.
    [[nodiscard]] bool researchable(const BuildItem* item) noexcept;

    /// Which animals a park sells, as its scenario sets: grown ones, young ones, and whether every one bought is
    /// a rescued animal, which comes in poor health. A park saved before zoos came sells both ages.
    struct AnimalRules
    {
        bool adults = true;
        bool young = true;
        bool rescued = false;
    };

    /// Whether a park under `rules` sells the animal `item`: an animal of an age it allows. Every other item it may.
    [[nodiscard]] bool sold(const BuildItem* item, AnimalRules rules) noexcept;

    /// Which items a park lets the player build, by what it records of each: those it has made available
    /// and invented, and does not hide, and the animal species it has unlocked. Attractions it has made
    /// available and not hidden but not invented yet are locked: research may invent them. Scenery goes by its
    /// kind: researchable scenery is offered once made available and invented, and locked while only made
    /// available; other scenery is offered when made available. A park that records nothing lets every item be
    /// built, and one that records no species every animal. Enclosure fences, shelters and toys are always
    /// offered: parks list them without saying whether they may be built. So are the pool tools, which no park
    /// lists.
    class BuildOffer
    {
    public:
        /// What the park lets the player do with an item, from least to most.
        enum class State : u8
        {
            Hidden, ///< Not part of this park
            Locked, ///< To be invented first
            Offered,
        };

        BuildOffer() = default;
        explicit BuildOffer(const save::model::RequiredContent* content);

        /// Whether the park says anything about which items it offers.
        [[nodiscard]] bool known() const noexcept
        {
            return known_;
        }
        [[nodiscard]] State state(const BuildItem* item) const;
        [[nodiscard]] bool offers(const BuildItem* item) const
        {
            return state(item) == State::Offered;
        }
        /// Whether the path or queue style `name` may be laid: one the park has made available and invented, or
        /// only made available when the style `names_category` (the plain path and queue, which research
        /// never invents). Styles the park does not list may be laid.
        [[nodiscard]] bool offers_path(std::string_view name, bool names_category) const;
        /// What the stall kind `stall` may sell here: its goods but those the park has still to invent.
        [[nodiscard]] std::vector<BuildItem::Goods> goods(const BuildItem* stall) const;
        /// Hides every ride, shop and animal but those of `list`, as the coaster designer offers coasters only.
        void offer_rides_of(BuildList list)
        {
            rides_of_ = list;
        }

    private:
        struct Flags
        {
            bool available = false;
            bool invented = false;
        };
        bool known_ = false;
        bool species_known_ = false;
        std::optional<BuildList> rides_of_ { };
        std::map<std::string, State> listed_; // By "overlay|symbol", in lower case
        /// Of scenery and of path and queue styles (by "|name"), the park's flags: other entries can share a scenery
        /// item's name, such as a stall's.
        std::map<std::string, Flags, std::less<>> flags_;
        std::set<std::string, strings::LessIgnoringCase> uninvented_goods_; ///< Carried items left to research, as `Burger:cid`
    };

} // namespace rct3::park
