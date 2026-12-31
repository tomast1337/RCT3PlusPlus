// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the info panel shows about an attraction: which tabs it has, where each sits on the ring, and the
// lines of each tab's content, written from the attraction's saved state. Every kind of attraction has the
// view, finances, thoughts, open-or-close and customers tabs; rides add vehicles, test results, operating
// mode and maintenance, tracked rides construction and graphs, and stalls their items and extras.
//
// The open-or-close tab has no page: it offers the states the attraction can be put in, and the construction
// tab acts at once instead, asking for the construction window. A page shows a value the save does not hold
// as missing rather than make one up; what the player can change in the save (the price, waits, inspections
// and colours) comes as the page's controls.
#pragma once

#include "core/types.hpp"
#include "park/carried_goods.hpp"
#include "save/model/design.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "simulation/fence_wear.hpp"
#include "ui/money_text.hpp"
#include "ui/screens/info/panel.hpp"
#include "ui/string_table.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::ui::screens::info
{

    enum class AttractionKind : u8
    {
        Tracked,
        Flat,
        Facility, ///< Toilets, cash machines and the like
        Stall,
        Gallery, ///< A viewing gallery, which looks after the fence of the enclosure it looks into
    };

    enum class AttractionTab : u8
    {
        View,
        Finances,
        Thoughts,
        State, ///< Open, closed or testing
        Customers,
        Vehicles,
        Tests,
        Mode,
        Maintenance,
        Construction,
        Graphs,
        Items,
        Extras,
    };

    /// The tabs saved messages name by number for their subject to open at, at their number. Two name the items:
    /// a stall's, and a pool changing room's.
    inline constexpr std::array<AttractionTab, 12> kMessageTabs {
        AttractionTab::View, AttractionTab::Vehicles, AttractionTab::Tests, AttractionTab::Finances, AttractionTab::Items, AttractionTab::Extras, AttractionTab::Mode, AttractionTab::Graphs, AttractionTab::Maintenance, AttractionTab::Customers, AttractionTab::Thoughts, AttractionTab::Items,
    };

    /// The tab a message's number names, if any.
    [[nodiscard]] constexpr std::optional<AttractionTab> message_tab(i32 panel)
    {
        return panel >= 0 && static_cast<usize>(panel) < kMessageTabs.size() ? std::optional(kMessageTabs[static_cast<usize>(panel)]) : std::nullopt;
    }

    /// The number a message names `tab` by.
    [[nodiscard]] constexpr i32 message_panel(AttractionTab tab)
    {
        return static_cast<i32>(std::ranges::find(kMessageTabs, tab) - kMessageTabs.begin());
    }

    struct AttractionTabInfo
    {
        AttractionTab tab = AttractionTab::View;
        i32 slot = 0;          ///< Its place on the ring
        std::string_view icon; ///< Skin
        std::string_view help; ///< String key
        bool action = false;   ///< Does something at once instead of opening a page
    };

    /// The tabs of an attraction of `kind` in the state `state`, in the order of their slots.
    [[nodiscard]] std::vector<AttractionTabInfo> attraction_tabs(AttractionKind kind, save::model::AttractionState state);

    [[nodiscard]] AttractionKind attraction_kind(const save::model::Ride* ride);

    /// The attraction's name as the player sees it: the name they gave it, a named string, or the name of its
    /// kind and its number.
    [[nodiscard]] std::u16string attraction_name(const save::model::AttractionCommon* attraction, const StringTable* strings);

    /// Whether an attraction's status tells of a breakdown. A viewing gallery's never does, even when its save
    /// holds one: the game shows it open.
    enum class Breakdowns : u8
    {
        Shown,
        Hidden,
    };

    /// Open, testing, closed or broken down, in words.
    [[nodiscard]] std::u16string attraction_status(const save::model::AttractionCommon* attraction, const StringTable* strings, Breakdowns breakdowns);

    /// How many whole years before `now` an attraction built at `built` was, in words; both as GameClock::time.
    [[nodiscard]] std::u16string age_text(f32 now, units::Seconds built, const StringTable* strings);

    /// The text key naming how a ride has broken down; empty past the kinds known.
    [[nodiscard]] std::string_view breakdown_key(save::model::BreakdownKind kind);

    /// The word for a rating of `value` (excitement, intensity or nausea): low, medium, high and so on.
    [[nodiscard]] std::u16string rating_word(f32 value, const StringTable* strings);

    enum class DistanceUnits : u8
    {
        Metric,   ///< km/h and metres
        Imperial, ///< mph and feet
        SI,       ///< m/s and metres
    };

    /// `metres` as a whole number of metres, or of feet in imperial units.
    [[nodiscard]] std::u16string distance_text(f32 metres, DistanceUnits units);

    /// How the player asked to see amounts and distances, and the windows that show them.
    struct InfoUnits
    {
        Currency currency;
        DistanceUnits distance = DistanceUnits::Metric;
        bool original_finances = false; ///< The finances window as the original laid it out (see FinancePage)
    };

    /// The attraction a page is written about: its common part, and the ride or the stall it is.
    /// What the running park knows of a ride now: seats a train (or a go) has, guests in its queue, riders an
    /// hour (0 before it has measured).
    struct RideFlow
    {
        u32 seats = 0;
        usize queued = 0;
        f32 per_hour = 0;
        usize riding = 0; ///< On it now
    };

    /// What a running attraction has taken since the park was loaded, and how fast it takes it an hour.
    struct Takings
    {
        units::Money income { };
        i64 customers = 0;
        units::Money income_per_hour { };
        f32 customers_per_hour = 0;
    };

    /// How many trains and cars a tracked ride may be given.
    struct TrainLimits
    {
        i32 fewest_cars = 1;
        i32 most_cars = 1;
        i32 usual_cars = 1; ///< What a new ride's trains have
        i32 most_trains = 1;
    };

    /// The graph's series, as AttractionFacts::graph_series has them: speed alone at first.
    inline constexpr u8 kSpeedOnly = 1;

    struct AttractionFacts
    {
        const save::model::AttractionCommon* common = nullptr;
        const save::model::Ride* ride = nullptr;
        const save::model::Stall* stall = nullptr;
        /// The colours it is painted in, one for each pot it offers; none when it cannot be painted.
        std::vector<usize> colours { };
        /// While the park runs; the pages show these over what the save kept.
        std::optional<RideFlow> flow { };
        std::optional<Takings> takings { };
        /// The park's calendar now, as GameClock::time, to tell its age by.
        std::optional<f32> now { };
        /// The park's guests, to tell how many the ride suits and how many like it best.
        std::span<const save::model::Guest> guests { };
        /// Of a ride, whether signs stand over its queues.
        std::optional<bool> queue_signs { };
        /// The id of the fence, entrance or exit button whose panel of looks is open beside the window, held down.
        std::optional<i32> held_control { };
        /// Of a flat ride, whether it has rider seats the view can look out from.
        bool seats = false;
        /// Of a show ride, what it puts on.
        const save::model::RideShow* show = nullptr;
        /// Of a tracked ride, whether its track has a station, which its entrance and exit stand beside; of a flat
        /// ride, whether it is placed.
        std::optional<bool> station { };
        /// Of a pool ride, which has no entrance or exit: its stations join a pool complex's paving.
        bool pool_ride = false;
        /// Of a tracked ride, whether it is rated without a measured lap, so has only basic results.
        bool rated_without_lap = false;
        /// Of a tracked ride whose trains can still be changed, how far.
        std::optional<TrainLimits> trains { };
        /// Of a tracked ride, whether its kind of train is a single car, so it is set by how many cars it runs.
        bool single_car = false;
        /// Of a tracked ride, whether its kind runs no cars at all (guests walk it), so it takes any number.
        bool carless = false;
        /// String key: why it was last not opened, tested or edited. Shown on its view and state pages.
        std::string_view refusal { };
        /// Of a ride, the tunes it may play, and which it plays: 0 for none, k for music[k - 1].
        std::span<const std::u16string> music { };
        usize tune = 0;
        /// Of a tracked ride whose trains can still be changed, whether its kind runs other kinds of train.
        bool other_cars = false;
        /// Of a tracked ride, whether its track is greased.
        bool low_friction = false;
        /// Of a tracked ride, whether a cheat lets its lift and launch speeds go past their usual range.
        bool any_speed = false;
        /// Of a tracked ride, the operating modes its kind lets the player pick, as park::track::TrackRules::modes.
        u32 modes = 0;
        /// Which of the graph's series show, a bit each: speed, altitude, vertical and lateral forces.
        u8 graph_series = kSpeedOnly;
        /// Of a running ride, how many graph samples its first train is from the end of its lap.
        std::optional<usize> lap_to_go { };
        /// Of a stall, the carried items its kind may sell, by symbol as `Burger:cid`; of a custom stall, those of the
        /// kind it sells as.
        std::vector<std::string> offers { };
        /// Of a custom stall, whose own kind sells nothing: the kinds of stall it may sell as, and which it sells as;
        /// empty for other stalls.
        struct StallKind
        {
            std::string_view name_key { };
            std::string_view symbol { }; ///< Shown when the name key has no text
        };
        std::vector<StallKind> stall_kinds { };
        std::optional<usize> sells_as { };
        /// The carried items and extras the install has, for their names, pictures and extras.
        std::span<const park::CarriedKind> carried { };
        std::span<const park::CarriedKind> carried_extras { };
        /// The park charges for entry only, so its rides let guests on free.
        bool free_rides = false;
        /// Of a viewing gallery onto an enclosure, the care of the enclosure's fence and how whole it is.
        struct Fence
        {
            simulation::FenceCare care { };
            units::Share condition { 1 };
        };
        std::optional<Fence> fence { };
    };

    struct GuestsSuited
    {
        usize suited = 0; ///< Whose preferred intensity takes in the ride's
        usize in_park = 0;
    };

    /// How many of the guests in the park like rides of `intensity` (as saved, about 0 to 10).
    [[nodiscard]] GuestsSuited guests_suited(f32 intensity, std::span<const save::model::Guest> guests);

    /// Ids of the controls on an attraction's pages (InfoControl::id).
    enum class AttractionControl : u16
    {
        Price,          ///< A ride's admission, in hundredths
        Colours,        ///< Its pots
        MinWaitOn,      ///< Whether the trains wait at least a while
        MinWait,        ///< Seconds
        MaxWaitOn,      ///< Whether they leave after a while at most
        MaxWait,        ///< Seconds
        Inspection,     ///< The interval's place in the list
        WaitFor,        ///< The load the trains wait for, its place in the list
        QueueSigns,     ///< Whether signs stand over a ride's queues
        Circuits,       ///< Times a flat ride runs round each go
        ShowTrick,      ///< The trick at the show's picked place, by place in show_offers; a new place's adds one
        ShowDelete,     ///< Takes the trick at the picked place out of the show
        Entrance,       ///< Opens the looks of a ride's entrance beside its window, and places one
        Exit,           ///< And its exit
        Trains,         ///< How many trains a tracked ride runs
        Cars,           ///< Cars in each of its trains
        Name,           ///< Its new name, as typed
        Music,          ///< The tune it plays, as AttractionFacts::tune
        Demolish,       ///< Pulls it down
        SaveDesign,     ///< Keeps a tracked ride's design
        Fence,          ///< Opens the looks its fence may take beside the window, to pick from
        Locate,         ///< Brings the view round to it
        RideCam,        ///< Rides along in its cars
        Mode,           ///< The operating mode, its place in the list
        BlockSection,   ///< Whether trains keep a block apart
        SyncStations,   ///< Whether trains leave with those at stations beside
        LeaveOnArrival, ///< Whether a train leaves when another comes into the station
        LowFriction,    ///< Whether the track is greased
        LaunchSpeed,    ///< In hundredths of the player's speed unit
        LiftSpeed,      ///< Likewise
        SpeedSeries,    ///< Whether the graph shows the speed
        AltitudeSeries, ///< Its height
        VerticalSeries, ///< Its vertical forces
        LateralSeries,  ///< Its lateral forces
        CarKind,        ///< Moves a tracked ride on to the next kind of train it may run
        Mechanic,       ///< Calls a mechanic to it
        SceneryPick,    ///< Picks scenery to keep with a tracked ride's design
        SceneryClear,   ///< Forgets the scenery picked
        SyncStalls,     ///< Whether a stall's menu changes go to every stall of its kind
        JoinPool,       ///< Opens the pool complex's path tool, to join a pool ride's station to its paving
        SellsAs,        ///< The kind of stall a custom stall sells as: 0 none, k for AttractionFacts::stall_kinds[k - 1]
        NoFence,        ///< Takes a ride's fence away
        CarColours,     ///< A tracked ride's cars' pots
        TunnelLights,   ///< The pot of the lights in a tracked ride's tunnels
        PaintAll,       ///< Paints all of a tracked ride's track in the colours its pots show
        /// Whether a ride sends its trains or riders off by an interval
        DepartureIntervalOn,
        /// Seconds
        DepartureInterval,
        /// Families of a stall's controls, one for each of its items, offers or extras: the first's id, the next's
        /// one more, and so on, up to kMostListed.
        ItemPrice = 64,   ///< An item's price
        ItemRemove = 96,  ///< Takes an item off the menu
        ItemAdd = 128,    ///< Puts one of AttractionFacts::offers on it, by place there
        ExtraLevel = 160, ///< How much of an extra goes on, by place in the setting list
        ItemMove = 192,   ///< Moves an item to another place on the menu, the place as the value
        ItemExtras = 224, ///< Which of an item's extras go on it, a bit each in its own order
        ItemName = 256,   ///< An item's new name, as typed
        ItemColour = 288, ///< An item's colour
    };
    inline constexpr usize kMostListed = 32;

    /// The tricks the player may put in `show`, by place in its tricks: not the first, which the performers do
    /// between shows, nor hidden ones, nor ones not yet offered or researched.
    [[nodiscard]] std::vector<u32> show_offers(const save::model::RideShow* show);

    /// The operating modes the mode page lists for a ride of a kind that allows `modes` (a bit each), lowest first:
    /// those, and the ride's own mode `now` among them when its kind does not allow it.
    [[nodiscard]] std::vector<save::model::OperatingMode> mode_offers(u32 modes, save::model::OperatingMode now);

    /// The id of `control` on a page, and of the control for item `item` in a family.
    [[nodiscard]] constexpr i32 control_id(AttractionControl control, usize item = 0)
    {
        return static_cast<i32>(control) + static_cast<i32>(item);
    }

    /// Which item of `family` the control `id` is for; none when it is not of that family.
    [[nodiscard]] constexpr std::optional<usize> listed(i32 id, AttractionControl family)
    {
        const i32 item = id - static_cast<i32>(family);
        return item >= 0 && std::cmp_less(item, kMostListed) ? std::optional(static_cast<usize>(item)) : std::nullopt;
    }

    /// The text shown for a value the save does not hold.
    inline constexpr std::u16string_view kMissingValue = u"?";

    /// Most waiting time the operating mode page offers, and the step it goes in (seconds).
    inline constexpr i32 kMostWait = 250;
    inline constexpr i32 kWaitStep = 5;
    /// Most times round a flat ride can be set to run each go.
    inline constexpr i32 kMostCircuits = 10;
    /// Most letters in an attraction's name, and how wide its box and its tune's list are.
    inline constexpr i32 kLongestAttractionName = 80;
    inline constexpr f32 kNameWidth = 180;
    /// Most admission price, for rides and for other attractions and items, and its step (hundredths).
    inline constexpr i32 kMostRidePrice = 2000;
    inline constexpr i32 kMostPrice = 1000;
    inline constexpr i32 kPriceStep = 10;
    /// A stall item's price goes up to the most a ride's admission does, in smaller steps.
    inline constexpr i32 kItemPriceStep = 5;
    /// The size of a stall's menu on its items page: our own width, and all the strip's height.
    inline constexpr f32 kMenuWidth = 380;
    inline constexpr f32 kMenuHeight = info_panel::kStripHeight - info_panel::kBodyTop - info_panel::kBodyBottom;

    /// Speeds as the player reads them: so many of their unit to a metre a second, and the unit after a number.
    [[nodiscard]] f32 speed_scale(DistanceUnits units);
    [[nodiscard]] std::u16string_view speed_unit(DistanceUnits units);

    /// The page of `tab`, at `section` when the page has several.
    /// Where on `ride`'s graph to mark its first train, `lap_to_go` samples from the end of its lap, as
    /// InfoPage::graph_now; none before the part of its lap the graph keeps.
    [[nodiscard]] std::optional<f32> graph_marker(const save::model::Ride* ride, std::optional<usize> lap_to_go);

    [[nodiscard]] InfoPage attraction_page(AttractionTab tab, const AttractionFacts* facts, const StringTable* strings, const InfoUnits* units, usize section = 0);

    /// The latest of the thoughts `all` on `page`, newest first, as many as it has room for, each with its mood's face
    /// and, when it is one of `guests`', the name of the guest who had it.
    /// Of `stall`'s, one about an item it sells names the item, named as among `kinds`; the rest name the page.
    void add_thoughts(InfoPage* page, std::span<const save::model::ThoughtEntry> all, std::span<const save::model::Guest> guests, const StringTable* strings, const save::model::Stall* stall = nullptr, std::span<const park::CarriedKind> kinds = { });

    /// What a saved design's browser says of it, worded as a ride's results are: the ground it covers, its
    /// price, its ratings when it was rated and its test results when it was tested.
    [[nodiscard]] std::vector<InfoLine> design_lines(const save::model::DesignSummary* design, const StringTable* strings, const InfoUnits* units);

    /// A state the open-or-close tab offers.
    struct StateChoice
    {
        save::model::AttractionState state = save::model::AttractionState::Open;
        std::string_view icon;          ///< Skin
        std::string_view disabled_icon; ///< Skin when the attraction cannot be put in it
        std::string_view help;          ///< String key
    };

    /// The states an attraction of `kind` can be put in: open and closed, and testing for rides that are
    /// `tested` (some tracked rides open without a test run, and offer none).
    [[nodiscard]] std::vector<StateChoice> state_choices(AttractionKind kind, bool tested = true);

} // namespace rct3::ui::screens::info
