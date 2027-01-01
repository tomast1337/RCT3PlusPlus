// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/pictures.hpp"

#include "core/maybe.hpp"
#include "ui/skin/library.hpp"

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

        /// An entry of the grid: a folder's name, or a picture's small copy over its name.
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
                if (!tile->folder)
                    text_inset = { 0, kThumbnail + 8, 0, 0 };
            }
            bool picked = false;

            void draw(DrawContext& context) const override
            {
                const Rect& r = rect();
                if (picked)
                    context.list.fill(r, style_.picked_colour);
                if (!tile_.folder)
                {
                    const f32 x = r.x0 + (r.width() - kThumbnail) / 2;
                    const Rect box { x, r.y0 + 4, x + kThumbnail, r.y0 + 4 + kThumbnail };
                    context.list.fill(box, style_.tile_colour);
                    if (tile_.picture != 0)
                        context.list.image(fit_inside(box, tile_.width, tile_.height), tile_.picture, { 0, 0, 1, 1 });
                }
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

    PictureBrowser::PictureBrowser(std::string name, const PictureBrowserStyle* style, std::unique_ptr<Widget> held, std::string icon, std::u16string queue_text, std::u16string unqueue_text, std::u16string suitable_text)
        : widgets::Window(std::move(name), style->window, held->placement.offsets.width() + style->window.content_inset.x0 + style->window.content_inset.x1, held->placement.offsets.height() + style->window.content_inset.y0 + style->window.content_inset.y1)
        , style_(*style)
    {
        this->icon = std::move(icon);
        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));
        grid_ = core::as_pointer(body.find_as<widgets::ScrollArea>("grid"));
        queue_list_ = core::as_pointer(body.find_as<widgets::ListBox>("queued"));
        queue_button_ = core::as_pointer(body.find_as<widgets::Button>("queue"));
        queue_button_->text = std::move(queue_text);
        queue_button_->text_inset = style->button_inset;
        unqueue_button_ = core::as_pointer(body.find_as<widgets::Button>("unqueue"));
        unqueue_button_->text = std::move(unqueue_text);
        unqueue_button_->text_inset = style->button_inset;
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
        // Folders fill rows of their own, names alone; pictures follow on a fresh row.
        f32 y = 0;
        i32 column = 0;
        for (usize i = 0; i < entries_.size(); ++i)
        {
            const bool folder = entries_[i].folder;
            if (column > 0 && i > 0 && entries_[i - 1].folder != folder)
            {
                y += entries_[i - 1].folder ? kFolderHeight : kTileHeight;
                column = 0;
            }
            auto& tile = grid.add<PictureTileButton>(std::format("entry{}", i), &style_, &entries_[i]);
            const f32 height = folder ? kFolderHeight : kTileHeight;
            const f32 left = static_cast<f32>(column) / kColumns;
            tile.placement = { { left, 0, left + 1.0f / kColumns, 0 }, { 0, y, 0, y + height } };
            tiles_.push_back(&tile);
            if (++column == kColumns)
            {
                column = 0;
                y += height;
            }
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
        f32 y = 0;
        for (const PickerRow& row : sign_data_)
        {
            auto& icon = list.add<BuildPickerRow>(row.key, &style_.signs, &row, nullptr);
            icon.placement = top_left(0, y, kSignHeight, kSignHeight);
            sign_rows_.push_back(&icon);
            std::u16string lines = row.name + u"\n" + row.size + u"\n" + row.price;
            auto& text = list.add<widgets::Label>(row.key + "_text", std::move(lines));
            text.placement = { { 0, 0, 1, 0 }, { kSignHeight, y + 4, 0, y + kSignHeight } };
            text.style.colour = style_.text_colour;
            text.style.wrap = true;
            y += kSignHeight;
        }
        picked_->visible = true;
    }

    void PictureBrowser::show_queue(std::vector<std::u16string> names)
    {
        queue_list_->items = std::move(names);
        if (!queue_list_->items.empty() && !queue_list_->selected())
            queue_list_->select(0);
        unqueue_button_->visible = !queue_list_->items.empty();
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
            static_cast<PictureTileButton*>(tiles_[i])->picked = chosen_ == i;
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
        if (picture_ == 0 || !picked_->visible)
            return;
        const Rect& r = picture_box_->rect();
        context.list.image(fit_inside(r, picture_width_, picture_height_), picture_, { 0, 0, 1, 1 });
    }

} // namespace rct3::ui::screens::build
