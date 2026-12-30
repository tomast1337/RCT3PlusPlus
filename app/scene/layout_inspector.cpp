// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/layout_inspector.hpp"

#include "core/maybe.hpp"
#include "imgui.h"
#include "strings/unicode.hpp"
#include "ui/game_style.hpp"
#include "ui/inspect.hpp"
#include "ui/widgets/panel.hpp"

#include <algorithm>
#include <format>
#include <span>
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
        // Chosen by eye: told apart from each other and from the game's skins.
        constexpr ui::Color kFrameColour = ui::hex("#2a3140");
        constexpr ui::Color kOutline = ui::hex("#40d0ff90");
        constexpr ui::Color kHoverOutline = ui::hex("#ffe040");
        constexpr ui::Color kPickedOutline = ui::hex("#ff40c0");
        constexpr ui::Color kNoteColour = ui::hex("#e8e8e8");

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

        /// The names from below `root` down to `w`, joined by '/': a part's root has its name from its owner, so none here.
        std::string path_below(const ui::Widget* root, const ui::Widget* w)
        {
            std::string path;
            for (const ui::Widget* at = w; at != root; at = at->parent())
            {
                if (path.empty())
                    path = at->name();
                else
                    path = std::format("{}/{}", at->name(), path);
            }
            return path;
        }

        /// A line of the Inspector window's tree for `w` and, open, those of what it holds; a click picks the widget.
        void draw_tree_line(LayoutInspector* inspector, const ui::Widget* w)
        {
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
            if (w->children().empty())
                flags |= ImGuiTreeNodeFlags_Leaf;
            if (w == inspector->picked)
                flags |= ImGuiTreeNodeFlags_Selected;
            std::string_view name = w->name();
            if (w == inspector->built)
                name = ui::layout_parts()[inspector->part];
            if (!w->visible)
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            const bool open = ImGui::TreeNodeEx(w, flags, "%.*s  (%s)", static_cast<int>(name.size()), name.data(), ui::type_name(w).c_str()); // c-api
            if (!w->visible)
                ImGui::PopStyleColor();
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
            {
                inspector->picked = w;
                inspector->picked_path = path_below(inspector->built, w);
                inspector->told_stale = true;
            }
            if (!open)
                return;
            for (const auto& child : w->children())
                draw_tree_line(inspector, child.get());
            ImGui::TreePop();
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

        // The frame, with glass over it that holds the note.
        auto& stage = root.add<ui::widgets::Panel>("stage", std::string { });
        stage.colour = kFrameColour;
        stage.placement = ui::centred(kFrameWidth, kFrameHeight, 0, 0);
        stage.clip_children = true;
        inspector.stage = &stage;
        auto& glass = root.add<Glass>("stage_glass");
        glass.placement = stage.placement;
        inspector.note = &glass.add<ui::widgets::Label>("note", u"", ui::font::FontRole::Medium);
        inspector.note->placement = ui::centred(kFrameWidth / 2, kFrameHeight / 3, 0, 0);
        inspector.note->style = { .colour = kNoteColour, .horizontal = ui::Align::Centre, .vertical = ui::Align::Centre, .wrap = true };

        inspect_layout(&inspector, layout, problem);
        return inspector;
    }

    void inspect_layout(LayoutInspector* inspector, const ui::InterfaceLayout* layout, std::string_view problem)
    {
        // A file is told by its name alone: its folder is long, and whose it is shows on every screenshot.
        if (const usize name_end = problem.find(".json: "); name_end != std::string_view::npos)
        {
            if (const usize folder_end = problem.find_last_of("/\\", name_end); folder_end != std::string_view::npos)
                problem.remove_prefix(folder_end + 1);
        }
        inspector->problem = problem;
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

        // ── 2. Which parts build as one tree ──
        const ui::BuildContext context { .actions = inspector->actions.get(), .values = inspector->values.get(), .palette = &inspector->assets.palette, .strings = inspector->assets.strings.get() };
        inspector->builds_alone.clear();
        for (const std::string_view part : ui::layout_parts())
            inspector->builds_alone.push_back(ui::build_part(layout, part, &context).has_value());

        build_shown_part(inspector);
    }

    void draw_layout_inspector_windows(LayoutInspector* inspector)
    {
        const std::span<const std::string_view> parts = ui::layout_parts();
        usize shown = inspector->part;

        // ── 1. Parts: the list, and its keys while it has them (the game's get the others, in the update) ──
        if (ImGui::Begin("Parts"))
        {
            if (ImGui::IsWindowFocused() && ImGui::GetIO().WantCaptureKeyboard)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
                    shown = std::min(shown + 1, parts.size() - 1);
                if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) && shown > 0)
                    --shown;
            }
            for (usize i = 0; i < parts.size(); ++i)
            {
                const char* mark = "";
                if (!inspector->builds_alone[i])
                    mark = "  (by its screen)";
                if (ImGui::Selectable(std::format("{}{}", parts[i], mark).c_str(), i == inspector->part))
                    shown = i;
                if (i == shown && shown != inspector->part)
                    ImGui::SetScrollHereY();
            }
        }
        ImGui::End();
        if (shown != inspector->part)
        {
            inspector->part = shown;
            inspector->picked_path.reset();
            build_shown_part(inspector);
        }

        // ── 2. Inspector: the widgets under the pointer and picked, and the part's tree ──
        if (ImGui::Begin("Inspector"))
        {
            ImGui::Text("Part: %.*s", static_cast<int>(parts[inspector->part].size()), parts[inspector->part].data()); // c-api
            ImGui::TextWrapped("%s", inspector->hovered_told.c_str());
            ImGui::TextWrapped("%s", inspector->picked_told.c_str());
            ImGui::Separator();
            if (inspector->built != nullptr)
                draw_tree_line(inspector, inspector->built);
            else
                ImGui::TextWrapped("Built by its screen, not shown here.");
        }
        ImGui::End();

        // ── 3. What was wrong with the files, while they are turned away ──
        if (!inspector->problem.empty())
        {
            if (ImGui::Begin("Layout problem"))
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4 { 1, 0.5f, 0.5f, 1 });
                ImGui::TextWrapped("%s", inspector->problem.c_str());
                ImGui::PopStyleColor();
                ImGui::TextWrapped("The files are turned away; shown is the arrangement before them.");
            }
            ImGui::End();
        }
    }

    f32 layout_inspector_scale(const render::Device* device)
    {
        const render::Extent extent = device->extent();
        return std::max(0.1f, std::min(static_cast<f32>(extent.width) / kFrameWidth, static_cast<f32>(extent.height) / kFrameHeight));
    }

    void update_layout_inspector(render::Device* device, LayoutInspector* inspector, const ui::PointerState* pointer_pixels, const ui::KeyboardState* keyboard, units::Seconds elapsed)
    {
        // ── 1. Lay out and route input ──
        const f32 scale = layout_inspector_scale(device);
        const render::Extent extent = device->extent();
        const ui::Rect view { 0, 0, static_cast<f32>(extent.width) / scale, static_cast<f32>(extent.height) / scale };
        inspector->desktop.layout(view);
        ui::PointerState pointer = *pointer_pixels;
        pointer.position = { pointer.position.x / scale, pointer.position.y / scale };
        inspector->current_fonts = &ui::fonts_for(device, &inspector->assets, view.width());
        inspector->desktop.update(pointer, keyboard, { elapsed, inspector->current_fonts });

        // ── 2. The keys that move through the parts ──
        const usize last = ui::layout_parts().size() - 1;
        usize shown = inspector->part;
        for (const ui::KeyPress& press : keyboard->presses)
        {
            if (press.key == ui::Key::Down)
                shown = std::min(shown + 1, last);
            else if (press.key == ui::Key::Up && shown > 0)
                --shown;
            else if (press.key == ui::Key::Home)
                shown = 0;
            else if (press.key == ui::Key::End)
                shown = last;
        }
        if (shown != inspector->part)
        {
            inspector->part = shown;
            inspector->picked_path.reset();
            build_shown_part(inspector);
            inspector->desktop.layout(view);
        }

        // ── 3. The widget under the pointer, and the one a click picks ──
        const ui::Widget* const hovered_before = inspector->hovered;
        const ui::Widget* const picked_before = inspector->picked;
        const bool over_frame = pointer.present && ui::contains(inspector->stage->rect(), pointer.position);
        inspector->hovered = nullptr;
        if (over_frame && inspector->built != nullptr)
            inspector->hovered = core::as_pointer(ui::laid_out_at(inspector->built, pointer.position));
        if (over_frame && pointer.down && !inspector->was_down)
        {
            inspector->picked = inspector->hovered;
            inspector->picked_path.reset();
            if (inspector->picked != nullptr)
                inspector->picked_path = path_below(inspector->built, inspector->picked);
        }
        inspector->was_down = pointer.down;
        if (inspector->told_stale || inspector->hovered != hovered_before || inspector->picked != picked_before)
        {
            inspector->told_stale = false;
            const auto tell = [&](std::string_view what, const ui::Widget* w) {
                if (w == nullptr)
                    return std::format("{}: nothing", what);
                // From the part, and in the frame's units, as the files have them.
                std::string path(ui::layout_parts()[inspector->part]);
                if (w != inspector->built)
                    path = std::format("{}/{}", path, path_below(inspector->built, w));
                const ui::Rect r = w->rect();
                const ui::Rect& frame = inspector->stage->rect();
                return std::format("{}: {}\n{}, from {:.0f}, {:.0f} to {:.0f}, {:.0f} ({:.0f} x {:.0f})", what, path, ui::dump_tree(w, path)["kind"].get_ref<const std::string&>(), r.x0 - frame.x0, r.y0 - frame.y0, r.x1 - frame.x0, r.y1 - frame.y0, r.width(), r.height());
            };
            inspector->hovered_told = tell("Over", inspector->hovered);
            inspector->picked_told = tell("Picked", inspector->picked);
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
        if (inspector->built != nullptr && inspector->list.push_clip(inspector->stage->rect()))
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
