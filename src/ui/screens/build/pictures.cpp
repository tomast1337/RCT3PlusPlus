// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/pictures.hpp"

#include "core/maybe.hpp"
#include "ui/skin/library.hpp"
#include "ui/text_layout.hpp"
#include "ui/widgets/panel.hpp"

#include <algorithm>
#include <format>

namespace rct3::ui::screens::build
{

    namespace
    {
        using namespace picture_browser;

        /// `width` by `height` fitted inside `box`, in its middle.
        Rect fit_inside(Rect box, u32 width, u32 height)
        {
            if (width == 0 || height == 0)
                return box;
            const f32 scale = std::min(box.width() / static_cast<f32>(width), box.height() / static_cast<f32>(height));
            const f32 w = static_cast<f32>(width) * scale;
            const f32 h = static_cast<f32>(height) * scale;
            const f32 x = box.x0 + (box.width() - w) / 2;
            const f32 y = box.y0 + (box.height() - h) / 2;
            return { x, y, x + w, y + h };
        }

        /// An entry of the grid: a small copy of the picture, or the folder icon, over its name.
        class PictureTileButton final : public widgets::Button
        {
        public:
            PictureTileButton(std::string name, const PictureBrowserStyle* style, const PictureTile* tile)
                : widgets::Button(std::move(name), { })
                , style_(*style)
                , tile_(*tile)
            {
                text = tile->name;
                text_colour = style->text_colour;
                text_inset = { 0, kThumbnail + 8, 0, 0 };
            }
            bool picked = false;

            void draw(DrawContext& context) const override
            {
                const Rect& r = rect();
                const f32 x = r.x0 + (r.width() - kThumbnail) / 2;
                const Rect box { x, r.y0 + 4, x + kThumbnail, r.y0 + 4 + kThumbnail };
                if (picked)
                    context.list.fill({ x - 18, r.y0, x + kThumbnail + 18, r.y1 - 4 }, style_.picked_colour);
                context.list.fill(box, style_.tile_colour);
                if (const auto skin = tile_.folder ? context.skins.find(tile_.up ? style_.up_icon : style_.folder_icon) : std::nullopt)
                    skin::draw_skin(&context.list, skin, box);
                else if (tile_.picture != 0)
                    context.list.image(fit_inside(box, tile_.width, tile_.height), tile_.picture, { 0, 0, 1, 1 });
                widgets::Button::draw(context);
            }

        private:
            const PictureBrowserStyle& style_;
            const PictureTile& tile_;
        };
    } // namespace

    std::expected<std::unique_ptr<Widget>, std::string> build_picture_browser(const InterfaceLayout* layout, const Palette* palette)
    {
        const BuildContext context { .palette = palette };
        auto held = build_part(layout, kPicturesPart, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kPicturesPart));
        for (const std::string_view scroll : { "grid", "picked/signs" })
        {
            if (!(*held)->find(scroll) || dynamic_cast<const widgets::ScrollArea*>(&*(*held)->find(scroll)) == nullptr)
                return std::unexpected(std::format("{} needs a scroll named {}", kPicturesPart, scroll));
        }
        if (!(*held)->find("queued") || dynamic_cast<const widgets::ListBox*>(&*(*held)->find("queued")) == nullptr)
            return std::unexpected(std::format("{} needs a list named queued", kPicturesPart));
        for (const std::string_view button : { "queue", "unqueue" })
        {
            if (!(*held)->find(button) || dynamic_cast<const widgets::Button*>(&*(*held)->find(button)) == nullptr)
                return std::unexpected(std::format("{} needs a button named {}", kPicturesPart, button));
        }
        if (!(*held)->find("picked/picture"))
            return std::unexpected(std::format("{} needs a group named picked/picture", kPicturesPart));
        for (const std::string_view label : { "picked/name", "picked/size", "picked/suitable" })
        {
            if (!(*held)->find(label) || dynamic_cast<const widgets::Label*>(&*(*held)->find(label)) == nullptr)
                return std::unexpected(std::format("{} needs a label named {}", kPicturesPart, label));
        }
        return held;
    }

    PictureBrowser::PictureBrowser(std::string name, const PictureBrowserStyle* style, std::unique_ptr<Widget> held, std::u16string queue_text, std::u16string unqueue_text, std::u16string suitable_text)
        : widgets::Window(std::move(name), style->window, held->placement.offsets.width() + style->window.content_inset.x0 + style->window.content_inset.x1, held->placement.offsets.height() + style->window.content_inset.y0 + style->window.content_inset.y1)
        , style_(*style)
    {
        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));
        grid_ = core::as_pointer(body.find_as<widgets::ScrollArea>("grid"));
        grid_pane_ = core::as_pointer(body.find("grid_pane"));
        queue_pane_ = core::as_pointer(body.find("queue_pane"));
        queue_list_ = core::as_pointer(body.find_as<widgets::ListBox>("queued"));
        queue_button_ = core::as_pointer(body.find_as<widgets::Button>("queue"));
        queue_button_->text = std::move(queue_text);
        unqueue_button_ = core::as_pointer(body.find_as<widgets::Button>("unqueue"));
        unqueue_button_->text = std::move(unqueue_text);
        picked_ = core::as_pointer(body.find("picked"));
        picture_box_ = core::as_pointer(picked_->find("picture"));
        name_ = core::as_pointer(picked_->find_as<widgets::Label>("name"));
        size_ = core::as_pointer(picked_->find_as<widgets::Label>("size"));
        suitable_ = core::as_pointer(picked_->find_as<widgets::Label>("suitable"));
        suitable_->text = std::move(suitable_text);
        for (widgets::Label* label : { name_, size_, suitable_ })
            label->style.colour = style->text_colour;
        sign_list_ = core::as_pointer(picked_->find_as<widgets::ScrollArea>("signs"));
        picked_->visible = false;
        // The words and arrows are drawn by the window, the buttons only take the clicks.
        for (widgets::Button* button : { queue_button_, unqueue_button_ })
        {
            button->text_colour = hex("#00000000");
            button->disabled_text_colour = hex("#00000000");
        }
        show_queue({ });
    }

    void PictureBrowser::show_folder(std::u16string title, std::vector<PictureTile> tiles)
    {
        this->title = std::move(title);
        Widget& grid = grid_->content();
        while (!grid.children().empty())
            (void)grid.remove(&*grid.children().back());
        tiles_.clear();
        entries_ = std::move(tiles);
        chosen_.reset();
        picked_->visible = false;
        for (usize i = 0; i < entries_.size(); ++i)
        {
            auto& tile = grid.add<PictureTileButton>(std::format("entry{}", i), &style_, &entries_[i]);
            const f32 left = static_cast<f32>(i % kColumns) / kColumns;
            const f32 y = static_cast<f32>(i / kColumns) * kTileHeight;
            tile.placement = { { left, 0, left + 1.0f / kColumns, 0 }, { 0, y, 0, y + kTileHeight } };
            tiles_.push_back(&tile);
        }
    }

    void PictureBrowser::show_picture(TextureId picture, u32 width, u32 height, std::u16string name, std::u16string size, std::vector<PickerRow> signs)
    {
        picture_ = picture;
        picture_width_ = width;
        picture_height_ = height;
        name_->text = std::move(name);
        size_->text = std::move(size);
        Widget& list = sign_list_->content();
        while (!list.children().empty())
            (void)list.remove(&*list.children().back());
        sign_rows_.clear();
        sign_data_ = std::move(signs);
        // The rows show no theme badge, as the game's do not.
        for (PickerRow& row : sign_data_)
            row.style.clear();
        f32 y = 0;
        for (const PickerRow& row : sign_data_)
        {
            auto& back = list.add<widgets::Panel>(row.key + "_back", std::string { });
            back.colour = style_.row_colour;
            back.placement = { { 0, 0, 1, 0 }, { 0, y + 1, 0, y + kSignHeight - 1 } };
            // The row's icon on its left and the game's badge in its right corner, as the build lists draw a tile.
            auto& icon = list.add<BuildPickerRow>(row.key, &style_.signs, &row, nullptr);
            icon.placement = { { 0, 0, 1, 0 }, { 0, y - 2, 0, y + kSignHeight - 2 } };
            sign_rows_.push_back(&icon);
            auto& name = list.add<widgets::Label>(row.key + "_name", row.name);
            name.placement = { { 0, 0, 1, 0 }, { kSignHeight, y + 2, -16, y + 18 } };
            auto& facts = list.add<widgets::Label>(row.key + "_text", row.size + u"\n" + row.price);
            facts.placement = { { 0, 0, 1, 0 }, { kSignHeight, y + kSignHeight - 30, 0, y + kSignHeight } };
            for (widgets::Label* label : { &name, &facts })
                label->style.colour = style_.text_colour;
            y += kSignHeight;
        }
        picked_->visible = true;
    }

    void PictureBrowser::show_queue(std::vector<std::u16string> names)
    {
        queue_list_->items = std::move(names);
        if (!queue_list_->items.empty() && !queue_list_->selected())
            queue_list_->select(0);
        // The queue's pane shows once something is queued, and the grid gives it room.
        const bool queued = !queue_list_->items.empty();
        unqueue_button_->visible = queued;
        queue_list_->visible = queued;
        queue_pane_->visible = queued;
        const f32 foot = queued ? queue_pane_->placement.offsets.y0 - 5 : queue_pane_->placement.offsets.y1;
        grid_pane_->placement.offsets.y1 = foot;
        grid_->placement.offsets.y1 = foot - kPaneOverhang;
    }

    void PictureBrowser::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        for (usize i = 0; i < tiles_.size(); ++i)
        {
            if (!tiles_[i]->take_click())
                continue;
            opened_ = i;
            if (!entries_[i].folder)
                chosen_ = i;
        }
        for (usize i = 0; i < tiles_.size(); ++i)
        {
            auto* tile = static_cast<PictureTileButton*>(tiles_[i]);
            tile->picked = chosen_ == i;
            tile->text_colour = tile->picked ? style_.picked_text_colour : style_.text_colour;
        }
        for (BuildPickerRow* row : sign_rows_)
        {
            if (row->take_click())
                sign_ = row->row().item;
        }
        queue_button_->enabled = chosen_.has_value();
        if (queue_button_->take_click() && chosen_)
            queue_ = true;
        if (unqueue_button_->take_click() && queue_list_->selected())
            unqueue_ = queue_list_->selected();
    }

    void PictureBrowser::draw(DrawContext& context) const
    {
        widgets::Window::draw(context);
        // Queue Image and Unqueue Image: the game's arrow, then the words.
        const auto font = context.fonts.get(font::FontRole::Small);
        for (const auto& [button, arrow] : { std::pair { queue_button_, &style_.queue_icon }, std::pair { unqueue_button_, &style_.unqueue_icon } })
        {
            if (!button->visible)
                continue;
            const Rect& r = button->rect();
            const Color tint = button->enabled ? kWhite : hex("#ffffff80");
            if (const auto skin = context.skins.find(*arrow))
                skin::draw_skin(&context.list, skin, { r.x0, r.y0, r.x0 + kButtonIcon, r.y0 + kButtonIcon }, tint);
            if (font)
                draw_text(&context.list, &*font, button->text, { r.x0 + kButtonIcon + 6, r.y0, r.x1, r.y1 }, { button->enabled ? style_.text_colour : context.palette.text_disabled, Align::Start, Align::Centre, false });
        }
        if (!picked_->visible)
            return;
        const Rect& r = picture_box_->rect();
        context.list.fill(r, style_.tile_colour);
        if (picture_ != 0)
            context.list.image(fit_inside(r, picture_width_, picture_height_), picture_, { 0, 0, 1, 1 });
    }

} // namespace rct3::ui::screens::build
