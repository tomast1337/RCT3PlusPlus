// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/find_game.hpp"

#include "strings/unicode.hpp"
#include "ui/shape.hpp"
#include "ui/string_format.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string_view>
#include <utility>

namespace rct3::ui::screens::find_game
{

    namespace fs = std::filesystem;

    namespace
    {

        constexpr std::string_view kTitle = "Rct3pp_FindGame_Title";
        constexpr std::string_view kNeeded = "Rct3pp_FindGame_Needed";
        constexpr std::string_view kNotFound = "Rct3pp_FindGame_NotFound";
        constexpr std::string_view kLookedIn = "Rct3pp_FindGame_LookedIn";
        constexpr std::string_view kFolder = "Rct3pp_FindGame_Folder";
        constexpr std::string_view kFolderHelp = "Rct3pp_FindGame_FolderHelp";
        constexpr std::string_view kChoose = "Rct3pp_FindGame_Choose";
        constexpr std::string_view kChoosing = "Rct3pp_FindGame_Choosing";
        constexpr std::string_view kChooseHelp = "Rct3pp_FindGame_ChooseHelp";
        constexpr std::string_view kFound = "Rct3pp_FindGame_Found";
        constexpr std::string_view kNoFolder = "Rct3pp_FindGame_NoFolder";
        constexpr std::string_view kNotAFolder = "Rct3pp_FindGame_NotAFolder";
        constexpr std::string_view kMissingContent = "Rct3pp_FindGame_MissingContent";
        constexpr std::string_view kContinue = "Rct3pp_FindGame_Continue";
        constexpr std::string_view kQuit = "Rct3pp_FindGame_Quit";

        std::u16string path_text(const fs::path* path)
        {
            const std::u8string utf8 = path->u8string();
            return strings::to_utf16({ reinterpret_cast<const char*>(utf8.data()), utf8.size() });
        }

    } // namespace

    ScreenLayout screen_layout(Rect view, f32 window_width, f32 window_height, const FindGameStyle* style)
    {
        const f32 m = style->margin;
        // The banner takes what the window leaves above it, as wide as the screen allows.
        f32 banner_height = std::min(style->most_banner_height, view.height() - window_height - 3 * m);
        banner_height = std::min(banner_height, (view.width() - 2 * m) / style->banner_aspect);
        if (banner_height < style->least_banner_height)
            banner_height = 0;
        const f32 banner_width = banner_height * style->banner_aspect;
        const f32 used = banner_height > 0 ? banner_height + window_height + m : window_height;
        const f32 top = std::max(view.y0 + m, std::round(view.y0 + (view.height() - used) / 2));
        const f32 middle = (view.x0 + view.x1) / 2;
        ScreenLayout layout;
        if (banner_height > 0)
            layout.banner = { std::round(middle - banner_width / 2), top, std::round(middle - banner_width / 2) + banner_width, top + banner_height };
        const f32 window_top = banner_height > 0 ? layout.banner.y1 + m : top;
        const f32 window_left = std::max(view.x0, std::round(middle - window_width / 2));
        layout.window = { window_left, window_top, window_left + window_width, window_top + window_height };
        return layout;
    }

    CodedFrame folder_icon(const Palette* p, f32 size)
    {
        const f32 s = size;
        const auto layer = [](FrameBox box, Color top, Color bottom, Color outline) {
            Shape shape { .corners = round_corners(2), .top = top, .bottom = bottom, .outline = outline, .outline_width = 1 };
            return FrameLayer { box, shape, { } };
        };
        CodedFrame f;
        f.width = s;
        f.height = s;
        // The tab behind, the back, then the front flap a little lower, lit from above.
        f.layers.push_back(layer(corner_box(0.06f * s, 0.14f * s, 0.42f * s, 0.24f * s), p->face_rim, p->face_rim, p->disc_border));
        f.layers.push_back(layer(corner_box(0.06f * s, 0.24f * s, 0.88f * s, 0.62f * s), p->face_rim, p->spinner, p->disc_border));
        f.layers.push_back(layer(corner_box(0.06f * s, 0.36f * s, 0.88f * s, 0.5f * s), p->icon, p->patch, p->disc_border));
        return f;
    }

    CheckMark::CheckMark(std::string name, const FindGameStyle* style)
        : Widget(std::move(name))
        , found_colour_(style->found_colour)
        , problem_colour_(style->problem_colour)
    {
    }

    void CheckMark::draw(DrawContext& context) const
    {
        const Rect& r = rect();
        const Color colour = found ? found_colour_ : problem_colour_;
        const Shape disc { .rect = r, .corners = round_corners(r.width() / 2), .top = colour, .bottom = colour };
        context.list.shape(&disc);
        // The strokes as thin quads, in shares of the disc's side from its top-left.
        const auto stroke = [&](std::array<f32, 2> from, std::array<f32, 2> to) {
            constexpr f32 kHalfWidth = 0.08f;
            const f32 dx = to[0] - from[0];
            const f32 dy = to[1] - from[1];
            const f32 length = std::hypot(dx, dy);
            const f32 nx = -dy / length * kHalfWidth;
            const f32 ny = dx / length * kHalfWidth;
            const auto at = [&](f32 x, f32 y) { return std::array { r.x0 + x * r.width(), r.y0 + y * r.height() }; };
            const std::array corners = { at(from[0] + nx, from[1] + ny), at(to[0] + nx, to[1] + ny), at(to[0] - nx, to[1] - ny), at(from[0] - nx, from[1] - ny) };
            context.list.polygon(corners, kWhite);
        };
        if (found)
        {
            stroke({ 0.24f, 0.52f }, { 0.43f, 0.71f });
            stroke({ 0.40f, 0.71f }, { 0.76f, 0.30f });
        }
        else
        {
            stroke({ 0.3f, 0.3f }, { 0.7f, 0.7f });
            stroke({ 0.7f, 0.3f }, { 0.3f, 0.7f });
        }
    }

    FindGameWindow::FindGameWindow(std::string name, const FindGameStyle* style, const StringTable* strings, std::vector<config::game::InstallCandidate> looked_in, std::optional<config::game::InstallProblem> search_problem, const fs::path* folder)
        : widgets::Window(std::move(name), style->window, style->content_width + style->window.content_inset.x0 + style->window.content_inset.x1, 400)
        , style_(*style)
        , strings_(strings)
    {
        title = strings->get(kTitle);
        icon = std::string(kFolderIcon);
        // Its cross would have no picture of its own; Quit leaves.
        close_button().visible = false;
        Widget& body = content();
        const auto label = [&](std::string label_name, std::u16string text) -> widgets::Label& {
            auto& l = body.add<widgets::Label>(std::move(label_name), std::move(text), style->font);
            l.style.colour = style->text_colour;
            l.style.wrap = true;
            return l;
        };
        const auto button = [&](std::string button_name, std::string_view text) -> widgets::Button& {
            auto& b = body.add<widgets::Button>(std::move(button_name), style->button);
            b.text = strings->get(text);
            b.font = style->font;
            b.text_inset = style->button_inset;
            return b;
        };

        intro_ = &label("intro", std::u16string(strings->get(search_problem ? kNotFound : kNeeded)));
        // The search's own words, for a folder named in the settings that is not the game's.
        search_problem_ = &label("search_problem", search_problem && !search_problem->path.empty() ? strings::to_utf16(config::game::describe(&*search_problem)) : std::u16string { });
        search_problem_->visible = !search_problem_->text.empty();
        looked_in_ = &label("looked_in", std::u16string(strings->get(kLookedIn)));
        places_ = &body.add<widgets::ListBox>("places", style->places, style->scroll);
        for (const config::game::InstallCandidate& candidate : looked_in)
            places_->items.push_back(path_text(&candidate.path) + u"  (" + strings::to_utf16(candidate.source) + u")");
        folder_label_ = &label("folder_label", std::u16string(strings->get(kFolder)));
        choose_ = &button("choose", kChoose);
        choose_->tooltip = strings->get(kChooseHelp);
        folder_ = &body.add<widgets::EditBox>("folder", path_text(folder));
        folder_->skin = style->folder_box;
        folder_->focused_skin = style->folder_box_focused;
        folder_->font = style->font;
        folder_->text_colour = style->text_colour;
        folder_->padding = { 5, 4, 5, 4 };
        folder_->tooltip = strings->get(kFolderHelp);
        picker_problem_ = &label("picker_problem", { });
        picker_problem_->style.colour = style->problem_colour;
        picker_problem_->visible = false;
        mark_ = &body.add<CheckMark>("mark", style);
        result_ = &label("result", { });
        quit_ = &button("quit", kQuit);
        continue_ = &button("continue", kContinue);
        default_button = continue_;
        cancel_button = quit_;
        check();
        place_rows();
    }

    void FindGameWindow::set_folder(const fs::path* folder)
    {
        folder_->text = path_text(folder);
        folder_->set_caret(folder_->text.size());
        check();
    }

    void FindGameWindow::set_choosing(bool choosing)
    {
        choose_->enabled = !choosing;
        choose_->text = strings_->get(choosing ? kChoosing : kChoose);
    }

    void FindGameWindow::set_picker_problem(std::optional<std::u16string> problem)
    {
        picker_problem_->visible = problem.has_value();
        picker_problem_->text = std::move(problem).value_or(std::u16string { });
    }

    bool FindGameWindow::take_choose()
    {
        return choose_->take_click();
    }

    std::optional<config::game::GameInstall> FindGameWindow::take_accepted()
    {
        return std::exchange(accepted_, std::nullopt);
    }

    bool FindGameWindow::take_quit()
    {
        return std::exchange(quit_asked_, false);
    }

    void FindGameWindow::check()
    {
        const std::string typed = strings::to_utf8(folder_->text);
        const fs::path path(std::u8string(typed.begin(), typed.end()));
        checked_ = typed.empty() ? std::unexpected(config::game::InstallProblem { }) : config::game::open_game_install(&path);
        continue_->enabled = checked_.has_value();
        mark_->visible = !typed.empty();
        mark_->found = checked_.has_value();
        result_->style.colour = checked_ ? style_.found_colour : style_.problem_colour;
        if (typed.empty())
            result_->text.clear();
        else if (checked_)
            result_->text = strings_->get(kFound);
        else if (checked_.error().error == config::game::InstallError::NotADirectory)
            result_->text = strings_->get(kNotAFolder);
        else if (checked_.error().error == config::game::InstallError::MissingContent)
        {
            const std::array args = { FormatArg { u"folder", strings::to_utf16(checked_.error().detail) } };
            result_->text = format_string(strings_->get(kMissingContent), args);
        }
        else
            result_->text = strings_->get(kNoFolder);
    }

    void FindGameWindow::place_rows()
    {
        const FindGameStyle& s = style_;
        const f32 width = s.content_width;
        f32 y = 0;
        const auto put = [&](Widget* w, f32 height) {
            if (!w->visible)
                return;
            w->placement = top_left(0, y, width, height);
            y += height + s.gap;
        };
        const auto put_label = [&](widgets::Label* l) { put(l, std::max(1.0f, l->extent().height())); };

        // The first lines start right of the window's icon, which reaches below the title rule.
        const f32 beside_icon = s.window.icon_box.x1 - s.window.content_inset.x0;
        intro_->placement = top_left(beside_icon, y, width - beside_icon, std::max(1.0f, intro_->extent().height()));
        y += std::max(s.window.icon_box.y1 - s.window.content_inset.y0, intro_->extent().height()) + s.gap;
        put_label(search_problem_);
        y += s.gap;
        put_label(looked_in_);
        put(places_, s.places_height);
        y += s.gap;
        put_label(folder_label_);
        choose_->placement = top_left(0, y, s.button_width, s.row_height);
        folder_->placement = top_left(s.button_width + s.gap, y, width - s.button_width - s.gap, s.row_height);
        y += s.row_height + s.gap;
        put_label(picker_problem_);
        // The result beside its mark, at least a mark tall, as tall as it wraps to.
        const f32 text_x = s.mark_size + s.gap;
        const f32 result_height = std::max(s.mark_size, result_->extent().height());
        mark_->placement = top_left(0, y + std::round((std::min(result_height, s.row_height) - s.mark_size) / 2), s.mark_size, s.mark_size);
        result_->placement = top_left(text_x, y, width - text_x, result_height);
        result_->style.vertical = Align::Centre;
        y += result_height + 2 * s.gap;
        continue_->placement = top_left(width - s.button_width, y, s.button_width, s.row_height);
        quit_->placement = top_left(width - 2 * s.button_width - s.gap, y, s.button_width, s.row_height);
        y += s.row_height;

        const Rect& in = s.window.content_inset;
        set_height(in.y0 + y + in.y1);
    }

    void FindGameWindow::update(const UpdateContext& context)
    {
        if (quit_->take_click())
            quit_asked_ = true;
        widgets::Window::update(context);
        if (folder_->take_change())
            check();
        // Enter in the box, which keeps it from the window, also continues.
        const bool committed = folder_->take_commit();
        if ((continue_->take_click() || committed) && checked_)
            accepted_ = *checked_;
        place_rows();
    }

} // namespace rct3::ui::screens::find_game
