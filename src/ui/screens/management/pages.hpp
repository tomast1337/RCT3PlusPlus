// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the park's management windows show: for each window its icon, name, size and tabs, and the page of each
// tab written from the park as it stands (its saved model, its running state, its people and its attractions).
//
// Nothing is made up. A value the park does not keep, or that only the simulation would work out, shows as a
// dash; a page whose content needs what is not built yet says so in its note.
#pragma once

#include "core/types.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "simulation/objectives.hpp"
#include "simulation/park/campaigns.hpp"
#include "simulation/park/state.hpp"
#include "simulation/research.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/management/window.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/string_table.hpp"
#include "units/units.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::management
{

    /// The management windows, in the order the menu offers them from its button outwards, most used first.
    enum class ManagementTopic : u8
    {
        ParkOperations,
        Finances,
        Staff,
        Guests,
        Attractions,
        Objectives,
        Research,
        Challenges,
        Count_,
    };
    inline constexpr usize kManagementTopicCount = static_cast<usize>(ManagementTopic::Count_);

    /// The window the management menu's `item` opens; none for other items.
    [[nodiscard]] std::optional<ManagementTopic> management_topic(park_view::ToolItem item);

    struct ManagementLayout
    {
        std::string_view icon;  ///< Skin in the frame's corner: the menu item's
        std::string_view title; ///< String key
        f32 width = 0;          ///< With the frame
        f32 height = 0;
    };

    [[nodiscard]] ManagementLayout management_layout(ManagementTopic topic);

    /// The tabs of `topic`'s window, with their names.
    [[nodiscard]] std::vector<ManagementTab> management_tabs(ManagementTopic topic, const StringTable* strings, const info::InfoUnits* units);

    /// What the running park shows of a worker that their save does not hold: the colours they are drawn in
    /// (upper then lower clothes), the tiles of their patrol area (0 for none, the whole park) and whether the
    /// player is painting it.
    struct StaffLook
    {
        std::array<u8, 2> colours { };
        usize patrol_tiles = 0;
        bool painting_patrol = false;
    };

    /// What an attraction has taken since the park was opened, which its saved totals do not hold yet.
    struct AttractionTakings
    {
        units::Money income { };
        i64 customers = 0;
    };

    /// A pool complex as the attractions window's pools tab lists it, by the first of its changing rooms: the way
    /// into the window that runs the complex.
    struct ListedPool
    {
        std::u16string name; ///< Empty for the default, which shows `number`
        i32 number = 1;
        bool open = false;
        i64 people = 0;                ///< In the complex now
        AttractionTakings takings { }; ///< Of all its rooms
        usize room = 0;                ///< Its first room's place among the park's changing rooms
    };

    /// A zoo animal as the attractions window's animals tab lists it.
    struct ListedAnimal
    {
        std::u16string name;
        std::string_view doing;   ///< String key, as its window words it
        std::string_view species; ///< Its species, as species_name takes it
        units::Share health { };
        bool pregnant = false;
        u32 entity = 0; ///< Opens its window
    };

    /// The campaign the player is setting up on the park window's campaigns tab: its kind, its weeks, and for
    /// attraction vouchers the ride's place in the park's rides.
    struct CampaignSetup
    {
        save::model::CampaignKind kind = save::model::CampaignKind::ParkVouchers;
        i32 weeks = 4; ///< Chosen by eye: a month
        usize ride = 0;
    };

    /// What the pages are written from. Any of it may be missing; its values then show as dashes.
    struct ManagementFacts
    {
        const save::model::ParkModel* park = nullptr; ///< As saved
        const simulation::park::ParkState* state = nullptr;
        const save::model::PeopleModel* people = nullptr;
        const save::model::RideModel* rides = nullptr;
        u32 broken_items = 0;                               ///< Path items vandals have broken
        units::Money replace_cost { };                      ///< To replace them all at once
        std::span<const simulation::GoalReading> goals { }; ///< By place in the park's goals, as last checked
        bool animal_houses = false;                         ///< Whether the park has any, which keepers are hired to
        std::span<const StaffLook> staff_looks { };         ///< By place in the park's staff; may be short
        f32 zero_time = 0;                                  ///< Where the park's calendar starts, for hire dates
        const simulation::Research* research = nullptr;     ///< As it runs
        /// What is left to invent, once the build lists say what each item is.
        std::optional<std::span<const simulation::ResearchItem>> research_left { };
        /// The string key of the name of a research item (simulation::ResearchItem::id); empty when unknown.
        std::function<std::string_view(u64)> research_name { };
        /// The string key of the name of an animal species, by its symbol; empty when unknown.
        std::function<std::string_view(std::string_view)> species_name { };
        /// The shown title of a theme, by the build catalogue's number for it; empty when unknown.
        std::function<std::u16string(i32)> theme_title { };
        /// How many animals of a species are in the park, by its symbol.
        std::function<i64(std::string_view)> animals_in_park { };
        /// The item picked on the research window's list of what may come next.
        std::optional<u64> research_pick { };
        /// The line the finances ledger shows in its last column (kLedgerLineControl).
        usize ledger_line = 0;
        /// What the attraction with saved id `id` (save::model::AttractionCommon::id) has taken since the park was
        /// opened; nothing when not given.
        std::function<AttractionTakings(u64)> takings { };
        std::function<std::vector<ListedPool>()> pools { };
        std::function<std::vector<ListedAnimal>()> animals { };
        CampaignSetup campaign { };
    };

    /// The park operations window's tab of marketing campaigns: those running, and one set up to start.
    inline constexpr usize kCampaignsTab = 2;
    /// Its controls: the ride attraction vouchers are for, the medium and the weeks.
    inline constexpr i32 kCampaignRideControl = 0;
    inline constexpr i32 kCampaignMediumControl = 1;
    inline constexpr i32 kCampaignWeeksControl = 2;
    /// Its buttons: one picking each kind of campaign to set up, by save::model::CampaignKind, then the one
    /// starting it.
    inline constexpr usize kStartCampaignButton = save::model::kCampaignKinds;

    /// The kind the campaigns tab sets up: the one picked (CampaignSetup::kind), or when one of it runs already,
    /// the first kind that does not; none when every kind runs.
    [[nodiscard]] std::optional<save::model::CampaignKind> campaign_kind_shown(const ManagementFacts* facts);

    /// The campaign the campaigns tab would start, when it may start (simulation::park::may_start_campaign).
    [[nodiscard]] std::optional<simulation::park::CampaignOrder> campaign_order(const ManagementFacts* facts);

    /// The park operations window's tab of the awards won and fines received.
    inline constexpr usize kAwardsTab = 3;
    /// And its tab of how the park rating is made up.
    inline constexpr usize kRatingTab = 4;

    /// The park operations window's first page's buttons, by their place among its buttons: opening or closing
    /// the park by the place of its choice (open first), taking the view to the next of its entrances, and
    /// buying land or building rights.
    inline constexpr usize kOpenCloseParkButton = 0;
    inline constexpr usize kCentreEntranceButton = 1;
    inline constexpr usize kBuyLandButton = 2;
    inline constexpr usize kBuyRightsButton = 3;

    /// The button on the park operations window's first page that replaces every broken path item at its full
    /// price, by its place among the page's buttons. Our own: the game has no way to mend them.
    inline constexpr usize kReplaceBrokenButton = 4;

    /// The finances window's pages. Ours are on tabs in this order; the original's, which the player may ask for
    /// (InfoUnits::original_finances), are the summary and the graphs.
    enum class FinancePage : u8
    {
        Summary, ///< The money, and the ledger's last months a column each
        Ledger,  ///< Every month the park keeps, a row each
        Graphs,
        Loan,        ///< The loan, set with a bar, and the cash it leaves in the months ahead
        Attractions, ///< What each attraction has taken
    };

    /// The page on tab `tab` of the finances window, ours or the `original` layout's.
    [[nodiscard]] FinancePage finance_page(usize tab, bool original);

    /// The finances ledger's control picking the line its last column shows, by index of the summary's lines.
    inline constexpr i32 kLedgerLineControl = 0;
    /// The finances loan page's bar setting the loan, in hundredths, a simulation::park::kLoanStep at a time.
    inline constexpr i32 kLoanControl = 0;

    /// The entrance fee's spinner on the park window's first tab and the finances summary, in hundredths.
    inline constexpr i32 kEntranceFeeControl = 0;

    /// The finances ledger's button writing it out (ledger_csv), by its place among the page's buttons.
    inline constexpr usize kExportLedgerButton = 0;

    /// The finances window's summary's buttons, by their place among its buttons: borrowing a step more and
    /// repaying a step of the loan (see simulation::park::change_loan).
    inline constexpr usize kBorrowButton = 0;
    inline constexpr usize kRepayButton = 1;

    /// The research window's controls (InfoControl::id): the monthly budget, then the priority of each research
    /// area (simulation::ResearchArea) in order, from 0 to 100.
    inline constexpr i32 kResearchBudgetControl = 0;
    inline constexpr i32 kFirstPriorityControl = 1;
    /// The research budget's step and most, in hundredths. Chosen by eye: steps of 50.00, up to five times the
    /// 200.00 a month scenarios usually set aside.
    inline constexpr i32 kResearchBudgetStep = 5000;
    inline constexpr i32 kMostResearchBudget = 100000;
    /// The research window's tabs after the priorities: what has been invented and when, and what may come next.
    inline constexpr usize kInventedTab = 1;
    inline constexpr usize kComingTab = 2;
    /// The buttons under the list of what may come next: focusing research on the item picked, and ending the
    /// focus.
    inline constexpr usize kFocusButton = 0;
    inline constexpr usize kUnfocusButton = 1;
    /// Items listed of each area as what may come next. Chosen by eye: a few to pick from without a long list.
    inline constexpr usize kComingPerArea = 3;

    /// The button on each page of the attractions window that puts every listed attraction in the state of the
    /// choice picked, by its place among the page's buttons, and those states by the place of their choice.
    inline constexpr usize kOpenCloseAllButton = 0;
    inline constexpr std::array<save::model::AttractionState, 2> kOpenCloseAllStates = { save::model::AttractionState::Open, save::model::AttractionState::Closed };

    /// The page of tab `tab` of `topic`'s window.
    [[nodiscard]] ManagementPage management_page(ManagementTopic topic, usize tab, const ManagementFacts* facts, const StringTable* strings, const info::InfoUnits* units);

    /// The whole ledger as comma-separated values for a spreadsheet: a heading row, then a row a month, the oldest
    /// first, with the month's name and each line in whole units of the currency, money in above nought. Empty
    /// when the park has no ledger.
    [[nodiscard]] std::string ledger_csv(const ManagementFacts* facts, const StringTable* strings);

    /// What a table row is about: a guest, a member of staff, a ride or a stall, by its index in the park's
    /// people or attractions. Rows carry it packed in their id.
    struct ManagementRow
    {
        enum class Kind : u8
        {
            Guest,
            Staff,
            Ride,
            Stall,
            Pool,   ///< A pool complex, by ListedPool::room
            Animal, ///< A zoo animal, by ListedAnimal::entity
            None,   ///< A row about nothing that has an info panel
        };
        Kind kind = Kind::None;
        usize index = 0;

        friend bool operator==(const ManagementRow&, const ManagementRow&) = default;
    };

    /// The park's name as shown: its text when the name is a string key, else the name with each "#ME#" standing
    /// for the scenario's name; the scenario's name when the park has none.
    [[nodiscard]] std::u16string park_name(const save::model::Park* park, const StringTable* strings);

    /// What challenge `which` of `set` asks, as the box offering it tells it: its name, its description with the
    /// figure its first goal asks for written in, and its prizes.
    [[nodiscard]] std::u16string challenge_text(const save::model::ObjectiveSet* set, usize which, const StringTable* strings, const info::InfoUnits* units);

    /// Whether a challenge's prizes are told while it is offered or once they are the player's.
    enum class PrizesTold : u8
    {
        Offered,
        Won,
    };

    /// The prizes of challenge `c`: a heading, then a line each.
    [[nodiscard]] std::u16string challenge_prizes_text(const save::model::Challenge* c, PrizesTold told, const StringTable* strings, const info::InfoUnits* units);

    [[nodiscard]] usize management_row_id(ManagementRow row);
    [[nodiscard]] ManagementRow management_row(usize id);

} // namespace rct3::ui::screens::management
