// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/track.hpp"

#include "core/types.hpp"
#include "ui/skin/library.hpp"

#include <algorithm>
#include <format>
#include <span>
#include <tuple>
#include <utility>

namespace rct3::ui::screens::build
{

    namespace
    {
        namespace cp = construction_panel;

        /// The panel's banks as the dial places them: level and leaning to the left down its right side, as
        /// a car is seen from the front.
        constexpr std::array<Point, cp::kBanks> kBankSpots { {
            { 38, 8 },  // Hardest left
            { 44, 21 }, //
            { 38, 36 }, // Least left
            { 22, 41 }, // Level
            { 6, 36 },  // Least right
            { 2, 21 },  //
            { 7, 7 },   // Hardest right
            { 22, 1 },  // Upside down
        } };

        /// The names the layout's part gives the widgets found here, beside those the style names.
        constexpr std::array<std::string_view, cp::kToggles> kToggleNames { "toggle0", "toggle1", "toggle2", "toggle3", "toggle4" };
        constexpr std::array<std::string_view, cp::kSpecials> kSpecialNames { "special0", "special1", "special2", "special3" };
        constexpr std::array<std::string_view, cp::kParams> kParamNames { "car_turn", "holding_time", "speed" };
        constexpr std::array<std::string_view, cp::kParams> kParamIconNames { "car_turn_icon", "holding_time_icon", "speed_icon" };
        constexpr std::array<std::string_view, 6> kButtonNames { "demolish", "complete", "new_segment", "split", "heights", "facing" };

        std::string_view suffix(IconState state)
        {
            switch (state)
            {
                case IconState::On:
                    return "On";
                case IconState::Off:
                    return "Off";
                case IconState::Dis:
                    break;
            }
            return "Dis";
        }
    } // namespace

    std::string icon_skin(std::string_view base, IconState state)
    {
        return std::string(base) + std::string(suffix(state));
    }

    std::array<Point, construction_panel::kBanks> bank_spots()
    {
        return kBankSpots;
    }

    f32 dial_left(usize toggles)
    {
        // Toggles fill a column of two before the dial moves on by a step.
        return cp::kToggleLeft + cp::kStep * static_cast<f32>((toggles + 1) / 2);
    }

    f32 specials_left(usize toggles)
    {
        return std::max(cp::kSpecialAt.x, dial_left(toggles) + cp::kDialSize + 4);
    }

    std::expected<std::unique_ptr<Widget>, std::string> build_construction_panel(const InterfaceLayout* layout, const ConstructionPanelStyle* style, const Palette* palette, const StringTable* strings)
    {
        const BuildContext context { .palette = palette, .strings = strings };
        auto held = build_part(layout, kTrackPart, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kTrackPart));
        const auto lacks_button = [&](std::string_view button) { return !(*held)->find(button) || dynamic_cast<const widgets::Button*>(&*(*held)->find(button)) == nullptr; };
        for (const auto names : { std::span<const std::string>(style->curves), std::span<const std::string>(style->slopes), std::span<const std::string>(style->banks) })
        {
            for (const std::string& button : names)
            {
                if (lacks_button(button))
                    return std::unexpected(std::format("{} needs a button named {}", kTrackPart, button));
            }
        }
        for (const auto names : { std::span<const std::string_view>(kToggleNames), std::span<const std::string_view>(kSpecialNames), std::span<const std::string_view>(kParamIconNames), std::span<const std::string_view>(kButtonNames) })
        {
            for (const std::string_view button : names)
            {
                if (lacks_button(button))
                    return std::unexpected(std::format("{} needs a button named {}", kTrackPart, button));
            }
        }
        for (const std::string_view box : kParamNames)
        {
            if (!(*held)->find(box) || dynamic_cast<const widgets::Spinner*>(&*(*held)->find(box)) == nullptr)
                return std::unexpected(std::format("{} needs a spinner named {}", kTrackPart, box));
        }
        if (!(*held)->find("piece") || dynamic_cast<const widgets::Label*>(&*(*held)->find("piece")) == nullptr)
            return std::unexpected(std::format("{} needs a label named piece", kTrackPart));
        if (!(*held)->find("list") || dynamic_cast<const widgets::ListBox*>(&*(*held)->find("list")) == nullptr)
            return std::unexpected(std::format("{} needs a list named list", kTrackPart));
        return held;
    }

    ConstructionPanel::ConstructionPanel(std::string name, const ConstructionPanelStyle* style, std::unique_ptr<Widget> held)
        : Widget(std::move(name))
        , style_(*style)
    {
        placement = top_left(0, 0, held->placement.offsets.width(), held->placement.offsets.height());
        while (!held->children().empty())
            adopt(held->remove(held->children().front().get()));
        // The found widget is held in a name first: its address taken off the call itself reads as dangling.
        const auto button = [this](std::string_view widget) {
            widgets::Button* found = nullptr;
            if (const std::optional<widgets::Button&> button = find_as<widgets::Button>(widget))
                found = &*button;
            return found;
        };
        for (usize i = 0; i < cp::kCurves; ++i)
            curves_.at(i) = button(style->curves.at(i));
        for (usize i = 0; i < cp::kSlopes; ++i)
            slopes_.at(i) = button(style->slopes.at(i));
        for (usize i = 0; i < cp::kBanks; ++i)
            banks_.at(i) = button(style->banks.at(i));
        for (usize i = 0; i < cp::kToggles; ++i)
            toggles_.at(i) = button(kToggleNames.at(i));
        demolish_ = button("demolish");
        complete_ = button("complete");
        new_segment_ = button("new_segment");
        new_segment_->visible = false;
        split_ = button("split");
        split_->visible = false;
        heights_ = button("heights");
        heights_help = heights_->tooltip;
        const std::optional<widgets::Label&> piece = find_as<widgets::Label>("piece");
        piece_ = &*piece;
        piece_room_ = piece_->placement.offsets;
        const std::optional<widgets::ListBox&> list = find_as<widgets::ListBox>("list");
        list_ = &*list;
        list_room_ = list_->placement.offsets;
        list_left_ = list_room_.x0;
        for (usize i = 0; i < cp::kSpecials; ++i)
            specials_.at(i) = button(kSpecialNames.at(i));
        for (usize i = 0; i < cp::kParams; ++i)
        {
            param_icons_.at(i) = button(kParamIconNames.at(i));
            param_icons_.at(i)->inert = true;
            const std::optional<widgets::Spinner&> box = find_as<widgets::Spinner>(kParamNames.at(i));
            params_.at(i) = &*box;
        }
        facing_ = button("facing");
        show({ });
    }

    void ConstructionPanel::show(ConstructionView view)
    {
        view_ = std::move(view);
        // Pieces with a picture take the picture buttons while they last; the rest go in the list.
        listed_.clear();
        pictured_.clear();
        for (usize i = 0; i < view_.named.size(); ++i)
        {
            const bool pictured = !view_.named[i].icon.empty() && pictured_.size() < cp::kSpecials;
            (pictured ? pictured_ : listed_).push_back(i);
        }
        // The list as the game orders it: those that fit first, then by name, then by way.
        std::ranges::stable_sort(listed_, [&](usize a, usize b) {
            const NamedPiece& x = view_.named[a];
            const NamedPiece& y = view_.named[b];
            return std::tie(y.offered, x.name, x.marks[0]) < std::tie(x.offered, y.name, y.marks[0]);
        });
        lay_out();
        restyle();
    }

    void ConstructionPanel::lay_out()
    {
        // The toggles the track has fill two rows by columns, the slope row's first, then the curve row's.
        // The slope row's toggles end where its buttons do, the curve row's start where its buttons do.
        const f32 lower_top = slopes_.front()->placement.offsets.y1 - cp::kToggleSize.y;
        const f32 upper_top = curves_.front()->placement.offsets.y0;
        usize toggles = 0;
        for (usize i = 0; i < cp::kToggles; ++i)
        {
            if (!view_.toggles.at(i))
                continue;
            const f32 top = toggles % 2 == 0 ? lower_top : upper_top;
            toggles_.at(i)->placement = top_left(cp::kToggleLeft + cp::kStep * static_cast<f32>(toggles / 2), top, cp::kToggleSize.x, cp::kToggleSize.y);
            ++toggles;
        }
        // The cars' facing takes the next slot.
        if (view_.facing)
        {
            const f32 top = toggles % 2 == 0 ? lower_top : upper_top;
            facing_->placement = top_left(cp::kToggleLeft + cp::kStep * static_cast<f32>(toggles / 2), top, cp::kToggleSize.x, cp::kToggleSize.y);
            ++toggles;
        }
        // The setting boxes stand right of the name, the last ending where the name's row does; the name keeps
        // what is left of the row.
        f32 right = cp::kParamsRight;
        for (usize i = cp::kParams; i-- > 0;)
        {
            if (!view_.params.at(i))
                continue;
            const f32 left = right - cp::kParamWidths.at(i) - cp::kParamIconSize - 2;
            param_icons_.at(i)->placement = top_left(left, cp::kParamsTop, cp::kParamIconSize, cp::kParamIconSize);
            params_.at(i)->placement = top_left(left + cp::kParamIconSize + 2, cp::kParamsTop, cp::kParamWidths.at(i), cp::kParamHeight);
            right = left - cp::kParamGap;
        }
        piece_->placement = top_left(piece_room_.x0, piece_room_.y0, std::min(piece_room_.width(), right - piece_room_.x0), piece_room_.height());
        const f32 dial = dial_left(toggles);
        for (usize i = 0; i < cp::kBanks; ++i)
            banks_.at(i)->placement = top_left(dial + kBankSpots.at(i).x, cp::kDialTop + kBankSpots.at(i).y, cp::kBankSize, cp::kBankSize);
        const f32 specials = specials_left(toggles);
        for (usize i = 0; i < cp::kSpecials; ++i)
            specials_.at(i)->placement = top_left(specials + cp::kSpecialStep * static_cast<f32>(i % 2), cp::kSpecialAt.y + cp::kSpecialStep * static_cast<f32>(i / 2), cp::kSpecialSize, cp::kSpecialSize);
        const Rect& segment = new_segment_->placement.offsets;
        const f32 split = view_.new_segment ? segment.x1 + 4 : segment.x0;
        split_->placement = top_left(split, segment.y0, cp::kSplitSize.x, cp::kSplitSize.y);
        const f32 buttons_right = view_.split ? split + cp::kSplitSize.x : view_.new_segment ? segment.x1 : 0.0f;
        list_left_ = std::max({ list_room_.x0, specials + 2 * cp::kSpecialStep + 6, buttons_right > 0 ? buttons_right + 6 : 0.0f });
        list_->placement = top_left(list_left_, list_room_.y0, list_room_.x1 - list_left_, list_room_.height());
    }

    void ConstructionPanel::restyle()
    {
        for (usize i = 0; i < cp::kCurves; ++i)
        {
            curves_.at(i)->icon = icon_skin(style_.curves.at(i), view_.curves.at(i));
            curves_.at(i)->inert = view_.curves.at(i) == IconState::Dis;
        }
        for (usize i = 0; i < cp::kSlopes; ++i)
        {
            slopes_.at(i)->icon = icon_skin(style_.slopes.at(i), view_.slopes.at(i));
            slopes_.at(i)->inert = view_.slopes.at(i) == IconState::Dis;
        }
        for (usize i = 0; i < cp::kBanks; ++i)
        {
            // The bank pictures have no greyed state: a bank not offered is left out.
            banks_.at(i)->icon = icon_skin(style_.banks.at(i), view_.banks.at(i) == IconState::On ? IconState::On : IconState::Off);
            banks_.at(i)->visible = view_.banks.at(i) != IconState::Dis;
        }
        for (usize i = 0; i < cp::kToggles; ++i)
        {
            const auto& state = view_.toggles.at(i);
            toggles_.at(i)->visible = state && *state != IconState::Dis;
            if (toggles_.at(i)->visible)
                toggles_.at(i)->icon = icon_skin(style_.toggles.at(i), *state);
        }
        demolish_->enabled = view_.can_demolish;
        // With no open end to finish from, the button is left out, not greyed.
        complete_->visible = view_.can_complete;
        complete_->icon_colour = view_.complete_dim ? hex("#606060") : kWhite;
        new_segment_->visible = view_.new_segment.has_value();
        new_segment_->enabled = view_.new_segment.value_or(false);
        split_->visible = view_.split.has_value();
        if (view_.split)
            split_->icon = style_.split.at(std::min(*view_.split, cp::kSplitPictures - 1));
        heights_->icon = view_.heights_shown || view_.heights_locked ? style_.heights_on : style_.heights;
        heights_->tooltip = view_.heights_locked ? heights_locked_help : heights_help;
        piece_->text = view_.piece;
        list_->items.clear();
        list_->icons.clear();
        list_->greyed.clear();
        std::optional<usize> picked;
        for (const usize index : listed_)
        {
            const NamedPiece& piece = view_.named[index];
            if (view_.named_on == index)
                picked = list_->items.size();
            list_->items.push_back(piece.name);
            list_->icons.emplace_back(piece.marks.begin(), piece.marks.end());
            list_->greyed.push_back(!piece.offered);
        }
        // Selected only when it changes, so the player can scroll away from it.
        if (list_->selected() != picked)
            list_->select(picked);
        for (usize i = 0; i < cp::kSpecials; ++i)
        {
            widgets::Button& b = *specials_.at(i);
            b.visible = i < pictured_.size();
            if (!b.visible)
                continue;
            // One that cannot go on where the track ends is left out, its place kept.
            const NamedPiece& piece = view_.named[pictured_[i]];
            b.visible = piece.offered;
            b.icon = piece.icon;
            b.tooltip = piece.name;
            b.on = view_.named_on == pictured_[i];
            // With no face to light, the picked one shows by the others fading.
            b.icon_colour = b.on || !view_.named_on ? kWhite : hex("#ffffff66");
        }
        for (usize i = 0; i < cp::kParams; ++i)
        {
            const std::optional<ParamBox>& box = view_.params.at(i);
            widgets::Spinner& s = *params_.at(i);
            param_icons_.at(i)->visible = s.visible = box.has_value();
            if (!box)
                continue;
            s.minimum = box->least;
            s.maximum = box->most;
            s.decimals = box->decimals;
            s.step = box->step;
            s.unit = box->unit.empty() ? std::u16string { } : u" " + box->unit;
            // Set only when it moved, so a number being typed is not written over.
            if (box->value != s.value())
                s.set_value(box->value);
        }
        facing_->visible = view_.facing.has_value();
        if (view_.facing)
            facing_->icon = std::format("{}{}", style_.facing, *view_.facing + 1);
    }

    std::optional<ConstructionEvent> ConstructionPanel::take_event()
    {
        if (events_.empty())
            return std::nullopt;
        const ConstructionEvent e = events_.front();
        events_.erase(events_.begin());
        return e;
    }

    void ConstructionPanel::update(const UpdateContext&)
    {
        // A picture button clicked: picking what is picked already builds; what is not offered does nothing.
        const auto pictures = [&](const auto& buttons, const auto& states, ConstructionAction action) {
            for (usize i = 0; i < buttons.size(); ++i)
            {
                if (!buttons.at(i)->take_click())
                    continue;
                if (states.at(i) == IconState::On && !view_.named_on)
                    events_.push_back({ ConstructionAction::Build, 0 });
                else if (states.at(i) != IconState::Dis)
                    events_.push_back({ action, i });
            }
        };
        pictures(curves_, view_.curves, ConstructionAction::Curve);
        pictures(slopes_, view_.slopes, ConstructionAction::Slope);
        pictures(banks_, view_.banks, ConstructionAction::Bank);
        for (usize i = 0; i < cp::kToggles; ++i)
        {
            if (toggles_.at(i)->take_click() && view_.toggles.at(i).value_or(IconState::Dis) != IconState::Dis)
                events_.push_back({ ConstructionAction::Toggle, i });
        }
        if (demolish_->take_click() && view_.can_demolish)
            events_.push_back({ ConstructionAction::Demolish, 0 });
        if (complete_->take_click() && view_.can_complete)
            events_.push_back({ ConstructionAction::Complete, 0 });
        if (new_segment_->take_click() && view_.new_segment.value_or(false))
            events_.push_back({ ConstructionAction::NewSegment, 0 });
        if (split_->take_click() && view_.split)
            events_.push_back({ ConstructionAction::Split, 0 });
        if (heights_->take_click() && !view_.heights_locked)
            events_.push_back({ ConstructionAction::Heights, 0 });
        // A picture piece clicked: picked, or built when it is picked already.
        for (usize i = 0; i < cp::kSpecials; ++i)
        {
            if (!specials_.at(i)->take_click())
                continue;
            if (i < pictured_.size() && view_.named[pictured_[i]].offered)
                events_.push_back({ view_.named_on == pictured_[i] ? ConstructionAction::Build : ConstructionAction::Named, view_.named_on == pictured_[i] ? 0 : pictured_[i] });
            restyle(); // A toggle turns itself over; the view says what is picked
        }
        // A listed piece pressed is picked; pressed twice quickly, built.
        if (list_->take_change() && list_->selected() && *list_->selected() < listed_.size())
            events_.push_back({ ConstructionAction::Named, listed_[*list_->selected()] });
        if (list_->take_activate())
            events_.push_back({ ConstructionAction::Build, 0 });
        for (usize i = 0; i < cp::kParams; ++i)
        {
            if (params_.at(i)->take_change() && view_.params.at(i))
                events_.push_back({ ConstructionAction::Param, i, params_.at(i)->value() });
        }
        if (facing_->take_click() && view_.facing)
            events_.push_back({ ConstructionAction::Facing, 0 });
    }

    void ConstructionPanel::draw(DrawContext& context) const
    {
        const Rect r = rect();
        const f32 dial = dial_left(static_cast<usize>(std::ranges::count_if(view_.toggles, [](const auto& t) { return t.has_value(); })));
        skin::draw_skin(&context.list, context.skins.find(style_.dial), { r.x0 + dial, r.y0 + cp::kDialTop, r.x0 + dial + cp::kDialSize, r.y0 + cp::kDialTop + cp::kDialSize });
        // The lines that part the buttons from the name below them, and both from the list.
        context.list.fill({ r.x0 + piece_room_.x0 - 4, r.y0 + cp::kDividerTop, r.x0 + list_left_ - 3, r.y0 + cp::kDividerTop + 1 }, style_.divider);
        context.list.fill({ r.x0 + list_left_ - 3, r.y0, r.x0 + list_left_ - 2, r.y1 }, style_.divider);
    }

} // namespace rct3::ui::screens::build
