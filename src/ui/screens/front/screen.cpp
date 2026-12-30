// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/front/screen.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/game_frames.hpp"
#include "ui/skin/library.hpp"
#include "ui/text_layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <utility>

namespace rct3::ui::screens::front
{

    namespace
    {

        namespace fs = front_screen;
        using A = FrontAction;
        using M = FrontMenu;

        struct ActionName
        {
            std::string_view name;
            FrontAction action;
        };
        constexpr std::array kActions {
            ActionName { "front.open_menu", A::OpenMenu },
            ActionName { "front.options", A::Options },
            ActionName { "front.people_designer", A::PeopleDesigner },
            ActionName { "front.scenario_editor", A::ScenarioEditor },
            ActionName { "front.coaster_designer", A::CoasterDesigner },
            ActionName { "front.building_designer", A::BuildingDesigner },
            ActionName { "front.new_sandbox", A::NewSandbox },
            ActionName { "front.load_sandbox", A::LoadSandbox },
            ActionName { "front.new_custom_scenario", A::NewCustomScenario },
            ActionName { "front.load_custom_scenario", A::LoadCustomScenario },
            ActionName { "front.campaign", A::Campaign },
            ActionName { "front.tutorial", A::Tutorial },
        };

        // The artwork's skins.
        using fs::kBandBottomSkin;
        using fs::kBandEndSkin;
        using fs::kBandTopSkin;
        using fs::kPatchSkin;
        using fs::kStripRightSkin;
        constexpr std::string_view kLogoSkin = "FrontScreen_RCT3Logo";
        constexpr std::array<std::string_view, 2> kChildrenSkins = { "FrontScreen_FrontEndLogoUT", "FrontScreen_FrontEndLogo" }; ///< The newer picture first
        constexpr std::string_view kButtonSkin = "FrontScreen_IconCircle_New";
        constexpr std::string_view kSmallButtonSkin = "MenuButtonSmall";
        constexpr std::string_view kBackIcon = "File_CareerMap";
        constexpr std::string_view kQuitIcon = "File_Quit";
        constexpr std::string_view kBadgeSkin = "FrontScreen_AOPBadge_";
        // Languages whose logo is drawn in their own script.
        constexpr std::array<std::string_view, 2> kOwnLogoLanguages = { "Chinese", "SChinese" };

        constexpr std::string_view kBackTitle = "FrontScreen_Back_TT";
        constexpr std::string_view kBackHelp = "FrontScreen_Back_Help";
        constexpr std::string_view kQuitTitle = "FrontScreen_Exit_TT";
        constexpr std::string_view kQuitHelp = "FrontScreen_Exit_Help";
        constexpr std::string_view kExpansionName = "AOP_Name_";
        constexpr std::string_view kExpansionInstalled = "AOP_InstalledMessage";

        constexpr f32 kDisabledAlpha = 0.6f;
        constexpr f32 kDisabledBoxAlpha = 0.5f; // A disabled button's box and name

        class FrontBadge : public Widget
        {
        public:
            FrontBadge(std::string name, std::string skin)
                : Widget(std::move(name))
                , skin_(std::move(skin))
            {
            }
            [[nodiscard]] bool takes_pointer() const override
            {
                return true; // For its tooltip
            }
            void draw(DrawContext& context) const override
            {
                skin::draw_skin(&context.list, context.skins.find(skin_), rect());
            }

        private:
            std::string skin_;
        };

        // A skin at its own size, scaled with the design frame, from a design corner.
        void draw_at_size(DrawContext* context, const fs::Frame* frame, std::string_view name, Point corner)
        {
            const auto skin = context->skins.find(name);
            if (!skin)
                return;
            const auto [w, h] = skin->size();
            skin::draw_skin(&context->list, skin, frame->stretched({ corner.x, corner.y, corner.x + w, corner.y + h }));
        }

        Color faded(Color c, f32 alpha)
        {
            c.a = static_cast<u8>(std::lround(static_cast<f32>(c.a) * std::clamp(alpha, 0.0f, 1.0f)));
            return c;
        }

        usize index(FrontMenu menu)
        {
            return static_cast<usize>(menu);
        }

        Placement placed(Rect r, Rect parent)
        {
            return top_left(r.x0 - parent.x0, r.y0 - parent.y0, r.width(), r.height());
        }

    } // namespace

    std::expected<FrontMenus, std::string> read_front_menus(const InterfaceLayout* layout)
    {
        const auto part = layout->parts.find(std::string(kFrontPart));
        if (!layout->parts.is_object() || part == layout->parts.end() || !part->is_object())
            return std::unexpected(std::format("no part named {}", kFrontPart));
        const auto wrong = [](std::string_view where, std::string_view what) { return std::unexpected(std::format("{}/{}: {}", kFrontPart, where, what)); };
        for (const auto& [setting, value] : part->items())
        {
            if (setting == "kind" && value != "front_screen")
                return std::unexpected(std::format("{}: its kind is front_screen", kFrontPart));
            if (setting != "kind" && setting != "about" && setting != "menus")
                return std::unexpected(std::format("{}: a front_screen has no setting named {}", kFrontPart, setting));
        }
        const auto listed = part->find("menus");
        if (listed == part->end() || !listed->is_array())
            return std::unexpected(std::format("{}: menus is not a list", kFrontPart));
        FrontMenus menus;
        std::array<bool, kFrontMenuCount> seen { };
        const auto text = [](const config::Json* from, const char* name) -> std::string {
            const auto found = from->find(name);
            if (found == from->end() || !found->is_string())
                return { };
            return found->get<std::string>();
        };
        const auto menu_named = [](std::string_view name) -> std::optional<usize> {
            const auto found = std::ranges::find(kFrontMenuNames, name);
            if (found == kFrontMenuNames.end())
                return std::nullopt;
            return static_cast<usize>(found - kFrontMenuNames.begin());
        };
        for (const config::Json& given : *listed)
        {
            if (!given.is_object())
                return std::unexpected(std::format("{}: a menu is not a group of settings", kFrontPart));
            const std::string name = text(&given, "name");
            const auto at = menu_named(name);
            if (!at)
                return wrong(name, "no menu of that name");
            if (seen[*at])
                return wrong(name, "there twice");
            seen[*at] = true;
            FrontMenuInfo& info = menus.of_menu[*at];
            info.title_key = text(&given, "title");
            if (const std::string parent = text(&given, "parent"); !parent.empty())
            {
                const auto above = menu_named(parent);
                if (!above)
                    return wrong(name, std::format("no menu named \"{}\" to return to", parent));
                info.parent = static_cast<FrontMenu>(*above);
            }
            for (const auto& [setting, _] : given.items())
            {
                if (setting != "name" && setting != "parent" && setting != "title" && setting != "children" && setting != "about")
                    return wrong(name, std::format("a menu has no setting named {}", setting));
            }
            const auto children = given.find("children");
            if (children == given.end() || !children->is_array() || children->empty() || children->size() > fs::kMaxMenuEntries)
                return wrong(name, std::format("a menu holds 1 to {} buttons", fs::kMaxMenuEntries));
            for (const config::Json& child : *children)
            {
                if (!child.is_object())
                    return wrong(name, "a button is not a group of settings");
                FrontEntry entry { .label_key = text(&child, "label"), .help_key = text(&child, "help"), .icon = text(&child, "icon") };
                for (const auto& [setting, _] : child.items())
                {
                    if (setting != "label" && setting != "help" && setting != "icon" && setting != "on" && setting != "about")
                        return wrong(name, std::format("a button has no setting named {}", setting));
                }
                if (entry.icon.empty() || entry.label_key.empty())
                    return wrong(name, "a button needs an icon and a label");
                const std::string where = std::format("{}/{}", name, entry.icon);
                const auto on = child.find("on");
                const auto press = on != child.end() && on->is_object() ? on->find("press") : child.end();
                if (on == child.end() || !on->is_object() || press == on->end() || !press->is_object())
                    return wrong(where, "no on.press says what it does");
                const std::string action = text(&*press, "do");
                const auto known = std::ranges::find(kActions, action, &ActionName::name);
                if (known == kActions.end())
                    return wrong(where, std::format("on.press: no action named \"{}\"", action));
                entry.action = known->action;
                const std::string with = text(&*press, "with");
                if (entry.action == A::OpenMenu)
                {
                    const auto opened = menu_named(with);
                    if (!opened)
                        return wrong(where, std::format("on.press: no menu named \"{}\" to open", with));
                    entry.menu = static_cast<FrontMenu>(*opened);
                }
                else if (entry.action == A::Campaign || entry.action == A::Tutorial)
                {
                    if (with.size() != 1 || with[0] < '0' || with[0] > '0' + kExpansionCount)
                        return wrong(where, std::format("on.press: with is a game, 0 to {}", kExpansionCount));
                    entry.pack = with[0] - '0';
                }
                info.entries.push_back(std::move(entry));
            }
        }
        if (const auto missing = std::ranges::find(seen, false); missing != seen.end())
            return std::unexpected(std::format("{} leaves out the menu {}", kFrontPart, kFrontMenuNames[static_cast<usize>(missing - seen.begin())]));
        // Back must lead to where a menu was opened from.
        for (usize m = 0; m < kFrontMenuCount; ++m)
        {
            for (const FrontEntry& entry : menus.of_menu[m].entries)
            {
                if (entry.action == A::OpenMenu && (entry.menu == M::Main || menus.of_menu[index(entry.menu)].parent != static_cast<FrontMenu>(m)))
                    return wrong(std::format("{}/{}", kFrontMenuNames[m], entry.icon), std::format("opens {}, whose parent is another menu", kFrontMenuNames[index(entry.menu)]));
            }
        }
        return menus;
    }

    void FrontButton::draw(DrawContext& context) const
    {
        const skin::SkinState s = state();
        const Color tint = s == skin::SkinState::Disabled ? faded(kWhite, kDisabledAlpha) : kWhite;
        // The round picture at one scale, fitted to the button's width, so it stays round when the
        // picture is not quite square.
        const auto picture = context.skins.find(skin);
        Rect r = rect();
        if (picture)
        {
            const auto [w, h] = picture->size();
            if (w > 0 && h > 0)
                r.y1 = r.y0 + r.width() * h / w;
        }
        skin::draw_skin(&context.list, picture, r, s == skin::SkinState::Pressed ? skin::kPressedTint : tint);
        draw_icon(&context, tint);
    }

    void FrontButton::draw_icon(DrawContext* context, Color tint) const
    {
        const auto picture = icon.empty() ? std::nullopt : context->skins.find(icon);
        if (!picture)
            return;
        const Rect r = face();
        if (!icon_own_size)
        {
            skin::draw_skin(&context->list, picture, r, tint);
            return;
        }
        const auto [w, h] = picture->size();
        const f32 k = icon_scale * (rect().width() > 0 ? r.width() / rect().width() : 1);
        const f32 cx = (r.x0 + r.x1) / 2;
        const f32 cy = (r.y0 + r.y1) / 2;
        skin::draw_skin(&context->list, picture, { cx - w * k / 2, cy - h * k / 2, cx + w * k / 2, cy + h * k / 2 }, tint);
    }

    void draw_front_bands(DrawContext* context, const fs::Frame* frame)
    {
        // Drawn in code, the backdrop is one piece that reaches every edge of the screen, round on any.
        if (const auto top = context->skins.find(kBandTopSkin); top && top->coded)
        {
            const auto coded_frame = game_frames::front_backdrop(&context->palette, frame->design_screen());
            draw_frame(&context->list, &coded_frame, frame->stretched({ 0, 0, fs::kDesignWidth, fs::kDesignHeight }));
            return;
        }
        skin::draw_skin(&context->list, context->skins.find(kBandTopSkin), frame->stretched(fs::kBandTop));
        skin::draw_skin(&context->list, context->skins.find(kBandBottomSkin), frame->stretched(fs::kBandBottom));
        skin::draw_skin(&context->list, context->skins.find(kStripRightSkin), frame->stretched(fs::kStripRight));
    }

    void draw_front_arc(DrawContext* context, const fs::Frame* frame, std::string_view logo)
    {
        // Always drawn in code: our layout does not place the game's arc pictures.
        const auto arc = game_frames::front_arc(&context->palette);
        draw_frame(&context->list, &arc, frame->stretched({ 0, 0, fs::kDesignWidth, fs::kDesignHeight }));
        draw_at_size(context, frame, context->skins.find(logo) ? logo : kLogoSkin, fs::kLogo);
    }

    void draw_front_help(DrawContext* context, const fs::Frame* frame, std::u16string_view title, std::u16string_view text)
    {
        if (const auto f = context->fonts.get(font::FontRole::ScaledLarge))
            draw_text(&context->list, &*f, title, frame->strip(fs::kHelpTitle), { context->palette.text, Align::Centre, Align::Centre, false });
        if (const auto f = context->fonts.get(font::FontRole::ScaledSmall))
            draw_text(&context->list, &*f, text, frame->strip(fs::kHelpText), { context->palette.text, Align::Centre, Align::Centre, false });
    }

    std::string front_logo(std::string_view language)
    {
        std::string logo(kLogoSkin);
        if (std::ranges::contains(kOwnLogoLanguages, language))
            logo += std::format("_{}", language);
        return logo;
    }

    std::array<bool, kExpansionCount> named_expansions(const StringTable* strings)
    {
        std::array<bool, kExpansionCount> named { };
        for (i32 n = 0; n < kExpansionCount; ++n)
            named.at(static_cast<usize>(n)) = !strings->get(std::string(kExpansionName) + std::to_string(n)).empty();
        return named;
    }

    FrontScreen::FrontScreen(std::string name, FrontMenus menus, const StringTable* strings, std::array<bool, kExpansionCount> expansions, std::string_view language)
        : Widget(std::move(name))
        , menus_(std::move(menus))
        , strings_(*strings)
        , logo_(front_logo(language))
    {
        for (usize m = 0; m < kFrontMenuCount; ++m)
        {
            // Each menu holds its buttons, named by their icons; it covers the screen and lets the pointer through.
            const auto& entries = menus_.of_menu[m].entries;
            Widget& menu = add<Widget>(menus_.of_menu[m].title_key);
            menu.placement = fill();
            for (usize i = 0; i < entries.size(); ++i)
            {
                const FrontEntry& e = entries[i];
                auto& b = menu.add<FrontButton>(e.icon, std::string(kButtonSkin), e.icon);
                b.enabled = e.pack == 0 || expansions.at(static_cast<usize>(e.pack - 1));
                // Only the main menu's buttons fly in at first; the others wait out of sight.
                const bool main = m == index(FrontMenu::Main);
                b.visible = main;
                buttons_[m].push_back({ &b, &e, main ? fs::kStart : fs::kParked, !main });
            }
        }
        back_ = &add<FrontButton>("back", std::string(kSmallButtonSkin), std::string(kBackIcon));
        quit_ = &add<FrontButton>("quit", std::string(kSmallButtonSkin), std::string(kQuitIcon));
        back_->visible = false;
        for (usize p = 0; p < expansions.size(); ++p)
        {
            if (!expansions[p])
                continue;
            const std::string n = std::to_string(p);
            auto& badge = add<FrontBadge>(std::format("badge{}", n), std::string(kBadgeSkin) + n);
            badge.tooltip = std::u16string(strings->get(kExpansionInstalled)) + u" " + std::u16string(strings->get(std::format("{}{}", kExpansionName, n)));
            badges_.push_back({ &badge, std::string(kBadgeSkin) + n });
        }
    }

    void FrontScreen::open(FrontMenu menu)
    {
        if (menu == current_ || index(menu) >= kFrontMenuCount)
            return;
        current_ = menu;
        clear_labels();
    }

    void FrontScreen::back()
    {
        if (current_ != FrontMenu::Main)
            open(menu_info(current_).parent);
    }

    std::optional<FrontRequest> FrontScreen::take_request()
    {
        if (requests_.empty())
            return std::nullopt;
        const FrontRequest r = requests_.front();
        requests_.erase(requests_.begin());
        return r;
    }

    std::optional<FrontButton&> FrontScreen::button(FrontMenu menu, usize index_in_menu) const
    {
        const auto& list = buttons_.at(index(menu));
        return index_in_menu < list.size() ? core::maybe(list[index_in_menu].button) : std::nullopt;
    }

    std::u16string_view FrontScreen::label(usize i) const
    {
        return i < labels_.size() ? std::u16string_view(labels_[i]) : std::u16string_view { };
    }

    f32 FrontScreen::label_alpha(usize i) const
    {
        return i < label_alpha_.size() ? label_alpha_[i] : 0;
    }

    void FrontScreen::show_help(std::u16string title, std::u16string text)
    {
        help_title_ = std::move(title);
        help_text_ = std::move(text);
    }

    bool FrontScreen::on_key(const KeyPress& key)
    {
        if (key.key != Key::Escape)
            return false;
        // Back a menu; from the first one, where there is nothing further back, it asks to quit.
        if (current_ != FrontMenu::Main)
            back();
        else
            requests_.push_back({ FrontAction::Quit, 0 });
        return true;
    }

    fs::Polar FrontScreen::goal(FrontMenu menu, usize i) const
    {
        const fs::Polar home { fs::menu_angle(i), fs::kMenuRadius };
        if (menu == current_)
            return home;
        if (current_ != FrontMenu::Main && menu == menu_info(current_).parent)
            return { home.angle, home.radius * fs::kParentRadiusFactor };
        return fs::kParked;
    }

    void FrontScreen::settle()
    {
        for (usize m = 0; m < kFrontMenuCount; ++m)
        {
            for (usize i = 0; i < buttons_[m].size(); ++i)
            {
                MenuButton& mb = buttons_[m][i];
                mb.at = goal(static_cast<FrontMenu>(m), i);
                mb.arrived = true;
            }
        }
        // The labels' text comes with the next update.
        for (usize i = 0; i < buttons_[index(current_)].size() && i < label_alpha_.size(); ++i)
            label_alpha_[i] = 1;
    }

    void FrontScreen::clear_labels()
    {
        for (auto& l : labels_)
            l.clear();
        label_alpha_.fill(0);
    }

    void FrontScreen::update(const UpdateContext& context)
    {
        const fs::Frame frame = fs::frame_for(rect(), round);
        const f32 size = fs::kMenuButtonSize * frame.round;

        // Clicks first, so a menu opened now starts moving this frame.
        for (const MenuButton& mb : buttons_[index(current_)])
        {
            if (!mb.button->take_click())
                continue;
            if (mb.entry->action == FrontAction::OpenMenu)
                open(mb.entry->menu);
            else
                requests_.push_back({ mb.entry->action, mb.entry->pack });
            break;
        }
        for (auto& list : buttons_)
        {
            for (const MenuButton& mb : list)
                (void)mb.button->take_click(); // Buttons on their way out do nothing
        }
        if (back_->take_click())
            back();
        if (quit_->take_click())
            requests_.push_back({ FrontAction::Quit, 0 });

        for (usize m = 0; m < kFrontMenuCount; ++m)
        {
            const auto menu = static_cast<FrontMenu>(m);
            for (usize i = 0; i < buttons_[m].size(); ++i)
            {
                MenuButton& mb = buttons_[m][i];
                mb.arrived = fs::ease(&mb.at, goal(menu, i), context.elapsed);
                const Rect r = fs::button_rect(&frame, fs::on_ring(mb.at.angle, mb.at.radius), fs::kMenuButtonSize);
                mb.button->placement = placed(r, rect());
                mb.button->swell = { size * (fs::kSwellFactor - 1) / 2 };
                const bool open = menu == current_ || (current_ != FrontMenu::Main && menu == menu_info(current_).parent);
                mb.button->visible = open || !mb.arrived;
                if (menu == current_ && mb.arrived && i < labels_.size())
                {
                    if (labels_[i].empty())
                        labels_[i] = strings_.get(mb.entry->label_key);
                    label_alpha_[i] = std::min(1.0f, label_alpha_[i] + context.elapsed.value * fs::kLabelFadeRate);
                }
            }
        }

        const std::array<FrontButton*, 2> small = { back_, quit_ };
        for (usize i = 0; i < small.size(); ++i)
        {
            const f32 angle = fs::kSmallAngles.at(i);
            small[i]->placement = placed(fs::button_rect(&frame, fs::on_ring(angle, fs::kSmallRadius), fs::kSmallButtonSize), rect());
        }
        back_->visible = current_ != FrontMenu::Main;
        for (usize i = 0; i < badges_.size(); ++i)
            badges_[i].widget->placement = placed(fs::badge_rect(&frame, badges_.size() - 1 - i), rect());

        // The help lines follow the pointer; without a button under it, the menu's name.
        help_title_ = strings_.get(menu_info(current_).title_key);
        help_text_.clear();
        const auto show = [&](std::string_view title, std::string_view help) {
            help_title_ = strings_.get(title);
            help_text_ = help.empty() ? std::u16string { } : std::u16string(strings_.get(help));
        };
        for (const MenuButton& mb : buttons_[index(current_)])
        {
            if (mb.button->visible && mb.button->hovered())
                show(mb.entry->label_key, mb.entry->help_key);
        }
        if (back_->visible && back_->hovered())
            show(kBackTitle, kBackHelp);
        if (quit_->hovered())
            show(kQuitTitle, kQuitHelp);
    }

    void FrontScreen::draw(DrawContext& context) const
    {
        const fs::Frame frame = fs::frame_for(rect(), round);
        draw_front_bands(&context, &frame);

        // The boxes beside the buttons that have arrived: a light band from a white ring behind the button,
        // under its name and on under the arc, then the name. The arc comes after and covers the band's end.
        const auto& current = buttons_[index(current_)];
        const auto label_font = context.fonts.get(font::FontRole::ScaledLarge);
        for (usize i = 0; i < current.size() && i < labels_.size(); ++i)
        {
            if (label_alpha_[i] <= 0)
                continue;
            const f32 alpha = current[i].button->enabled ? label_alpha_[i] : label_alpha_[i] * kDisabledBoxAlpha;
            const fs::LabelBox box = fs::label_box(&frame, i);
            context.list.fill(box.band, faded(context.palette.label_band, alpha));
            skin::draw_skin(&context.list, context.skins.find(kBandEndSkin), box.end, faded(kWhite, alpha));
            skin::draw_skin(&context.list, context.skins.find(kPatchSkin), box.patch, faded(kWhite, alpha));
            if (label_font)
                draw_text(&context.list, &*label_font, labels_[i], box.text, { faded(context.palette.text, alpha), Align::Centre, Align::Centre, true });
        }
        draw_front_arc(&context, &frame, logo_);
        if (current_ == FrontMenu::Main)
        {
            for (const std::string_view name : kChildrenSkins)
            {
                if (const auto skin = context.skins.find(name))
                {
                    skin::draw_skin(&context.list, skin, frame.stretched(fs::kChildren));
                    break;
                }
            }
        }
        draw_front_help(&context, &frame, help_title_, help_text_);
    }

} // namespace rct3::ui::screens::front
