// SPDX-License-Identifier: GPL-3.0-or-later
//
// The front screen: the game's main menu and the menus under it, laid out as in layout.hpp. Which menus there
// are is the code's; what each holds, in what order, with what pictures and strings, and what each button does
// is data: the "front" part of the layout file (ui/layout.hpp).
//
// Each menu is a short list of round picture buttons. A button either opens another menu, whose buttons fly
// in along the circle while the old ones move out of the way, or asks for something the front screen does
// not do itself (start a game, open the options); the owner takes those with take_request(). Back returns
// to the menu before, and Escape does the same; on the first menu Escape asks to quit. Quit is a request, so
// the owner can ask first.
//
// Resting the pointer on a button shows its name and a line of help along the bottom of the screen; the
// names also show in the boxes beside the buttons once they have arrived.
//
// All text comes from the game's string table by key, and every picture is a skin by the game's name for
// it; what is missing is left out.
#pragma once

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/layout.hpp"
#include "ui/screens/front/layout.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::front
{

    namespace front_screen
    {
        // The artwork's skins (layout.hpp says where each goes).
        inline constexpr std::string_view kBandTopSkin = "FrontScreen_TopLeft";
        inline constexpr std::string_view kBandBottomSkin = "FrontScreen_BottomLeft";
        inline constexpr std::string_view kStripRightSkin = "FrontScreen_BottomRight";
        inline constexpr std::string_view kPatchSkin = "FrontScreen_IconCircle_Back";
        inline constexpr std::string_view kBandEndSkin = "FrontScreen_Triangle";
    } // namespace front_screen

    enum class FrontMenu : u8
    {
        Main,
        Play,
        Tools,
        Sandbox,
        CustomScenario,
        Campaigns, ///< Which game's career to play: the original or an expansion
        Tutorials, ///< Likewise for the tutorials
        Count_,
    };
    inline constexpr usize kFrontMenuCount = static_cast<usize>(FrontMenu::Count_);

    /// What a button does.
    enum class FrontAction : u8
    {
        OpenMenu,
        Options,
        PeopleDesigner,
        ScenarioEditor,
        CoasterDesigner,
        BuildingDesigner,
        NewSandbox,
        LoadSandbox,
        NewCustomScenario,
        LoadCustomScenario,
        Campaign, ///< Of `pack`
        Tutorial, ///< Of `pack`
        Quit,
    };

    struct FrontEntry
    {
        std::string label_key; ///< The button's name
        std::string help_key;  ///< Its line of help; may be empty
        std::string icon;      ///< Skin
        FrontAction action = FrontAction::OpenMenu;
        FrontMenu menu = FrontMenu::Main; ///< For OpenMenu
        i32 pack = 0;                     ///< For Campaign and Tutorial: 0 the original game, then each expansion
    };

    struct FrontMenuInfo
    {
        FrontMenu parent = FrontMenu::Main;
        std::vector<FrontEntry> entries;
        std::string title_key; ///< Shown on the bottom strip while no button is under the pointer
    };

    /// What each menu is called in a layout file, in the order of FrontMenu.
    inline constexpr std::array<std::string_view, kFrontMenuCount> kFrontMenuNames = { "Main", "Play", "Tools", "Sandbox", "CustomScenario", "Campaigns", "Tutorials" };
    inline constexpr std::string_view kFrontPart = "front";

    /// Every menu, by FrontMenu.
    struct FrontMenus
    {
        std::array<FrontMenuInfo, kFrontMenuCount> of_menu { };
    };

    /// The menus the "front" part of `layout` lists (the file says how). An error when a menu is unknown, not
    /// there exactly once or holds no button or more than the ring has places for, when a button lacks its
    /// icon or label or does something no front screen can, or when a menu opened is not a child of the one
    /// that opens it.
    [[nodiscard]] std::expected<FrontMenus, std::string> read_front_menus(const InterfaceLayout* layout);

    inline constexpr i32 kExpansionCount = 2;

    /// What the owner is asked to do.
    struct FrontRequest
    {
        FrontAction action = FrontAction::Options;
        i32 pack = 0;

        friend bool operator==(const FrontRequest&, const FrontRequest&) = default;
    };

    /// A round button: its background stays put, the picture on it grows while the pointer is over it.
    class FrontButton : public widgets::Button
    {
    public:
        using widgets::Button::Button;
        /// Draw the picture at its own size times icon_scale, centred and growing with the face, instead
        /// of filling the face.
        bool icon_own_size = false;

        /// The front screen's buttons click as the pointer passes over them, as in the game.
        [[nodiscard]] bool clicks_on_hover() const override
        {
            return true;
        }
        void draw(DrawContext& context) const override;

    protected:
        void draw_icon(DrawContext* context, Color tint) const;
    };

    /// The front screen's artwork, shared with the screens that stand in for it: the bands and the bottom
    /// strip; the arc and the logo; the two lines along the bottom strip.
    void draw_front_bands(DrawContext* context, const front_screen::Frame* frame);
    void draw_front_arc(DrawContext* context, const front_screen::Frame* frame, std::string_view logo);
    void draw_front_help(DrawContext* context, const front_screen::Frame* frame, std::u16string_view title, std::u16string_view text);
    /// The logo's skin for `language`.
    [[nodiscard]] std::string front_logo(std::string_view language);

    /// The expansion packs the strings name: a guess at which are installed, as their names come with them.
    [[nodiscard]] std::array<bool, kExpansionCount> named_expansions(const StringTable* strings);

    class FrontScreen : public Widget
    {
    public:
        /// `expansions` says which expansion packs are installed; the others' buttons are disabled and
        /// their badges not shown. `language` picks the logo.
        /// `menus`: what read_front_menus() makes of the layout file.
        FrontScreen(std::string name, FrontMenus menus, const StringTable* strings, std::array<bool, kExpansionCount> expansions, std::string_view language);

        [[nodiscard]] const FrontMenuInfo& menu_info(FrontMenu menu) const
        {
            return menus_.of_menu.at(static_cast<usize>(menu));
        }

        [[nodiscard]] FrontMenu current() const
        {
            return current_;
        }
        /// Opens `menu` as if its button had been pressed: its parent moves out, its buttons fly in.
        void open(FrontMenu menu);
        /// Back to the parent menu; nothing on the main menu.
        void back();
        /// Puts every button where it is going and shows the labels, skipping the animation; for a screen
        /// built again in place of one already shown.
        void settle();

        [[nodiscard]] std::optional<FrontRequest> take_request();

        /// The button of entry `index` of `menu`; null when there is none.
        [[nodiscard]] std::optional<FrontButton&> button(FrontMenu menu, usize index) const;
        [[nodiscard]] FrontButton& back_button() const
        {
            return *back_;
        }
        [[nodiscard]] FrontButton& quit_button() const
        {
            return *quit_;
        }
        /// The name shown in the box beside button `index`, and how far it has faded in (0 to 1).
        [[nodiscard]] std::u16string_view label(usize index) const;
        [[nodiscard]] f32 label_alpha(usize index) const;
        /// Puts other lines of help along the bottom until the next update, for what is shown over the screen.
        void show_help(std::u16string title, std::u16string text);
        /// The two lines of help along the bottom.
        [[nodiscard]] std::u16string_view help_title() const
        {
            return help_title_;
        }
        [[nodiscard]] std::u16string_view help_text() const
        {
            return help_text_;
        }

        bool on_key(const KeyPress& key) override;
        void update(const UpdateContext& context) override;
        void draw(DrawContext& context) const override;

        /// Lay the design out at one scale (layout.hpp), for a backdrop drawn in code.
        bool round = false;

    private:
        struct MenuButton
        {
            FrontButton* button = nullptr;
            const FrontEntry* entry = nullptr;
            front_screen::Polar at = front_screen::kStart;
            bool arrived = false;
        };
        struct Badge
        {
            Widget* widget = nullptr;
            std::string skin;
        };

        [[nodiscard]] front_screen::Polar goal(FrontMenu menu, usize index) const;
        void clear_labels();

        FrontMenus menus_;
        const StringTable& strings_;
        std::string logo_;
        std::array<std::vector<MenuButton>, kFrontMenuCount> buttons_;
        FrontButton* back_ = nullptr;
        FrontButton* quit_ = nullptr;
        std::vector<Badge> badges_;
        FrontMenu current_ = FrontMenu::Main;
        std::optional<FrontMenu> parent_; // Moved out, while a child of it is open
        std::array<std::u16string, front_screen::kMaxMenuEntries> labels_;
        std::array<f32, front_screen::kMaxMenuEntries> label_alpha_ { };
        std::u16string help_title_;
        std::u16string help_text_;
        std::vector<FrontRequest> requests_;
    };

} // namespace rct3::ui::screens::front
