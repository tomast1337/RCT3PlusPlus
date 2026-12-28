// SPDX-License-Identifier: GPL-3.0-or-later
//
// panel-look: draws each panel whose frame can be drawn in code both ways, from the game's skins and as coded
// shapes, and measures how far apart the two look. A check for moving panels off the game's pictures: a coded
// frame should read as the same panel before its style switches to it.
//
//   panel-look [--out DIR] [--scale S] [--threshold T] [--game PATH] [PANEL...]
//
// The skins come from the installed game (RCT3PP_GAME_PATH, or --game). Without PANEL names every panel is
// drawn; --list prints their names. For each panel, DIR (default build/panel-look, which git ignores) gets
// PANEL.texture.png, PANEL.coded.png and PANEL.diff.png, the difference brightened to be seen. Both are
// drawn on the CPU (ui/draw_list_painter.hpp) over a plain background, at S pixels per unit (default 1, the
// size the game draws them).
//
// The score is the mean difference of red, green and blue, 0 to 255, over the pixels either look colours.
// The tool also prints the share of those pixels that differ by more than a quarter. A panel scoring above
// T (default 12) is flagged, and the tool then exits with 1. The pictures hold game art: keep them out of git.
#include "config/game/install.hpp"
#include "core/types.hpp"
#include "image/png_encoder.hpp"
#include "logging/log.hpp"
#include "ui/desktop.hpp"
#include "ui/draw_list_painter.hpp"
#include "ui/game_style.hpp"
#include "ui/skin/set.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    // Reports go out as plain lines, problems to standard error.
    const rct3::logging::Logger out = rct3::logging::logger("panel-look");
} // namespace

namespace
{

    using namespace rct3;
    using ui::PanelLook;

    // Behind both looks: a muted green-brown, near the park's ground the panels usually sit on.
    constexpr ui::Color kBackground = ui::hex("#6b6a4a");

    struct Assets
    {
        ui::skin::SkinLibrary skins;
        ui::PainterTextures textures;
        ui::font::FontSet fonts; // Empty: frames draw no text
    };

    // A panel to compare: the size of the picture in units, and how to draw its frame in a look.
    struct PanelCase
    {
        std::string_view name { };
        f32 width { };
        f32 height { };
        std::function<void(ui::DrawContext*, PanelLook, ui::Rect view)> draw { };
    };

    // The round panel in a corner, with a page of lines so the strip shows. Its style picks the look.
    void draw_info_panel(ui::DrawContext* context, PanelLook look, ui::Rect view)
    {
        const ui::Palette& palette = ui::builtin_palette();
        ui::screens::info::InfoPanelStyle style = ui::game_skins::info_panel_style(&palette);
        style.look = look;
        ui::Desktop desktop;
        auto& panel = desktop.root().add<ui::screens::info::InfoPanel>("info", style);
        panel.show({ }, 0);
        panel.set_body_size(ui::screens::info::info_panel::kPageWidth, 60);
        desktop.layout(view);
        // The frame alone: tabs, the close button and the page are pictures and text either way.
        panel.draw(*context);
    }

    // The other panels take their look from the skins: the coded look gives the library their frames.
    void draw_skin_at(ui::DrawContext* context, std::string_view skin, std::initializer_list<ui::Rect> rects)
    {
        for (const ui::Rect& r : rects)
            ui::skin::draw_skin(&context->list, context->skins.find(skin), r);
    }

    void draw_lozenges(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        // A text button, a tab, a small square button and a tooltip of two lines.
        draw_skin_at(context, ui::game_skins::kTextButton, { { 8, 8, 128, 34 }, { 140, 8, 200, 32 }, { 212, 8, 242, 38 }, { 8, 48, 248, 96 } });
    }

    void draw_menus(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        draw_skin_at(context, ui::game_skins::kMenuBackground, { { 8, 8, 168, 138 }, { 180, 8, 290, 70 } });
    }

    void draw_selected_rows(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        // As tall as a list's row, and a menu bar's title.
        draw_skin_at(context, ui::game_skins::kSelectedRow, { { 8, 8, 168, 26 }, { 8, 34, 68, 52 }, { 80, 34, 190, 58 } });
    }

    void draw_button_faces(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        // At the size of the picture, of the tool row's items, swollen under the pointer, and small.
        draw_skin_at(context, ui::game_skins::kMenuButtonSmall, { { 8, 8, 40, 41 }, { 50, 8, 82, 40 }, { 92, 8, 128, 44 }, { 138, 8, 162, 32 } });
    }

    void draw_controls(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        // Each at its picture's size; the boxes, rails and riders also stretched as their widgets stretch them.
        using namespace ui::game_skins;
        draw_skin_at(context, kStandardBorder, { { 8, 8, 88, 40 } });
        draw_skin_at(context, kListBoxFocused, { { 96, 8, 176, 40 } });
        draw_skin_at(context, kButton, { { 184, 8, 214, 38 } });
        draw_skin_at(context, kTickbox, { { 222, 8, 234, 20 } });
        draw_skin_at(context, kVerticalRail, { { 8, 48, 23, 128 } });
        draw_skin_at(context, "VScrollBar_RiderUp", { { 8, 70, 23, 100 } });
        draw_skin_at(context, kScrollUp, { { 8, 48, 23, 63 } });
        draw_skin_at(context, kScrollDown, { { 8, 113, 23, 128 } });
        draw_skin_at(context, kHorizontalRail, { { 32, 48, 132, 63 } });
        draw_skin_at(context, "HScrollBar_RiderUp", { { 60, 48, 100, 63 } });
        draw_skin_at(context, kScrollLeft, { { 32, 48, 47, 63 } });
        draw_skin_at(context, kScrollRight, { { 117, 48, 132, 63 } });
        f32 x = 32;
        for (const std::string_view name : { "SquareArrowUp", "SquareArrowDown", "SquareArrowLeft", "SquareArrowRight", "SquareArrowUpDisabled", "SquareArrowDownDisabled" })
        {
            draw_skin_at(context, name, { { x, 72, x + 17, 89 } });
            x += 22;
        }
        draw_skin_at(context, kDropdownOpener, { { 32, 96, 49, 113 } });
        draw_skin_at(context, "ListBoxOpenerDisabled", { { 54, 96, 69, 111 } });
        draw_skin_at(context, kSpinnerUp, { { 76, 96, 96, 104 } });
        draw_skin_at(context, kSpinnerDown, { { 76, 104, 96, 112 } });
        draw_skin_at(context, "SpinnerUpDisabled", { { 102, 96, 122, 104 } });
        draw_skin_at(context, "SpinnerDownDisabled", { { 102, 104, 122, 112 } });
    }

    // Each at its picture's size in a row: the slider's thumb, a list heading's boxes, the colour picker's
    // rings and back.
    void draw_small_parts(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        f32 x = 8;
        f32 y = 8;
        f32 row = 0;
        for (const std::string_view name : { ui::game_skins::kSliderThumb.data(), ui::game_skins::kOpenHeading.data(), ui::game_skins::kClosedHeading.data(), "FlexiColourHighlightBlue", "FlexiColourHighlightWhite", "FlexiColourSurround" })
        {
            const auto skin = context->skins.find(name);
            if (!skin)
            {
                out.error("small-parts: no skin {}", name);
                continue;
            }
            const auto [w, h] = skin->size();
            if (x + w > 232)
            {
                x = 8;
                y += row + 8;
                row = 0;
            }
            ui::skin::draw_skin(&context->list, skin, { x, y, x + w, y + h });
            x += w + 8;
            row = std::max(row, h);
        }
    }

    // The window's title button in its three states, with the close icon on it as windows draw it: its
    // pictures carry an arrow under the icon, which the coded disc leaves out.
    void draw_title_buttons(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        f32 x = 8;
        for (const std::string_view name : { "GUI2Dialog_TitleButtonUp", "GUI2Dialog_TitleButtonUpOver", "GUI2Dialog_TitleButtonPressed" })
        {
            draw_skin_at(context, name, { { x, 8, x + 14, 22 } });
            draw_skin_at(context, ui::game_skins::kCloseIcon, { { x, 8, x + 14, 22 } });
            x += 22;
        }
    }

    void draw_park_bar(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        // A short bar: the left part, the divider with its notch, the right part.
        constexpr f32 kTop = 8;
        constexpr f32 kBottom = kTop + ui::screens::park_view::park_bar::kHeight;
        draw_skin_at(context, "Top_WindowFrame_Left", { { 8, kTop, 128, kBottom } });
        draw_skin_at(context, "Top_WindowFrame_Middle", { { 128, kTop, 128 + ui::screens::park_view::park_bar::kDividerWidth, kBottom } });
        draw_skin_at(context, "Top_WindowFrame_Right", { { 128 + ui::screens::park_view::park_bar::kDividerWidth, kTop, 260, kBottom } });
    }

    void draw_menu_circles(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        draw_skin_at(context, ui::game_skins::kMenuCircle, { { 8, 8, 86, 88 }, { 100, 8, 160, 68 }, { 170, 8, 210, 48 } });
    }

    void draw_tutorial_disc(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        // The four quarters at half their size, put together into the disc.
        constexpr f32 kW = 162;
        constexpr f32 kH = 161;
        const auto& q = ui::game_skins::kQuarterCircles;
        draw_skin_at(context, q[0], { { 8, 8, 8 + kW, 8 + kH } });
        draw_skin_at(context, q[1], { { 8 + kW, 8, 8 + 2 * kW, 8 + kH } });
        draw_skin_at(context, q[2], { { 8, 8 + kH, 8 + kW, 8 + 2 * kH } });
        draw_skin_at(context, q[3], { { 8 + kW, 8 + kH, 8 + 2 * kW, 8 + 2 * kH } });
    }

    void draw_message_drawer(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        // Pulled down far enough to show the back repeated three times.
        const ui::Palette& palette = ui::builtin_palette();
        const auto style = ui::game_skins::message_drawer_style(&palette);
        ui::screens::park_view::draw_drawer_frame(context, &style, { 8, 8, 8 + ui::screens::park_view::message_drawer::kWidth, 155 });
    }

    void draw_window(ui::DrawContext* context, const ui::widgets::WindowStyle* style, ui::Rect view)
    {
        ui::Desktop desktop;
        auto& window = desktop.root().add<ui::widgets::Window>("window", *style, view.width() - 16, view.height() - 16);
        window.placement = ui::top_left(8, 8, view.width() - 16, view.height() - 16);
        desktop.layout(view);
        // The frame and backgrounds alone: the title button and content are pictures and text either way.
        window.draw(*context);
    }

    void draw_mini_window(ui::DrawContext* context, PanelLook, ui::Rect view)
    {
        const ui::Palette& palette = ui::builtin_palette();
        const auto style = ui::game_skins::mini_window_style(&palette);
        draw_window(context, &style, view);
    }

    void draw_main_window(ui::DrawContext* context, PanelLook, ui::Rect view)
    {
        const ui::Palette& palette = ui::builtin_palette();
        const auto style = ui::game_skins::window_style(&palette);
        draw_window(context, &style, view);
    }

    // The window's body alone, without its frame, so its fine lines are not lost in the frame's score.
    void draw_window_background(ui::DrawContext* context, PanelLook, ui::Rect view)
    {
        const ui::Palette& palette = ui::builtin_palette();
        ui::widgets::WindowStyle style = ui::game_skins::window_style(&palette);
        style.frame.clear();
        style.frame_unfocused.clear();
        draw_window(context, &style, view);
    }

    // The front screen's backdrop at its design size, from the three pictures it is drawn with.
    void draw_front_backdrop(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        namespace fs = ui::screens::front::front_screen;
        draw_skin_at(context, fs::kBandTopSkin, { fs::kBandTop });
        draw_skin_at(context, fs::kBandBottomSkin, { fs::kBandBottom });
        draw_skin_at(context, fs::kStripRightSkin, { fs::kStripRight });
    }

    // A label's band as the menu draws it: the half disc behind the button, then the pointed end stretched to
    // a few shapes, and at its own size.
    void draw_label_band(ui::DrawContext* context, PanelLook, ui::Rect)
    {
        namespace fs = ui::screens::front::front_screen;
        draw_skin_at(context, fs::kPatchSkin, { { 8, 8, 103, 105 } });
        draw_skin_at(context, fs::kBandEndSkin, { { 112, 8, 207, 93 }, { 216, 8, 266, 58 }, { 276, 8, 316, 98 }, { 112, 100, 232, 130 } });
    }

    std::vector<PanelCase> panel_cases()
    {
        return {
            { "info-panel", 520, 175, draw_info_panel },
            { "lozenge", 256, 104, draw_lozenges },
            { "menu", 298, 146, draw_menus },
            { "selected-row", 198, 66, draw_selected_rows },
            { "button-face", 170, 52, draw_button_faces },
            { "menu-circle", 218, 96, draw_menu_circles },
            { "tutorial-disc", 340, 338, draw_tutorial_disc },
            { "message-drawer", 490, 163, draw_message_drawer },
            { "mini-window", 256, 136, draw_mini_window },
            { "window", 336, 236, draw_main_window },
            { "window-background", 200, 140, draw_window_background },
            { "front-backdrop", 1024, 768, draw_front_backdrop },
            { "label-band", 324, 138, draw_label_band },
            { "controls", 240, 136, draw_controls },
            { "park-bar", 268, 44, draw_park_bar },
            { "small-parts", 240, 56, draw_small_parts },
            { "title-button", 74, 30, draw_title_buttons },
        };
    }

    struct Score
    {
        f64 mean = 0; // 0..255
        f64 far = 0;  // Share of pixels off by more than a quarter
        usize pixels = 0;
    };

    // How far apart the two looks are, and a picture of where.
    struct Comparison
    {
        Score score { };
        ovl::texture::RgbaImage diff { };
    };

    bool is_background(const u8* p)
    {
        return p[0] == kBackground.r && p[1] == kBackground.g && p[2] == kBackground.b;
    }

    Comparison compare(const ovl::texture::RgbaImage* a, const ovl::texture::RgbaImage* b)
    {
        Comparison result { .score = { }, .diff = ui::blank_picture(a->width, a->height, ui::hex("#000000")) };
        Score& score = result.score;
        ovl::texture::RgbaImage& diff = result.diff;
        f64 total = 0;
        usize far = 0;
        for (usize i = 0; i < a->pixels.size(); i += 4)
        {
            const u8* pa = &a->pixels[i];
            const u8* pb = &b->pixels[i];
            if (is_background(pa) && is_background(pb))
                continue;
            i32 sum = 0;
            for (usize c = 0; c < 3; ++c)
                sum += std::abs(i32 { pa[c] } - i32 { pb[c] });
            const f64 mean = sum / 3.0;
            total += mean;
            ++score.pixels;
            if (mean > 64)
                ++far;
            // Brightened four times, red where the coded look is lighter, blue where darker, so the eye finds it.
            const i32 signed_sum = (i32 { pb[0] } + pb[1] + pb[2]) - (i32 { pa[0] } + pa[1] + pa[2]);
            const auto level = static_cast<u8>(std::min(255.0, mean * 4));
            diff.pixels[i] = signed_sum > 0 ? level : level / 3;
            diff.pixels[i + 1] = level / 3;
            diff.pixels[i + 2] = signed_sum > 0 ? level / 3 : level;
        }
        if (score.pixels > 0)
        {
            score.mean = total / static_cast<f64>(score.pixels);
            score.far = static_cast<f64>(far) / static_cast<f64>(score.pixels);
        }
        return result;
    }

    ovl::texture::RgbaImage render(const PanelCase* panel, PanelLook look, const Assets* assets, f32 scale)
    {
        // The coded look draws this panel's skins in code, whatever the game's look has them on.
        ui::skin::SkinLibrary skins = assets->skins;
        if (look == PanelLook::Coded)
        {
            for (ui::game_skins::CodedSkin& coded : ui::game_skins::coded_skins(&ui::builtin_palette()))
            {
                if (coded.panel == panel->name)
                    skins.set_coded(coded.skin, std::move(coded.frame));
            }
        }
        ui::DrawList list;
        list.set_scale(scale);
        ui::DrawContext context { list, skins, assets->fonts };
        panel->draw(&context, look, { 0, 0, panel->width, panel->height });
        auto picture = ui::blank_picture(static_cast<u32>(std::lround(panel->width * scale)), static_cast<u32>(std::lround(panel->height * scale)), kBackground);
        ui::paint_draw_list(&list, &assets->textures, &picture);
        return picture;
    }

    std::expected<Assets, std::string> load_assets(const config::game::GameInstall* install)
    {
        const auto path = install->find(ui::game_skins::kMainOverlay);
        if (!path)
            return std::unexpected(std::format("{} not found", ui::game_skins::kMainOverlay));
        auto set = ui::skin::load_skin_set(&*path, ui::game_skins::kWholeTextures);
        if (!set)
            return std::unexpected(set.error());
        Assets assets;
        std::map<std::string, ui::TextureId, std::less<>> ids;
        for (auto& [name, image] : set->images)
        {
            const auto id = static_cast<ui::TextureId>(assets.textures.size() + 1);
            ids.emplace(name, id);
            assets.textures.emplace(id, std::move(image));
        }
        for (const auto& [name, skin] : set->skins)
        {
            const auto id = ids.find(skin.texture);
            if (id == ids.end())
                continue;
            const ovl::texture::RgbaImage& image = assets.textures.at(id->second);
            const ui::skin::SkinRef skin_ref { skin.layout, id->second, static_cast<f32>(image.width), static_cast<f32>(image.height), nullptr };
            assets.skins.add(name, &skin_ref);
        }
        return assets;
    }

    // A number above 0, the whole of `text`.
    std::optional<f32> parse_positive(std::string_view text)
    {
        f32 value = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc { } || end != text.data() + text.size() || value <= 0)
            return std::nullopt;
        return value;
    }

    i32 usage(const char* argv0)
    {
        out.error("usage: {} [--out DIR] [--scale S] [--threshold T] [--game PATH] [--list] [PANEL...]", argv0);
        return 2;
    }

} // namespace

// NOLINTNEXTLINE(misc-const-correctness): the standard fixes main's signature
int main(int argc, char** argv)
{
    const logging::Config config { .memory_capacity = 0, .plain = true };
    rct3::logging::configure(&config);

    // 1. Read the arguments and check the panels named.
    std::filesystem::path out_dir = "build/panel-look";
    f32 scale = 1;
    f32 threshold = 12;
    std::optional<std::filesystem::path> game;
    std::vector<std::string_view> wanted;
    const std::vector<PanelCase> cases = panel_cases();

    for (i32 i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        const bool has_value = i + 1 < argc;
        if (arg == "--out" && has_value)
            out_dir = argv[++i];
        else if (arg == "--scale" && has_value)
        {
            const auto value = parse_positive(argv[++i]);
            if (!value)
                return usage(argv[0]);
            scale = *value;
        }
        else if (arg == "--threshold" && has_value)
        {
            const auto value = parse_positive(argv[++i]);
            if (!value)
                return usage(argv[0]);
            threshold = *value;
        }
        else if (arg == "--game" && has_value)
            game = argv[++i];
        else if (arg == "--list")
        {
            for (const PanelCase& c : cases)
                out.info("{}", c.name);
            return 0;
        }
        else if (arg.starts_with("-"))
            return usage(argv[0]);
        else
            wanted.push_back(arg);
    }
    for (const std::string_view name : wanted)
    {
        if (!std::ranges::contains(cases, name, &PanelCase::name))
        {
            out.error("no panel named {}; --list shows them", name);
            return 2;
        }
    }

    // 2. Load the game's skins and make the output folder.
    const auto environment = config::Environment::from_process();
    const auto install = game ? config::game::open_game_install(&*game) : config::game::find_game_install(&environment);
    if (!install)
    {
        out.error("{}", config::game::describe(&install.error()));
        return 2;
    }
    const auto assets = load_assets(&*install);
    if (!assets)
    {
        out.error("skins: {}", assets.error());
        return 2;
    }
    std::error_code error;
    std::filesystem::create_directories(out_dir, error);
    if (error)
    {
        out.error("{}: {}", out_dir.string(), error.message());
        return 2;
    }

    // 3. Draw each panel in both looks, save the three pictures and score the difference.
    bool flagged = false;
    for (const PanelCase& panel : cases)
    {
        if (!wanted.empty() && !std::ranges::contains(wanted, panel.name))
            continue;
        const ovl::texture::RgbaImage texture = render(&panel, PanelLook::Texture, &*assets, scale);
        const ovl::texture::RgbaImage coded = render(&panel, PanelLook::Coded, &*assets, scale);
        const Comparison comparison = compare(&texture, &coded);
        const Score& score = comparison.score;
        for (const auto& [suffix, picture] : { std::pair { "texture", &texture }, { "coded", &coded }, { "diff", &comparison.diff } })
        {
            const auto path = out_dir / std::format("{}.{}.png", panel.name, suffix);
            if (auto saved = image::save_png(&path, picture); !saved)
                out.error("{}", saved.error());
        }
        const bool over = score.mean > threshold;
        flagged = flagged || over;
        out.info("{:<15} score {:6.2f}  far {:5.1f}%  over {:d} px{}", panel.name, score.mean, score.far * 100, score.pixels, over ? "  FLAGGED: keep it on the texture" : "");
    }
    out.info("pictures in {} (game art: do not commit)", out_dir.string());
    return flagged ? 1 : 0;
}
