// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/layout_inspector.hpp"

#include "core/maybe.hpp"
#include "strings/unicode.hpp"
#include "ui/game_style.hpp"
#include "ui/inspect.hpp"
#include "ui/widgets/panel.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <string>
#include <utility>

namespace rct3::scene
{

    namespace
    {

        namespace skins = ui::game_skins;

        // The frame parts are built in, the size the layout files are written for.
        constexpr f32 kFrameWidth = 1280;
        constexpr f32 kFrameHeight = 720;
        constexpr f32 kSideWidth = 280;    ///< Of the list beside the frame
        constexpr f32 kToldHeight = 150;   ///< Under the list: the part, and the widgets under the pointer and picked
        constexpr f32 kProblemHeight = 60; ///< Along the frame's lower edge
        constexpr f32 kMargin = 6;
        constexpr std::u16string_view kOwnerMark = u"  (by its screen)";
        // Chosen by eye: told apart from each other and from the game's skins.
        constexpr ui::Color kSideColour = ui::hex("#d8d4c8");
        constexpr ui::Color kFrameColour = ui::hex("#2a3140");
        constexpr ui::Color kOutline = ui::hex("#40d0ff90");
        constexpr ui::Color kHoverOutline = ui::hex("#ffe040");
        constexpr ui::Color kPickedOutline = ui::hex("#ff40c0");
        constexpr ui::Color kNoteColour = ui::hex("#e8e8e8");
        constexpr ui::Color kProblemBack = ui::hex("#400808e0");
        constexpr ui::Color kProblemColour = ui::hex("#ffd0d0");

        /// Over the frame: takes the pointer, so the part under it is looked at and never used.
        struct Glass : ui::Widget
        {
            using ui::Widget::Widget;
            [[nodiscard]] bool takes_pointer() const override
            {
                return true;
            }
        };

        void outline(ui::DrawList* list, ui::Rect r, f32 thick, ui::Color colour)
        {
            list->fill({ r.x0, r.y0, r.x1, r.y0 + thick }, colour);
            list->fill({ r.x0, r.y1 - thick, r.x1, r.y1 }, colour);
            list->fill({ r.x0, r.y0 + thick, r.x0 + thick, r.y1 - thick }, colour);
            list->fill({ r.x1 - thick, r.y0 + thick, r.x1, r.y1 - thick }, colour);
        }

        void outline_tree(ui::DrawList* list, const ui::Widget* w)
        {
            if (!w->visible)
                return;
            outline(list, w->rect(), 1, kOutline);
            for (const auto& child : w->children())
                outline_tree(list, child.get());
        }

        /// Builds the part shown again, alone, from the inspector's layout.
        void build_shown_part(LayoutInspector* inspector)
        {
            const std::string_view part = ui::layout_parts()[inspector->part];
            if (inspector->built != nullptr)
                (void)inspector->stage->remove(inspector->built);
            inspector->built = nullptr;
            inspector->hovered = nullptr;
            inspector->picked = nullptr;
            inspector->told_stale = true;
            inspector->part_label->text = strings::to_utf16(std::format("Part: {}", part));

            const ui::BuildContext context { .actions = inspector->actions.get(), .values = inspector->values.get(), .palette = &inspector->assets.palette, .strings = inspector->assets.strings.get() };
            auto built = ui::build_part(inspector->layout, part, &context);
            inspector->note->visible = !built;
            if (!built)
            {
                // The layout passed its check, so the part is one its screen reads piece by piece.
                inspector->note->text = strings::to_utf16(std::format("{} is built by its screen, not shown here.\n\nAs one tree it does not build: {}", part, built.error()));
                return;
            }
            inspector->built = built->get();
            inspector->stage->adopt(std::move(*built));
            if (inspector->picked_path && inspector->picked_path->empty())
                inspector->picked = inspector->built;
            else if (inspector->picked_path)
                inspector->picked = core::as_pointer(inspector->built->find(*inspector->picked_path));
        }

    } // namespace

    std::expected<LayoutInspector, std::string> create_layout_inspector(render::Device* device, const config::game::GameInstall* install, const std::string* language, const std::filesystem::path* fallback_font, const ui::Palette* palette, const ui::InterfaceLayout* layout, std::string_view problem)
    {
        auto assets = ui::load_interface_assets(device, install, language, fallback_font, palette);
        if (!assets)
            return std::unexpected(assets.error());
        LayoutInspector inspector;
        inspector.assets = std::move(*assets);
        inspector.desktop.tooltip_style = skins::tooltip_style(&inspector.assets.palette);
        ui::Widget& root = inspector.desktop.root();

        // ── 1. The list of parts, and under it what is shown, under the pointer and picked ──
        auto& side = root.add<ui::widgets::Panel>("inspector", std::string { });
        side.colour = kSideColour;
        side.placement = { { 0, 0, 0, 1 }, { 0, 0, kSideWidth, 0 } };
        side.clip_children = true;
        inspector.parts = &side.add<ui::widgets::ListBox>("parts", skins::list_box_style(&inspector.assets.palette), skins::scroll_bar_style(&inspector.assets.palette, ui::widgets::Orientation::Vertical));
        inspector.parts->placement = { { 0, 0, 1, 1 }, { kMargin, kMargin, -kMargin, -kToldHeight } };
        std::array<ui::widgets::Label*, 3> told { };
        constexpr std::array<std::string_view, 3> kTold = { "part", "hover", "picked" };
        constexpr std::array<f32, 4> kToldTops = { 0, 20, 82, 144 };
        for (usize i = 0; i < kTold.size(); ++i)
        {
            told[i] = &side.add<ui::widgets::Label>(std::string(kTold[i]), u"", ui::font::FontRole::Small);
            told[i]->placement = { { 0, 1, 1, 1 }, { kMargin, kToldTops[i] - kToldHeight + kMargin, -kMargin, kToldTops[i + 1] - kToldHeight + kMargin } };
            told[i]->style.wrap = true;
        }
        inspector.part_label = told[0];
        inspector.hover_label = told[1];
        inspector.picked_label = told[2];

        // ── 2. The frame, with glass over it that holds the note and the files' problem ──
        auto& stage = root.add<ui::widgets::Panel>("stage", std::string { });
        stage.colour = kFrameColour;
        stage.placement = ui::top_left(kSideWidth, 0, kFrameWidth, kFrameHeight);
        stage.clip_children = true;
        inspector.stage = &stage;
        auto& glass = root.add<Glass>("stage_glass");
        glass.placement = stage.placement;
        inspector.note = &glass.add<ui::widgets::Label>("note", u"", ui::font::FontRole::Medium);
        inspector.note->placement = ui::centred(kFrameWidth / 2, kFrameHeight / 3, 0, 0);
        inspector.note->style = { .colour = kNoteColour, .horizontal = ui::Align::Centre, .vertical = ui::Align::Centre, .wrap = true };
        auto& problem_box = glass.add<ui::widgets::Panel>("problem", std::string { });
        problem_box.colour = kProblemBack;
        problem_box.placement = { { 0, 1, 1, 1 }, { 0, -kProblemHeight, 0, 0 } };
        problem_box.clip_children = true;
        inspector.problem = &problem_box;
        inspector.problem_text = &problem_box.add<ui::widgets::Label>("text", u"", ui::font::FontRole::Small);
        inspector.problem_text->placement = ui::fill(kMargin);
        inspector.problem_text->style = { .colour = kProblemColour, .wrap = true };

        inspect_layout(&inspector, layout, problem);
        return inspector;
    }

    void inspect_layout(LayoutInspector* inspector, const ui::InterfaceLayout* layout, std::string_view problem)
    {
        inspector->problem->visible = !problem.empty();
        // A file below the folder the program runs in is named from there, as a developer's own are: shorter to read.
        std::error_code unknown;
        if (const std::string here = std::format("{}/", std::filesystem::current_path(unknown).generic_string()); !unknown && problem.starts_with(here))
            problem.remove_prefix(here.size());
        inspector->problem_text->text = strings::to_utf16(std::format("Files turned away, this is the arrangement before them. {}", problem));
        if (!problem.empty() && inspector->layout != nullptr)
            return;
        inspector->layout = layout;

        // ── 1. Stand-ins for every action and value the files name, so a part builds without its screen ──
        const auto name_all = [&](this const auto& self, const config::Json* node) -> void {
            if (!node->is_structured())
                return;
            for (const auto& [key, held] : node->items())
            {
                if (key == "do" && held.is_string() && inspector->actions->find(held.get_ref<const std::string&>()) == nullptr)
                    inspector->actions->add(held.get<std::string>(), [](ui::ActionCall*) { });
                else if (key == "bind" && held.is_string() && !inspector->values->find(held.get_ref<const std::string&>()))
                    inspector->values->add(held.get<std::string>());
                self(&held);
            }
        };
        name_all(&layout->parts);

        // ── 2. The list, marking the parts that do not build as one tree ──
        const ui::BuildContext context { .actions = inspector->actions.get(), .values = inspector->values.get(), .palette = &inspector->assets.palette, .strings = inspector->assets.strings.get() };
        inspector->parts->items.clear();
        for (const std::string_view part : ui::layout_parts())
        {
            std::u16string row = strings::to_utf16(part);
            if (!ui::build_part(layout, part, &context))
                row += kOwnerMark;
            inspector->parts->items.push_back(std::move(row));
        }
        inspector->parts->select(inspector->part);

        build_shown_part(inspector);
    }

    f32 layout_inspector_scale(const render::Device* device)
    {
        const render::Extent extent = device->extent();
        return std::max(0.1f, std::min(static_cast<f32>(extent.width) / (kSideWidth + kFrameWidth), static_cast<f32>(extent.height) / kFrameHeight));
    }

    void update_layout_inspector(render::Device* device, LayoutInspector* inspector, const ui::PointerState* pointer_pixels, const ui::KeyboardState* keyboard, units::Seconds elapsed)
    {
        // ── 1. Lay out and route input; the list keeps the keys, so Up and Down always move through the parts ──
        const f32 scale = layout_inspector_scale(device);
        const render::Extent extent = device->extent();
        const ui::Rect view { 0, 0, static_cast<f32>(extent.width) / scale, static_cast<f32>(extent.height) / scale };
        inspector->desktop.layout(view);
        ui::PointerState pointer = *pointer_pixels;
        pointer.position = { pointer.position.x / scale, pointer.position.y / scale };
        inspector->current_fonts = &ui::fonts_for(device, &inspector->assets, view.width());
        if (core::as_pointer(inspector->desktop.keyboard_focus()) != inspector->parts)
            inspector->desktop.set_keyboard_focus(inspector->parts);
        inspector->desktop.update(pointer, keyboard, { elapsed, inspector->current_fonts });

        // ── 2. Another part picked in the list ──
        if (inspector->parts->take_change() && inspector->parts->selected())
        {
            inspector->part = *inspector->parts->selected();
            inspector->picked_path.reset();
            build_shown_part(inspector);
            inspector->desktop.layout(view);
        }

        // ── 3. The widget under the pointer, and the one a click picks ──
        const ui::Widget* const hovered_before = inspector->hovered;
        const ui::Widget* const picked_before = inspector->picked;
        // The names from below the part's root down to `w`: the root's own is its owner's to give, so it has none here.
        const auto below_root = [&](const ui::Widget* w) {
            std::string path;
            for (const ui::Widget* at = w; at != inspector->built; at = at->parent())
            {
                if (path.empty())
                    path = at->name();
                else
                    path = std::format("{}/{}", at->name(), path);
            }
            return path;
        };
        const bool over_frame = pointer.present && ui::contains(inspector->stage->rect(), pointer.position);
        inspector->hovered = nullptr;
        if (over_frame && inspector->built != nullptr)
            inspector->hovered = core::as_pointer(ui::laid_out_at(inspector->built, pointer.position));
        if (over_frame && pointer.down && !inspector->was_down)
        {
            inspector->picked = inspector->hovered;
            inspector->picked_path.reset();
            if (inspector->picked != nullptr)
                inspector->picked_path = below_root(inspector->picked);
        }
        inspector->was_down = pointer.down;
        if (inspector->told_stale || inspector->hovered != hovered_before || inspector->picked != picked_before)
        {
            inspector->told_stale = false;
            const auto tell = [&](std::string_view what, const ui::Widget* w) {
                if (w == nullptr)
                    return strings::to_utf16(std::format("{}: nothing", what));
                // From the part, and in the frame's units, as the files have them.
                std::string path(ui::layout_parts()[inspector->part]);
                if (w != inspector->built)
                    path = std::format("{}/{}", path, below_root(w));
                const ui::Rect r = w->rect();
                const ui::Rect& frame = inspector->stage->rect();
                return strings::to_utf16(std::format("{}: {}\n{}, from {:.0f}, {:.0f} to {:.0f}, {:.0f} ({:.0f} x {:.0f})", what, path, ui::dump_tree(w, path)["kind"].get_ref<const std::string&>(), r.x0 - frame.x0, r.y0 - frame.y0, r.x1 - frame.x0, r.y1 - frame.y0, r.width(), r.height()));
            };
            inspector->hover_label->text = tell("Over", inspector->hovered);
            inspector->picked_label->text = tell("Picked", inspector->picked);
        }
    }

    void draw_layout_inspector(render::Device* device, LayoutInspector* inspector)
    {
        inspector->list.clear();
        inspector->list.set_scale(layout_inspector_scale(device));
        static const ui::font::FontSet kNoFonts;
        const ui::font::FontSet* fonts = &kNoFonts;
        if (inspector->current_fonts != nullptr)
            fonts = inspector->current_fonts;
        ui::DrawContext context { inspector->list, inspector->assets.skins, *fonts, inspector->assets.palette };
        inspector->desktop.draw(&context);
        // The lines stop above the files' problem, which is to be read.
        ui::Rect lined = inspector->stage->rect();
        if (inspector->problem->visible)
            lined.y1 = inspector->problem->rect().y0;
        if (inspector->built != nullptr && inspector->list.push_clip(lined))
        {
            outline_tree(&inspector->list, inspector->built);
            if (inspector->picked != nullptr)
                outline(&inspector->list, inspector->picked->rect(), 2, kPickedOutline);
            if (inspector->hovered != nullptr)
                outline(&inspector->list, inspector->hovered->rect(), 1, kHoverOutline);
        }
        if (inspector->built != nullptr)
            inspector->list.pop_clip();
        ui::render_draw_list(device, inspector->assets.renderer, &inspector->list);
    }

    void destroy_layout_inspector(render::Device* device, LayoutInspector* inspector)
    {
        ui::destroy_interface_assets(device, &inspector->assets);
        *inspector = { };
    }

} // namespace rct3::scene
