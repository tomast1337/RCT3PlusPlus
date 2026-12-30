// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/management.hpp"

#include "core/types.hpp"
#include "ui/game_style.hpp"

#include <array>
#include <format>
#include <string>

namespace rct3::scene::park
{

    namespace
    {
        /// Between rewrites of an open window's page: often enough for the date and the money to follow the
        /// park.
        constexpr units::Seconds kRefresh { 1 };

        std::string window_name(ui::screens::management::ManagementTopic topic)
        {
            return std::string(ui::screens::management::management_layout(topic).title);
        }

        std::optional<ui::screens::management::ManagementWindow&> find_window(const ui::Desktop* desktop, ui::screens::management::ManagementTopic topic)
        {
            return core::maybe(dynamic_cast<ui::screens::management::ManagementWindow*>(core::as_pointer(desktop->root().find(window_name(topic)))));
        }

        /// The staff window, which keeps a list of its own rather than tabs of pages.
        std::optional<ui::screens::management::StaffRoster&> find_roster(const ui::Desktop* desktop)
        {
            return core::maybe(dynamic_cast<ui::screens::management::StaffRoster*>(core::as_pointer(desktop->root().find(window_name(ui::screens::management::ManagementTopic::Staff)))));
        }

        /// The research item of the row picked on the research window's list of what may come next.
        std::optional<u64> research_pick(const ui::screens::management::ManagementWindow* window, const ui::screens::management::ManagementFacts* facts)
        {
            const auto row = window->picked_row();
            if (!row || facts->park == nullptr || window->tab() != ui::screens::management::kComingTab)
                return std::nullopt;
            const usize at = ui::screens::management::management_row(*row).index;
            return at < facts->park->content.entries.size() ? std::optional(facts->park->content.entries[at].id) : std::nullopt;
        }

        /// `facts` with what the window's own controls hold.
        ui::screens::management::ManagementFacts shown_facts(const ui::screens::management::ManagementWindow* window, ui::screens::management::ManagementTopic topic, const ui::screens::management::ManagementFacts* facts)
        {
            ui::screens::management::ManagementFacts shown = *facts;
            if (topic == ui::screens::management::ManagementTopic::Research)
                shown.research_pick = research_pick(window, facts);
            if (topic == ui::screens::management::ManagementTopic::Finances)
                shown.ledger_line = static_cast<usize>(std::max(0, window->control_value(ui::screens::management::kLedgerLineControl).value_or(0)));
            if (topic == ui::screens::management::ManagementTopic::ParkOperations && window->tab() == ui::screens::management::kCampaignsTab)
            {
                shown.campaign.weeks = window->control_value(ui::screens::management::kCampaignWeeksControl).value_or(shown.campaign.weeks);
                shown.campaign.ride = static_cast<usize>(std::max(0, window->control_value(ui::screens::management::kCampaignRideControl).value_or(0)));
            }
            return shown;
        }

        void show(ui::screens::management::ManagementWindow* window, ui::screens::management::ManagementTopic topic, const ui::screens::management::ManagementFacts* facts, const ui::StringTable* strings, const ui::screens::info::InfoUnits* units)
        {
            const auto management_facts = shown_facts(window, topic, facts);
            const auto page = ui::screens::management::management_page(topic, window->tab(), &management_facts, strings, units);
            window->show_page(&page);
        }
    } // namespace

    void toggle_management_window(ui::Desktop* desktop, const ui::InterfaceLayout* parts, ui::screens::management::ManagementTopic topic, const ui::screens::management::ManagementFacts* facts, const ui::StringTable* strings, const ui::Palette* palette, const ui::screens::info::InfoUnits* units)
    {
        if (auto open = find_window(desktop, topic))
        {
            open->close();
            return;
        }
        if (auto open = find_roster(desktop); open && topic == ui::screens::management::ManagementTopic::Staff)
        {
            open->close();
            return;
        }
        open_management_window(desktop, parts, topic, 0, facts, strings, palette, units);
    }

    void open_management_window(ui::Desktop* desktop, const ui::InterfaceLayout* parts, ui::screens::management::ManagementTopic topic, usize tab, const ui::screens::management::ManagementFacts* facts, const ui::StringTable* strings, const ui::Palette* palette, const ui::screens::info::InfoUnits* units)
    {
        if (auto open = find_window(desktop, topic))
        {
            open->open_tab(tab);
            show(&*open, topic, facts, strings, units);
            return;
        }
        const ui::screens::management::ManagementLayout layout = ui::screens::management::management_layout(topic);
        if (topic == ui::screens::management::ManagementTopic::Staff)
        {
            if (find_roster(desktop))
                return;
            auto staff = ui::screens::management::build_staff_roster(parts, palette, strings);
            if (!staff)
                return;
            const auto roster_style = ui::game_skins::staff_roster_style(palette);
            auto& roster = desktop->root().add<ui::screens::management::StaffRoster>(window_name(topic), &roster_style, std::move(*staff), strings, layout.width, layout.height);
            roster.title = strings->get(layout.title);
            roster.icon = layout.icon;
            roster.show(facts, strings, units);
            return;
        }
        // The interface's layout was checked when the program started.
        auto held = ui::screens::management::build_management_window(parts, palette);
        if (!held)
            return;
        const auto window_style = ui::game_skins::management_window_style(palette);
        auto& window = desktop->root().add<ui::screens::management::ManagementWindow>(window_name(topic), &window_style, std::move(*held), layout.width, layout.height, ui::screens::management::management_tabs(topic, strings, units), tab);
        window.title = strings->get(layout.title);
        window.icon = layout.icon;
        show(&window, topic, facts, strings, units);
    }

    bool management_window_open(const ui::Desktop* desktop)
    {
        for (usize t = 0; t < ui::screens::management::kManagementTopicCount; ++t)
        {
            if (find_window(desktop, static_cast<ui::screens::management::ManagementTopic>(t)))
                return true;
        }
        return find_roster(desktop).has_value();
    }

    ManagementAsks update_management_windows(const ui::Desktop* desktop, const ui::screens::management::ManagementFacts* facts, const ui::StringTable* strings, const ui::screens::info::InfoUnits* units)
    {
        ManagementAsks asks;
        for (usize t = 0; t < ui::screens::management::kManagementTopicCount; ++t)
        {
            const auto topic = static_cast<ui::screens::management::ManagementTopic>(t);
            auto window = find_window(desktop, topic);
            if (!window || window->closing())
                continue;
            const bool picked = window->take_tab().has_value();
            // The research window's focus button names the cost of the row picked.
            if (picked || window->page_age() >= kRefresh || (topic == ui::screens::management::ManagementTopic::Research && window->picked_row_changed()))
                show(&*window, topic, facts, strings, units);
            const bool park_page = topic == ui::screens::management::ManagementTopic::ParkOperations && window->tab() == 0;
            const auto button = window->take_button();
            if (button && park_page)
            {
                asks.replace_broken = *button == ui::screens::management::kReplaceBrokenButton;
                asks.centre_entrance = *button == ui::screens::management::kCentreEntranceButton;
                asks.buy_land = *button == ui::screens::management::kBuyLandButton;
                asks.buy_rights = *button == ui::screens::management::kBuyRightsButton;
            }
            if (button && topic == ui::screens::management::ManagementTopic::Finances && window->tab() == 0 && (*button == ui::screens::management::kBorrowButton || *button == ui::screens::management::kRepayButton))
                asks.borrow = *button == ui::screens::management::kBorrowButton;
            if (button && topic == ui::screens::management::ManagementTopic::Finances && ui::screens::management::finance_page(window->tab(), units->original_finances) == ui::screens::management::FinancePage::Ledger)
                asks.export_ledger = *button == ui::screens::management::kExportLedgerButton;
            // The campaigns tab: a kind picked to set up, a campaign started, or the setup changed.
            const bool campaigns = topic == ui::screens::management::ManagementTopic::ParkOperations && window->tab() == ui::screens::management::kCampaignsTab;
            if (button && campaigns && *button < ui::screens::management::kStartCampaignButton)
            {
                asks.campaign_kind = static_cast<save::model::CampaignKind>(*button);
                window->age_page();
            }
            if (button && campaigns && *button == ui::screens::management::kStartCampaignButton)
            {
                const auto shown = shown_facts(&*window, topic, facts);
                asks.start_campaign = ui::screens::management::campaign_order(&shown);
                window->age_page();
            }
            const auto choice = window->take_choice();
            if (choice && park_page && choice->button == ui::screens::management::kOpenCloseParkButton)
                asks.park_open = choice->choice == 0;
            if (choice && topic == ui::screens::management::ManagementTopic::Attractions && choice->button == ui::screens::management::kOpenCloseAllButton && choice->choice < ui::screens::management::kOpenCloseAllStates.size())
            {
                asks.state_all = ui::screens::management::kOpenCloseAllStates[choice->choice];
                for (const ui::widgets::TableRow& r : ui::screens::management::management_page(topic, window->tab(), facts, strings, units).rows)
                    asks.listed.push_back(ui::screens::management::management_row(r.id));
            }
            if (button && topic == ui::screens::management::ManagementTopic::Research && window->tab() == ui::screens::management::kComingTab)
            {
                if (*button == ui::screens::management::kFocusButton)
                {
                    if (const auto pick = research_pick(&*window, facts))
                        asks.research_focus.emplace(*pick);
                }
                else if (*button == ui::screens::management::kUnfocusButton)
                    asks.research_focus.emplace(std::nullopt);
            }
            const auto change = window->take_change();
            // The ledger's line picked shows at once; the loan once it has moved, on the next update.
            const ui::screens::management::FinancePage finance = ui::screens::management::finance_page(window->tab(), units->original_finances);
            if (change && ((topic == ui::screens::management::ManagementTopic::Finances && finance == ui::screens::management::FinancePage::Ledger) || campaigns))
                show(&*window, topic, facts, strings, units);
            if (change && topic == ui::screens::management::ManagementTopic::Finances && finance == ui::screens::management::FinancePage::Loan && change->id == ui::screens::management::kLoanControl)
            {
                asks.loan = units::Money { change->value };
                window->age_page();
            }
            if (change && change->id == ui::screens::management::kEntranceFeeControl && (park_page || (topic == ui::screens::management::ManagementTopic::Finances && finance == ui::screens::management::FinancePage::Summary)))
            {
                asks.entrance_fee = units::Money { change->value };
                window->age_page();
            }
            if (change && topic == ui::screens::management::ManagementTopic::Research)
            {
                if (change->id == ui::screens::management::kResearchBudgetControl)
                    asks.research_budget = units::Money { change->value };
                else if (change->id >= ui::screens::management::kFirstPriorityControl)
                    asks.research_priority = std::pair(static_cast<usize>(change->id - ui::screens::management::kFirstPriorityControl), static_cast<f32>(change->value) / 100);
            }
            if (const auto row = window->take_row())
                asks.activated_row = ui::screens::management::management_row(*row);
        }
        if (auto roster = find_roster(desktop); roster && !roster->closing())
        {
            if (roster->page_age() >= kRefresh)
                roster->show(facts, strings, units);
            asks.staff = roster->take_asks();
        }
        return asks;
    }

} // namespace rct3::scene::park
