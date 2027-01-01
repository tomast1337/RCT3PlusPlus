// SPDX-License-Identifier: GPL-3.0-or-later
//
// The round panel in the bottom-right corner of the park view that tells about one thing at a time: an
// attraction, and later a person. A disc holds a view of the thing; its tabs sit on a ring round the disc,
// each at its own place on the ring; the open tab's content slides out to the left of the disc in a strip
// with rounded ends. A small button under the disc closes the panel. The panel never moves.
//
// The panel does not know what it tells about. The owner gives it the tabs with show(), hears which tab the
// player picked through take_picked(), fills body() with that tab's content and gives its size with
// set_body_size(). Showing other tabs replaces the old ones, so only one thing is ever told about.
//
// Which corner a panel stands in and how far from the screen's edges is the layout file's: read_info_panel
// takes a part of kind "round_panel" into the panel's style.
#pragma once

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/layout.hpp"
#include "ui/panel_look.hpp"
#include "ui/screens/info/stall_menu.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/colour_palette.hpp"
#include "ui/widgets/dropdown.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/line_plot.hpp"
#include "ui/widgets/paint_button.hpp"
#include "ui/widgets/slider.hpp"
#include "ui/widgets/spinner.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::ui::screens::info
{

    namespace info_panel
    {
        /// From the screen's edges to the disc, where the layout file says nothing else; the build panels in the
        /// other corner keep to it.
        inline constexpr f32 kDiscMargin = 18;
    } // namespace info_panel

    inline constexpr std::string_view kInfoPanelPart = "park.info_panel";
    inline constexpr std::string_view kPlacingPanelPart = "park.placing_panel";
    inline constexpr std::string_view kDesignPlacingPanelPart = "park.design_placing_panel";

    /// The panel's frame drawn in code: the colours and measures of its shapes, in units. The strip is a slab
    /// with a round top-left corner and a darker band along its top; the disc is flat on the left, where it
    /// joins the strip, and round on the right, with the band running on into its top-left corner and a rim
    /// round the view. Both cast a hard shadow down and to the right.
    struct CodedInfoPanel
    {
        Color body { };      ///< Of the strip below its band
        Color band { };      ///< Along the top of the strip and the disc
        Color disc { };      ///< Of the disc and its rim
        Color view_back { }; ///< In the round view when it shows nothing
        Color shadow = hex("#00000080");
        f32 band_height = 18;
        f32 corner = 11;      ///< Of the strip's top corners
        f32 rim = 10.5f;      ///< Of the ring round the view; what it holds is a touch wider than the view
        f32 strip_shadow = 3; ///< Of the strip's own rectangle, taken by its shadow on the right and bottom
        /// Behind a page of lines, a line below the band and from the strip's open end to the ring's tabs: a
        /// notebook's margin at the open end, then the lines in a box ruled on its margin side and below, every other
        /// one striped.
        Color paper { };
        Color stripe { };
        Color margin { };
        Color rule { };    ///< The box's lines, two on the margin's side
        Color divider { }; ///< Between the parts of a page of tools
        f32 paper_margin = 16;
        f32 paper_bottom = 9;  ///< Of the strip left below the paper
        f32 paper_corner = 16; ///< Of its bottom corner by the tabs
    };

    struct InfoPanelStyle
    {
        PanelLook look = PanelLook::Texture; ///< Whether the frame comes from the skins below or from `coded`
        CodedInfoPanel coded;
        std::string disc;                    ///< Behind the view, fully opaque
        std::string glass;                   ///< Over the view, faint
        std::string rim;                     ///< Round the right of the disc
        std::string shadow;                  ///< Under the disc
        std::string rim_shadow;              ///< Under the rim
        std::string strip;                   ///< Behind a tab's content, stretched in nine parts
        std::string close_icon;              ///< On the close button
        std::string tab_face;                ///< Behind each tab's icon
        widgets::PaintButtonStyle paint;     ///< Of a paint tab; its face is tab_face
        widgets::ColourPaletteStyle palette; ///< Of the colours a paint tab opens
        usize palette_count = 32;
        usize palette_columns = 8;
        widgets::SpinnerStyle spinner;                                                         ///< Of a page's number controls
        widgets::SliderStyle bar { .rail = { }, .thumb = { }, .thumb_width = 0, .bar = true }; ///< Of its bars set by pressing along them
        std::string stamp;                                                                     ///< A passport stamp's skin, tinted in its ink
        StallMenuStyle menu;                                                                   ///< Of a stall's menu
        widgets::DropdownStyle dropdown;                                                       ///< Of its lists
        std::string tick_box;                                                                  ///< Of its ticks
        std::string tick;
        std::string button;              ///< Behind its buttons' text
        Color section_colour { };        ///< Of a section button's text
        Color picked_section_colour { }; ///< Of the shown section's
        Color bar_back { };              ///< Of a line's bar, behind its filled part
        Color title_selection { };       ///< Behind the title's text while selected, on the band
        f32 glass_alpha = 0.15f;
        /// In the bottom-left corner instead, turned the other way: tabs mirrored, the strip on the right.
        /// Drawn only in code.
        bool left = false;
        Point margin { info_panel::kDiscMargin, info_panel::kDiscMargin }; ///< From the corner's two screen edges to the disc
        f32 raise = 0;                                                     ///< Of the disc and its close button, clear of what stands below them
        Color text_colour { };
        Color paper_text_colour { }; ///< Of a page on paper
        std::string hide_icon;       ///< On the button in the band that puts the strip away, pointing at the disc
        /// The colours of a graph's series, in turn. Chosen by eye, as the game draws a ride's graph: speed red, height
        /// green, vertical forces blue, lateral purple.
        std::vector<Color> series_colours { hex("#ff3333"), hex("#007f00"), hex("#3333ff"), hex("#7f007f") };
    };

    /// Takes into `style` what the layout's `part` says of a round panel: its corner (left), its margin and its
    /// hide_icon. An error when the part is not a round_panel with a place in a bottom corner.
    [[nodiscard]] std::expected<void, std::string> read_info_panel(const InterfaceLayout* layout, std::string_view part, InfoPanelStyle* style);

    /// One of the small buttons that fan out from a tab that offers choices instead of a page.
    struct InfoChoice
    {
        std::string icon;
        std::u16string help;
        bool enabled = true;
    };

    /// A tab: its icon, its help, and its place on the ring. A tab with choices opens them round itself
    /// when pressed, and an action tab does something at once; neither is ever the open tab.
    struct InfoTab
    {
        std::string icon;
        std::u16string help;
        i32 slot = 0;
        std::vector<InfoChoice> choices;
        bool action = false;
        /// A paint tab's pots, each with its colour; pressing a pot opens colours to pick for it. The tab's icon
        /// is the pots'.
        std::vector<usize> paints;
        usize colours = 0; ///< To pick from for its pots; 0 for the panel's own count
    };

    /// A colour the player picked for a paint tab's pot.
    struct InfoPaint
    {
        usize tab = 0;
        usize pot = 0;
        usize colour = 0;
    };

    namespace info_panel
    {
        inline constexpr f32 kDisc = 128;       ///< Width and height of the disc
        inline constexpr f32 kShadowOffset = 3; ///< Of the shadows, right and down
        /// Across the round view of the thing, centred on the disc, within the disc's plain middle.
        inline constexpr f32 kView = 106;
        inline constexpr units::Seconds kDoubleClick { 0.4f }; ///< Between two presses on the view that make a double click
        inline constexpr f32 kRingRadius = 72;                 ///< From the disc's middle to the tabs' middles
        inline constexpr f32 kFirstAngle = 42;                 ///< Degrees up from the right, of slot 0
        inline constexpr f32 kSlotAngle = 32;                  ///< Between neighbouring slots, going round to the left
        inline constexpr f32 kTabSize = 28;                    ///< A tab's face at rest
        inline constexpr f32 kTabGrown = 40;                   ///< Under the pointer
        inline constexpr f32 kIconSize = 40;                   ///< Of the tab icons' own pictures
        inline constexpr f32 kCloseSize = 14;
        inline constexpr f32 kHideSize = 12;                    ///< The button that puts the strip away
        inline constexpr f32 kHideInset = 4;                    ///< From the strip's open end and the band's top
        inline constexpr f32 kTitleLeft = 20;                   ///< Of the title, clear of that button
        inline constexpr f32 kCloseRight = 9;                   ///< From the screen's right edge
        inline constexpr f32 kCloseBottom = 9;                  ///< From the screen's bottom edge
        inline constexpr f32 kStripOverlap = 13;                ///< Of the strip under the disc
        inline constexpr Color kUnheldPicture = hex("#a0a0a0"); ///< Multiplies a flat button's picture but the held one's; chosen by eye
        inline constexpr f32 kStripExtra = 40;                  ///< Of the strip's width beyond its content's
        inline constexpr f32 kStripNarrowest = 136;
        inline constexpr f32 kStripHeight = 130;                                ///< Of the strip, whatever its content
        inline constexpr f32 kBodyLeft = 24;                                    ///< Of the content, from the strip's left edge, past the paper's margin
        inline constexpr f32 kBodyTop = 22;                                     ///< From the strip's top edge, below its band
        inline constexpr f32 kBodyBottom = 12;                                  ///< From the strip's bottom edge
        inline constexpr f32 kBodyView = kStripHeight - kBodyTop - kBodyBottom; ///< Of the content in sight
        inline constexpr f32 kPageWidth = 360;                                  ///< Of a page of lines
        inline constexpr f32 kLineHeight = 15;
        inline constexpr f32 kBarWidth = 130;     ///< Of a line's bar
        inline constexpr f32 kValueColumn = 185;  ///< From the page's left edge to where values start
        inline constexpr f32 kSectionHeight = 15; ///< Of the row of section buttons
        inline constexpr f32 kPlotHeight = 64;
        inline constexpr f32 kAxisWidth = 76;      ///< Of the numbers left of a graph
        inline constexpr f32 kAxisPlotHeight = 40; ///< Of a graph with numbers, leaving room for its times and two rows of controls
        inline constexpr f32 kPairGap = 6;         ///< Between the two half lines of a row
        inline constexpr f32 kRingReach = 30;      ///< Of the page's right end, under the ring's tabs
        inline constexpr f32 kChoiceSize = 22;     ///< A choice button
        inline constexpr f32 kChoiceIconScale = 0.7f;
        inline constexpr f32 kChoiceRadius = 26; ///< From the tab's middle to its choices'
        /// Radians either side of the line out from the disc through the tab, for two and for three choices.
        inline constexpr f32 kTwoChoiceSpread = 0.38f;
        inline constexpr f32 kThreeChoiceSpread = 0.76f;
        inline constexpr f32 kPaletteGap = 4;     ///< Between a paint tab and the colours it opens
        inline constexpr f32 kScreenMargin = 4;   ///< Kept between the colours and the screen's edges
        inline constexpr f32 kControlHeight = 15; ///< Of a row holding a control
        inline constexpr f32 kTickSize = 13;
        inline constexpr f32 kPaintSize = 26;               ///< Of a page's pots
        inline constexpr f32 kNumberWidth = 70;             ///< Of a page's spinners
        inline constexpr f32 kChoiceWidth = 140;            ///< Of a page's lists
        inline constexpr f32 kLineIcon = 12;                ///< Of the picture before a line, such as a thought's face
        inline constexpr f32 kLineIconGap = 4;              ///< Between that picture and the line's text
        inline constexpr f32 kToggleSize = 20;              ///< A task's toggle, at its pictures' own size, over its line
        inline constexpr f32 kToggleInset = 40;             ///< Chosen by eye: a task's toggle short of the page's end, as the game's sits
        inline constexpr f32 kScrollStep = 2 * kLineHeight; ///< Down the page for a notch of the wheel
        inline constexpr f32 kScrollGap = 2;                ///< Between the scroll bar and the paper's end
        inline constexpr f32 kStampSize = 38;               ///< Of a passport stamp, its picture's own size
        inline constexpr f32 kStampPage = 80;               ///< Chosen by eye: of the page the stamps sit on, two stamps high
    } // namespace info_panel

    struct InfoLine
    {
        std::u16string label;
        std::u16string value;
        bool half = false;                 ///< Short enough to share its row with the next half line
        std::string name = { };            ///< Its widgets' name: the label's string key, to find where it is made by
        std::optional<f32> bar { };        ///< 0 to 1: its value sits on a bar filled that far
        Color bar_colour = hex("#40c040"); ///< The bar's filled part
        std::string icon = { };            ///< Skin before the label, such as a thought's face
        std::string value_icon = { };      ///< Skin in the value column, such as a mood's face
        bool plain = false;                ///< With no value: a line of text across the page, not a heading
        bool large = false;                ///< In the large font, as a page's title; with an icon, on a band over the lines below it
        std::optional<bool> ticked { };    ///< A tick box at the line's end, ticked or not, as a goal met has
    };

    struct InfoSeries
    {
        std::u16string name;
        std::vector<f32> values; ///< Oldest first
        std::string key = { };   ///< Its name's string key, which its widget is named by
        bool shown = true;       ///< Drawn, or left out while keeping its colour
        f32 full = 0;            ///< Top of its scale; 0 to work it out from its values (see LinePlot)
        bool centred = false;    ///< Its scale has zero across the middle
        /// Numbers up the graph's left, top first, when it is the series in focus.
        std::vector<std::u16string> axis = { };
        /// Each value in words, oldest first, read out when the pointer is over it; none for a graph without a
        /// readout.
        std::vector<std::u16string> readings = { };
    };

    /// A mark along the bottom of a graph, `back` samples before the newest one; one with a label is longer.
    struct InfoTick
    {
        f32 back = 0;
        std::u16string label = { };
    };

    enum class InfoControlKind : u8
    {
        Number, ///< A spinner
        Choice, ///< A list to pick from
        Tick,   ///< A tick box, ticked when the value is not 0; with an icon, a toggle of that skin family instead
        Button, ///< Pressed for its value, which is 0
        Paint,  ///< Pots of colours, each opening the colours to pick from
        Text,   ///< A line to type in, told when Enter is pressed
        Words,  ///< Its label alone, across its column
        Bar,    ///< A bar filled from the left as far as the value, set by pressing along it
    };

    /// Something on a page the player can change, on a row of its own under the lines: its label on the left,
    /// the control in the value column. The owner tells the controls apart by their ids.
    struct InfoControl
    {
        i32 id = 0;
        std::string name; ///< Its widget's name: a string key from where it is made, to find it by
        InfoControlKind kind = InfoControlKind::Number;
        std::u16string label { };
        i32 value = 0; ///< The number, the item picked, whether ticked, or whether a button is held down
        i32 minimum = 0;
        i32 maximum = 0;
        i32 step = 1;
        i32 decimals = 0;                      ///< Of a number shown with a point, such as money in hundredths
        std::vector<std::u16string> items { }; ///< Of a list
        std::u16string text { };               ///< On a button, typed, or a number's unit after it
        /// A number's value in words, such as money, in the value column with only the arrows after it, its row
        /// a line high like the lines'; empty to type the number in a field.
        std::u16string shown { };
        std::string icon { };          ///< A button's picture, instead of text
        std::vector<usize> paints { }; ///< The colour of each pot
        bool enabled = true;
        /// On the row of the control before it, after it, instead of on a row of its own.
        bool beside = false;
        /// A picture button drawn as its picture alone, no face behind it, held down by being lit among the dimmed.
        bool flat = false;
        i32 column = 0;                  ///< 0 the page's left, or all of it; 1 its right half
        f32 width = 0;                   ///< Of the control itself, and the height of a picture button; 0 for its kind's own
        std::u16string help { };         ///< Shown under the pointer
        std::optional<Color> colour { }; ///< Of its label, instead of the panel's text colour
        std::optional<usize> series { }; ///< The graph's series whose colour its label takes
    };

    /// A change the player made to a page's control: the control's id and its new value. For pots, `pot` is the
    /// one painted and `value` its colour.
    struct InfoChange
    {
        i32 id = 0;
        i32 value = 0;
        usize pot = 0;
        std::u16string text; ///< Typed
    };

    /// A stamp on a passport's page: its ink, and where it sits on the page, 0..1 across and down.
    struct InfoStamp
    {
        Color colour { };
        f32 x = 0;
        f32 y = 0;
    };

    /// A tab's content: a title, a row of buttons for its sections when it has more than one, lines of a
    /// label and a value, a note under them and a graph.
    struct InfoPage
    {
        std::u16string title;
        std::u16string heading; ///< Under the title, such as what kind of thing it is
        std::vector<std::u16string> sections;
        usize section = 0;         ///< The one shown
        bool section_list = false; ///< Picked from a list instead of a row of words
        std::vector<InfoLine> lines;

        std::u16string note;
        std::vector<InfoStamp> stamps; ///< Over the note, on a passport's page
        std::vector<InfoSeries> graph;
        /// Numbers up the graph's left, top first, evenly apart from its top to its bottom; with them, the names
        /// under the graph are left to the controls.
        std::vector<std::u16string> graph_axis;
        std::vector<InfoTick> graph_ticks;
        std::optional<f32> graph_now { };        ///< Where the ride's first train is on the graph, samples before its newest
        std::vector<InfoControl> controls;       ///< Under the note
        std::optional<usize> controls_after { }; ///< How many lines go over the controls; all when empty
        f32 width = 0;                           ///< Of the page; 0 for info_panel::kPageWidth
        /// A stall's menu, under the controls; its changes come as the controls' do, by StallMenuView::ids.
        std::optional<StallMenuView> menu { };
        f32 menu_height = 0;
        bool bare = false; ///< Straight on the strip, with no paper under it, as a worker's details are
    };

    /// A widget's name from the string key of what it shows and its part, such as "Park_Name_value", so a search
    /// for the key finds where it is made; by its place, such as "value3", for what has no key.
    [[nodiscard]] inline std::string keyed_name(std::string_view key, std::string_view part, usize index)
    {
        if (key.empty())
            return std::format("{}{}", part, index);
        return part.empty() ? std::string(key) : std::format("{}_{}", key, part);
    }

    /// The middle of the tab at `slot`, from the middle of the disc, with y down.
    [[nodiscard]] Point info_tab_offset(i32 slot);
    /// The middle of choice `i` of `count` round the tab at `slot`, from the tab's middle, with y down.
    [[nodiscard]] Point info_choice_offset(i32 slot, usize i, usize count);

    class InfoPanel : public Widget
    {
    public:
        InfoPanel(std::string name, InfoPanelStyle style);

        /// Takes a new look, say from a layout read again, keeping what it shows.
        void restyle(InfoPanelStyle style);

        /// Opens the panel with `tabs`, the one at `picked` open; none when `picked` is past them.
        void show(std::vector<InfoTab> tabs, usize picked);
        void hide();
        [[nodiscard]] bool showing() const
        {
            return visible;
        }

        /// The tab the player opened since the last call.
        [[nodiscard]] std::optional<usize> take_picked()
        {
            return std::exchange(picked_now_, std::nullopt);
        }
        /// The section of the page the player asked for since the last call.
        [[nodiscard]] std::optional<usize> take_section()
        {
            return std::exchange(section_now_, std::nullopt);
        }
        /// The action tab the player pressed since the last call.
        [[nodiscard]] std::optional<usize> take_action()
        {
            return std::exchange(action_now_, std::nullopt);
        }
        /// A choice picked on one of the tabs.
        struct TabChoice
        {
            usize tab { };
            usize choice { }; ///< Among the tab's own
        };
        /// The choice the player made since the last call.
        [[nodiscard]] std::optional<TabChoice> take_choice()
        {
            return std::exchange(choice_now_, std::nullopt);
        }
        /// Whether the round view was pressed twice in quick succession (a double click) since the last call.
        [[nodiscard]] bool take_view_double_click()
        {
            return std::exchange(view_double_, false);
        }
        void on_press(Point p) override;
        /// A change the player made to a control on the page since the last call.
        [[nodiscard]] std::optional<InfoChange> take_change()
        {
            return std::exchange(change_now_, std::nullopt);
        }
        /// The widget of the page's control `id`, if the page has it.
        [[nodiscard]] std::optional<Widget&> control(i32 id) const;
        /// The colour the player picked for a paint tab since the last call.
        [[nodiscard]] std::optional<InfoPaint> take_paint()
        {
            return std::exchange(paint_now_, std::nullopt);
        }
        /// The paint tab whose colours are out, if any.
        [[nodiscard]] std::optional<usize> painting() const
        {
            return painting_;
        }
        [[nodiscard]] std::optional<widgets::ColourPalette&> palette() const
        {
            return core::maybe(palette_);
        }
        /// Puts the colours away, as when the player presses elsewhere.
        void close_palette();

        /// The tab whose choices are out, if any.
        [[nodiscard]] std::optional<usize> choosing() const
        {
            return choosing_;
        }
        [[nodiscard]] widgets::Button& choice(usize i) const
        {
            return *choices_.at(i);
        }
        /// True once after the player closed the panel.
        [[nodiscard]] bool take_closed()
        {
            return std::exchange(closed_, false);
        }
        [[nodiscard]] usize picked() const
        {
            return picked_;
        }

        /// Where the open tab's content goes; the owner empties and fills it.
        [[nodiscard]] Widget& body() const
        {
            return *body_;
        }
        /// The size of the open tab's content; the strip fits round it.
        void set_body_size(f32 width, f32 height);
        /// Lays plain paper behind the body the owner fills, from just before it to the strip's end, rounded on
        /// the side towards the disc, as the game's tool pages sit on.
        void set_paper(bool on)
        {
            plain_paper_ = on;
        }
        /// Fills the body with `page`: its title in the band along the strip's top, its lines in two columns, the
        /// values clear of the widest label, its note and its controls, each clear of its label. A page sits on paper,
        /// striped where it has lines, in dark text. An empty page hides the strip.
        void show_page(const InfoPage* page);
        /// Writes the values, bars and wordings of `page` over those of the page shown, leaving its controls as the
        /// player has them: for a page that follows the running park. Lines and wordings the page shown lacks are
        /// left out.
        void show_values(const InfoPage* page);
        /// Moves the line on the page's graph that marks where a train is, as InfoPage::graph_now, without building
        /// the page again.
        void mark_graph(std::optional<f32> now);

        /// Shows the picture `texture` in the round view on the disc; 0 shows the plain disc.
        void show_view(TextureId texture)
        {
            view_ = texture;
        }
        /// Writes `text` across the middle of the round view, such as the price of what is being built.
        void show_view_text(std::u16string text);
        [[nodiscard]] Rect disc() const;
        /// The square the round view fits in.
        [[nodiscard]] Rect view() const;
        [[nodiscard]] Rect strip() const;
        /// Whether the strip is out: the page has content and the player has not put it away with the arrow in its
        /// band. Picking a tab brings it back.
        [[nodiscard]] bool strip_shown() const
        {
            return body_width_ > 0 && !tucked_;
        }
        [[nodiscard]] widgets::Button& tab(usize i) const
        {
            return *tabs_.at(i);
        }
        [[nodiscard]] usize tab_count() const
        {
            return tabs_.size();
        }

        /// The disc and the strip stop the pointer; the rest of the screen lets it through.
        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        [[nodiscard]] bool covers(Point p) const override;
        /// Scrolls a page taller than the strip.
        bool on_wheel(Point notches) override;
        void update(const UpdateContext& context) override;
        void draw(DrawContext& context) const override;

    private:
        void place();
        [[nodiscard]] Color series_colour(usize i) const
        {
            return style_.series_colours.empty() ? style_.text_colour : style_.series_colours[i % style_.series_colours.size()];
        }
        /// Places the lines' values and the controls across the page, measuring the labels with `font`, or
        /// guessing at their widths without one.
        void place_page(std::optional<const font::Font&> font);
        void draw_skins(DrawContext* context) const;
        void draw_coded(DrawList* list) const;
        void mark_picked();
        void open_choices(usize tab);
        void close_choices();
        void open_palette(usize tab, usize pot);
        void open_page_palette(usize control, usize pot);
        void read_controls();
        /// Moves the page's widgets up by `by`, on from where they are.
        void scroll_by(f32 by);

        InfoPanelStyle style_;
        std::vector<widgets::Button*> tabs_;
        std::vector<i32> slots_;
        std::vector<std::vector<InfoChoice>> tab_choices_;
        std::vector<widgets::Button*> choices_;
        std::optional<usize> choosing_;
        std::vector<widgets::PaintButton*> paints_; ///< Of each tab, its pots when it is a paint tab
        std::vector<usize> paint_colours_;          ///< Of each tab, InfoTab::colours
        widgets::ColourPalette* palette_ = nullptr;
        std::optional<usize> painting_;
        usize painting_pot_ = 0;
        std::optional<InfoPaint> paint_now_;
        /// A control of the page, with its widget.
        struct PageControl
        {
            InfoControl control { };
            Widget* widget = nullptr;
        };
        /// The page's controls; the colours are out for a page's pots when painting_page_ is set (the control)
        /// instead of painting_.
        std::vector<PageControl> controls_;
        std::optional<usize> painting_page_;
        std::optional<InfoChange> change_now_;
        StallMenu* menu_ = nullptr;
        std::optional<units::Seconds> since_view_press_; ///< Since the first press of a pair on the round view
        bool view_double_ = false;
        std::optional<TabChoice> choice_now_;
        std::vector<widgets::Button*> sections_;
        widgets::Dropdown* section_list_ = nullptr; ///< When the page picks its sections from a list
        /// A line of the page with a value, whose value lines up with the others clear of the widest label.
        struct ValueRow
        {
            widgets::Label* label = nullptr;
            widgets::Label* value = nullptr;
            Widget* bar = nullptr; ///< Under the value when it has one, with its filled part
            Widget* filled = nullptr;
            f32 fill = 0;
        };
        std::vector<ValueRow> value_rows_;
        /// Where each of controls_ sits down the page, set as the page is filled; across is set by place_page.
        struct ControlRow
        {
            widgets::Label* label = nullptr;
            usize column = 0;
            f32 y = 0;
            f32 height = 0;
            widgets::Label* shown = nullptr; ///< InfoControl::shown, when it has one
        };
        std::vector<Widget*> value_icons_; ///< InfoLine::value_icon's, put in the value column by place_page
        std::vector<ControlRow> control_rows_;
        f32 page_width_ = 0;
        bool measured_ = false; ///< Whether place_page has run with the fonts since the page was shown
        std::optional<usize> section_now_;
        widgets::Button* close_ = nullptr;
        widgets::Button* hide_ = nullptr;
        bool tucked_ = false; ///< The strip put away by the player
        bool paper_ = false;  ///< The page sits on paper
        bool plain_paper_ = false;
        bool striped_ = false;              ///< Its lines are striped; a note alone sits in a plain box down the paper
        f32 scroll_ = 0;                    ///< How far the page's widgets are moved up; the bar's position, once followed
        widgets::ScrollBar* bar_ = nullptr; ///< Beside a page taller than the strip
        Widget* body_ = nullptr;
        widgets::Label* title_ = nullptr; ///< The page's, in the band
        widgets::Label* view_text_ = nullptr;

        usize picked_ = 0;
        std::optional<usize> picked_now_;
        std::optional<usize> action_now_;
        std::vector<bool> actions_; ///< Of each tab, whether it acts at once
        bool closed_ = false;
        f32 body_width_ = 0;
        TextureId view_ = 0;
        f32 body_height_ = 0;
    };

} // namespace rct3::ui::screens::info
