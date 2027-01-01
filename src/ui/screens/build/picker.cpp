// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/picker.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "strings/unicode.hpp"
#include "ui/text_layout.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <utility>

namespace rct3::ui::screens::build
{

    namespace
    {

        using namespace build_picker;

        constexpr std::string_view kNothing = "NoItemsMeetFilterCriteria";
        constexpr std::string_view kSearchHint = "Rct3pp_BuildPicker_Search";
        constexpr std::string_view kPackPrefix = "pack";
        constexpr std::string_view kCollapseHelp = "RideSelectionWindow_ContractAll";
        constexpr std::string_view kExpandHelp = "RideSelectionWindow_ExpandAll";

        /// The kinds and add-on packs of `rows`.
        void collect(const std::vector<PickerRow>* rows, std::set<std::string, std::less<>>* kinds, std::set<u32>* packs)
        {
            for (const PickerRow& r : *rows)
            {
                if (!r.kind.empty())
                    kinds->insert(r.kind);
                if (r.addon != 0 && r.children.empty())
                    packs->insert(r.addon);
                collect(&r.children, kinds, packs);
            }
        }

    } // namespace

    std::expected<std::unique_ptr<Widget>, std::string> build_picker_window(const InterfaceLayout* layout, const Palette* palette)
    {
        const BuildContext context { .palette = palette };
        auto held = build_part(layout, kPickerPart, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kPickerPart));
        if (!(*held)->find("search") || dynamic_cast<const widgets::EditBox*>(&*(*held)->find("search")) == nullptr)
            return std::unexpected(std::format("{} needs a text_input named search", kPickerPart));
        widgets::ScrollArea* list = nullptr;
        if (const auto found = (*held)->find("list"))
            list = dynamic_cast<widgets::ScrollArea*>(&*found);
        if (list == nullptr || !list->vertical() || list->horizontal())
            return std::unexpected(std::format("{} needs a scroll named list, with a bar down", kPickerPart));
        return held;
    }

    BuildPicker::BuildPicker(std::string name, BuildPickerStyle style, std::unique_ptr<Widget> held, const StringTable* strings, std::u16string title_text, std::string icon_skin, std::vector<PickerRow> rows, std::vector<PickerTheme> themes)
        : widgets::Window(std::move(name), style.window, held->placement.offsets.width() + style.window.content_inset.x0 + style.window.content_inset.x1, held->placement.offsets.height() + style.window.content_inset.y0 + style.window.content_inset.y1)
        , style_(std::move(style))
        , strings_(*strings)
        , data_(std::move(rows))
    {
        title = std::move(title_text);
        icon = std::move(icon_skin);
        resizable = true;
        const f32 width = held->placement.offsets.width();
        const f32 height = held->placement.offsets.height();
        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));

        // Both follow the window's right edge as it is resized, and the list its bottom edge.
        search_ = core::as_pointer(body.find_as<widgets::EditBox>("search"));
        const Rect box = search_->placement.offsets;
        search_->placement = { { 0, 0, 1, 0 }, { box.x0, box.y0, box.x1 - width, box.y1 } };
        min_size = { box.x0 + 3 * kTile, (height + style_.window.content_inset.y0 + style_.window.content_inset.y1) / 2 };

        list_ = core::as_pointer(body.find_as<widgets::ScrollArea>("list"));
        const Rect grid = list_->placement.offsets;
        filters_top_ = grid.y0;
        list_foot_ = grid.y1 - height;
        list_->placement = { { 0, 0, 1, 1 }, { grid.x0, grid.y0, grid.x1 - width, list_foot_ } };
        add_filters(&themes);
        wrap_filters(width);

        const widgets::WindowStyle& w = style_.window;
        collapse_ = &add<widgets::Button>("collapse", std::string { }, style_.collapse_icon);
        collapse_->placement = top_right(w.title_button_margin.x + w.title_button_size + kCollapseGap, w.title_button_margin.y, kCollapseSize, kCollapseSize);

        add_rows(&data_, nullptr);
    }

    void BuildPicker::add_filters(const std::vector<PickerTheme>* themes)
    {
        std::set<std::string, std::less<>> kinds;
        std::set<u32> packs;
        collect(&data_, &kinds, &packs);
        const auto add = [&](FilterKey key, std::u16string help) -> widgets::Button& {
            auto& b = content().add<widgets::Button>(key.group == FilterKey::Group::Pack ? std::string(kPackPrefix) + std::to_string(key.pack - 1) : key.name, std::string { });
            b.toggle = true;
            b.tooltip = std::move(help);
            filters_.push_back(&b);
            keys_.push_back(std::move(key));
            return b;
        };
        // A group of one filter would only hide everything; it is left out.
        if (kinds.size() > 1)
        {
            for (const std::string& kind : kinds)
                add({ FilterKey::Group::Object, kind }, std::u16string(strings_.get(style_.object_help + kind)));
        }
        if (themes->size() > 1)
        {
            const std::u16string help(strings_.get(style_.style_help));
            for (const PickerTheme& theme : *themes)
                add({ FilterKey::Group::Theme, theme.name }, theme.title + u'\n' + help);
        }
        for (const u32 pack : packs)
        {
            const std::string number = std::to_string(pack - 1);
            widgets::Button& b = add({ FilterKey::Group::Pack, { }, pack }, std::u16string(strings_.get(style_.pack_name + number)));
            b.icon = style_.pack_filter + number;
            b.icon_scale = style_.pack_icon_scale;
        }
    }

    void BuildPicker::wrap_filters(f32 width)
    {
        laid_filter_width_ = width;
        f32 x = 0;
        f32 y = filters_top_;
        for (usize i = 0; i < filters_.size(); ++i)
        {
            if (i > 0 && keys_[i].group != keys_[i - 1].group)
                x += kGroupGap;
            if (x > 0 && x + kFilter > width)
            {
                x = 0;
                y += kFilter;
            }
            filters_[i]->placement = top_left(x, y, kFilter, kFilter);
            x += kFilter;
        }
        if (!filters_.empty())
            y += kFilter + kGap;
        list_->placement.offsets.y0 = y;
    }

    void BuildPicker::add_rows(const std::vector<PickerRow>* rows, BuildPickerRow* heading)
    {
        for (const PickerRow& r : *rows)
        {
            auto& view = list_->content().add<BuildPickerRow>(r.key.empty() ? "row" : r.key, &style_, &r, heading);
            rows_.push_back(&view);
            add_rows(&r.children, &view);
        }
    }

    std::optional<usize> BuildPicker::take_picked()
    {
        return std::exchange(picked_out_, std::nullopt);
    }

    bool BuildPicker::on_key(const KeyPress& key)
    {
        if (key.key == Key::Escape && !search_->text.empty())
        {
            search_->text.clear();
            return true;
        }
        return widgets::Window::on_key(key);
    }

    void BuildPicker::show_item(usize item)
    {
        for (BuildPickerRow* row : rows_)
        {
            row->picked = !row->is_heading() && row->row().item == item;
            if (auto heading = row->heading(); heading && row->picked)
                heading->open = true;
        }
        dirty_ = true;
    }

    bool BuildPicker::shows(const PickerRow* row) const
    {
        if (!row->children.empty())
            return std::ranges::any_of(row->children, [&](const PickerRow& r) { return shows(&r); });
        if ((!row->kind.empty() && kinds_off.contains(row->kind)) || (!row->style.empty() && styles_off.contains(row->style)))
            return false;
        if (!packs_only.empty() && !packs_only.contains(row->addon))
            return false;
        return query_.empty() || strings::search_folded(row->name).find(query_) != std::u16string::npos;
    }

    void BuildPicker::lay_out()
    {
        list_->placement.offsets.y1 = list_foot_;
        if (!note.empty())
            list_->placement.offsets.y1 -= kNote;
        laid_note_ = !note.empty();
        // As many columns as fit; a heading takes a tile, and its open items follow it. While searching,
        // headings show their matching items as if open.
        laid_width_ = list_->content().rect().width();
        laid_collapsed_ = collapsed;
        // Collapsed, a line each across the list.
        const f32 cell = collapsed ? kLine : kTile;
        const i32 columns = collapsed ? 1 : std::max(1, static_cast<i32>(laid_width_ / kTile));
        i32 column = 0;
        f32 y = 0;
        for (BuildPickerRow* row : rows_)
        {
            bool shown = shows(&row->row());
            for (auto h = row->heading(); h && query_.empty(); h = h->heading())
                shown = shown && h->open;
            row->visible = shown;
            if (!shown)
                continue;
            row->line = collapsed;
            const f32 x = static_cast<f32>(column) * kTile;
            row->placement = collapsed ? top_left(0, y, laid_width_, kLine) : top_left(x, y, kTile, kTile);
            if (++column == columns)
            {
                column = 0;
                y += cell;
            }
        }
        dirty_ = false;
    }

    void BuildPicker::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        if (const f32 width = content().rect().width(); width > 0 && width != laid_filter_width_)
            wrap_filters(width);
        if (collapse_->take_click())
            collapsed = !collapsed;
        collapse_->icon = collapsed ? style_.expand_icon : style_.collapse_icon;
        collapse_->tooltip = std::u16string(strings_.get(collapsed ? kExpandHelp : kCollapseHelp));
        if (list_->content().rect().width() != laid_width_ || note.empty() == laid_note_ || collapsed != laid_collapsed_)
            dirty_ = true;
        if (std::u16string query = strings::search_folded(search_->text); query != query_)
        {
            query_ = std::move(query);
            dirty_ = true;
        }
        for (usize i = 0; i < filters_.size(); ++i)
        {
            widgets::Button& b = *filters_[i];
            const FilterKey& key = keys_[i];
            if (key.group == FilterKey::Group::Pack)
            {
                if (b.take_click())
                {
                    if (!packs_only.erase(key.pack))
                        packs_only.insert(key.pack);
                    dirty_ = true;
                }
                b.on = packs_only.contains(key.pack);
                continue;
            }
            const bool object = key.group == FilterKey::Group::Object;
            auto& off = object ? kinds_off : styles_off;
            if (b.take_click())
            {
                if (!off.erase(key.name))
                    off.insert(key.name);
                dirty_ = true;
            }
            b.on = !off.contains(key.name);
            b.icon = (b.on ? (object ? style_.object_filter : style_.style_filter) : (object ? style_.object_filter_off : style_.style_filter_off)) + key.name;
        }
        for (BuildPickerRow* row : rows_)
            row->dear = cash && !row->row().locked && row->row().cost > *cash;
        for (BuildPickerRow* row : rows_)
        {
            if (!row->take_click() || row->row().locked)
                continue;
            if (row->is_heading())
            {
                row->open = !row->open;
                dirty_ = true;
                continue;
            }
            for (BuildPickerRow* other : rows_)
                other->picked = other == row;
            picked_ = row->row().item;
            picked_out_ = picked_;
        }
        if (dirty_)
            lay_out();
    }

    void BuildPicker::draw(DrawContext& context) const
    {
        widgets::Window::draw(context);
        for (usize i = 0; i < filters_.size(); ++i)
        {
            if (keys_[i].group == FilterKey::Group::Pack && filters_[i]->on)
                context.list.fill(filters_[i]->rect(), style_.pack_on_colour);
        }
        const auto small = context.fonts.get(font::FontRole::Small);
        if (!small)
            return;
        const Rect& s = search_->rect();
        if (search_->text.empty() && !search_->has_keyboard_focus())
            draw_text(&context.list, &*small, strings_.get(kSearchHint), { s.x0 + 4, s.y0, s.x1 - 4, s.y1 }, { style_.hint_colour, Align::Start, Align::Centre, false });
        if (std::ranges::none_of(rows_, [](const BuildPickerRow* row) { return row->visible; }))
            draw_text(&context.list, &*small, strings_.get(kNothing), list_->rect(), { style_.text_colour, Align::Centre, Align::Centre, true });
        if (!note.empty())
        {
            const Rect& l = list_->rect();
            draw_text(&context.list, &*small, note, { l.x0, l.y1, l.x1, l.y1 + kNote }, { style_.text_colour, Align::End, Align::Centre, true });
        }
    }

    BuildPickerRow::BuildPickerRow(std::string name, const BuildPickerStyle* style, const PickerRow* row, BuildPickerRow* heading)
        : Widget(std::move(name))
        , style_(*style)
        , row_(*row)
        , heading_(heading)
    {
        // Name, then what the list once showed under it: the size or what it starts, and the price.
        tooltip = row_.name;
        for (const std::u16string* line : { &row_.size, &row_.price })
        {
            if (!line->empty())
                tooltip += u'\n' + *line;
        }
    }

    void BuildPickerRow::on_release(Point, bool inside)
    {
        if (inside)
            clicked_ = true;
    }

    void BuildPickerRow::draw(DrawContext& context) const
    {
        const Rect& r = rect();
        if (picked || hovered())
            context.list.fill(r, picked ? style_.picked_colour : style_.hover_colour);
        const std::string& corner = is_heading() ? (open ? style_.open_heading : style_.closed_heading) : row_.badge;
        if (line)
        {
            // The picture, the name, and the badges at the end: the pack's last, the theme's before it.
            const f32 inset = (kLine - kLineIcon) / 2;
            if (const auto skin = context.skins.find(row_.icon))
                skin::draw_skin(&context.list, skin, { r.x0 + inset, r.y0 + inset, r.x0 + inset + kLineIcon, r.y0 + inset + kLineIcon });
            if (const auto skin = context.skins.find(corner))
                skin::draw_skin(&context.list, skin, { r.x1 - kLine, r.y0, r.x1, r.y1 });
            if (const auto skin = row_.style.empty() ? std::nullopt : context.skins.find(style_.style_filter + row_.style))
                skin::draw_skin(&context.list, skin, { r.x1 - 2 * kLine, r.y0, r.x1 - kLine, r.y1 });
            if (const auto small = context.fonts.get(font::FontRole::Small))
                draw_text(&context.list, &*small, row_.name, { r.x0 + kLine + inset, r.y0, r.x1 - 2 * kLine, r.y1 }, { style_.text_colour, Align::Start, Align::Centre, false });
            if (dear)
                context.list.fill(r, style_.dear_colour);
            if (row_.locked)
                context.list.fill(r, style_.locked_colour);
            return;
        }
        const f32 inset = (kTile - kTileIcon) / 2;
        if (const auto skin = context.skins.find(row_.icon))
            skin::draw_skin(&context.list, skin, { r.x0 + inset, r.y0 + inset, r.x0 + inset + kTileIcon, r.y0 + inset + kTileIcon });
        if (const auto skin = context.skins.find(corner))
            skin::draw_skin(&context.list, skin, { r.x1 - kBadge, r.y0, r.x1, r.y0 + kBadge });
        if (const auto skin = row_.style.empty() ? std::nullopt : context.skins.find(style_.style_filter + row_.style))
            skin::draw_skin(&context.list, skin, { r.x0, r.y0, r.x0 + kBadge, r.y0 + kBadge });
        if (dear)
            context.list.fill(r, style_.dear_colour);
        if (row_.locked)
            context.list.fill(r, style_.locked_colour);
        if (row_.progress)
        {
            // Chosen by eye: a thin bar along the tile's foot.
            const Rect bar { r.x0 + inset, r.y1 - inset - 4, r.x1 - inset, r.y1 - inset };
            context.list.fill(bar, style_.progress_back);
            context.list.fill({ bar.x0, bar.y0, bar.x0 + (bar.x1 - bar.x0) * std::clamp(*row_.progress, 0.0f, 1.0f), bar.y1 }, style_.progress_colour);
        }
    }

} // namespace rct3::ui::screens::build
