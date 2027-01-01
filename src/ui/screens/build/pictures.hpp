// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window that picks the player's own picture for a billboard, as the game's custom image browser does. The
// folder shown is the title. On the left its entries as a grid of three columns: "up a level", then its folders by
// name, then its pictures, each a small copy over its name. Under the grid the pictures queued for the board, with
// "Queue Image" and "Unqueue Image" below. On the right, once a picture is picked, a larger copy, its name, its
// size and shape, and the billboards it suits, each with its icon, name, ground and price: clicking one starts
// placing it with the picture.
//
// The window knows nothing of files. The owner gives the entries with show_folder() and hears with take_opened()
// the one clicked; answers a picture with show_picture(); hears take_queue() and take_unqueue() and answers with
// show_queue(); and hears with take_sign() the billboard to place.
//
// The window's size and what it holds are the layout file's part "build.pictures" (build_picture_browser); the
// entries and billboards are laid out here.
#pragma once

#include "core/types.hpp"
#include "ui/draw_list.hpp"
#include "ui/layout.hpp"
#include "ui/screens/build/picker.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/list_box.hpp"
#include "ui/widgets/scroll_area.hpp"
#include "ui/widgets/window.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rct3::ui::screens::build
{

    namespace picture_browser
    {
        inline constexpr i32 kColumns = 3;
        inline constexpr f32 kTileHeight = 100;  ///< A picture's small copy over its name
        inline constexpr f32 kFolderHeight = 20; ///< A row of folders, names alone
        inline constexpr f32 kThumbnail = 64;
        inline constexpr f32 kSignHeight = 72; ///< A billboard's row: its icon's tile
    } // namespace picture_browser

    struct PictureBrowserStyle
    {
        widgets::WindowStyle window;
        BuildPickerStyle signs; ///< Of the billboards' icons
        Rect button_inset;      ///< Of the text buttons' text; see Button::text_inset
        Color text_colour { };
        Color tile_colour { };   ///< Behind a picture's small copy
        Color picked_colour { }; ///< Behind the picture picked
    };

    /// One entry of the folder shown.
    struct PictureTile
    {
        std::u16string name;
        TextureId picture = 0; ///< Its small copy; 0 for a folder, or a picture not read
        u32 width = 0;         ///< Of the small copy
        u32 height = 0;
        bool folder = false; ///< A folder, or "up a level"
    };

    inline constexpr std::string_view kPicturesPart = "build.pictures";

    /// The layout's part "build.pictures", built: an error when it has no size or lacks a widget the window finds by
    /// name.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_picture_browser(const InterfaceLayout* layout, const Palette* palette);

    class PictureBrowser : public widgets::Window
    {
    public:
        /// `held` is what build_picture_browser gave; `icon` in the frame's corner.
        PictureBrowser(std::string name, const PictureBrowserStyle* style, std::unique_ptr<Widget> held, std::string icon, std::u16string queue_text, std::u16string unqueue_text, std::u16string suitable_text);

        /// Shows the folder `title` holding `tiles`, none picked.
        void show_folder(std::u16string title, std::vector<PictureTile> tiles);
        /// Shows the picture picked: its larger copy `picture` (0 for none) of `width` by `height`, `name`, the line
        /// of its size and shape, and the billboards it suits.
        void show_picture(TextureId picture, u32 width, u32 height, std::u16string name, std::u16string size, std::vector<PickerRow> signs);
        /// Shows the pictures queued.
        void show_queue(std::vector<std::u16string> names);

        /// The entry clicked since the last call.
        [[nodiscard]] std::optional<usize> take_opened()
        {
            return std::exchange(opened_, std::nullopt);
        }
        /// Whether "Queue Image" was pressed, once.
        [[nodiscard]] bool take_queue()
        {
            return std::exchange(queue_, false);
        }
        /// The place in the queue of the picture to unqueue, once asked.
        [[nodiscard]] std::optional<usize> take_unqueue()
        {
            return std::exchange(unqueue_, std::nullopt);
        }
        /// The item of the billboard clicked, as the owner numbered it.
        [[nodiscard]] std::optional<usize> take_sign()
        {
            return std::exchange(sign_, std::nullopt);
        }

        // For tests and owners that drive the window.
        [[nodiscard]] std::span<widgets::Button* const> tiles() const
        {
            return tiles_;
        }
        [[nodiscard]] std::span<BuildPickerRow* const> signs() const
        {
            return sign_rows_;
        }

        void update(const UpdateContext& context) override;
        void draw(DrawContext& context) const override;

    private:
        PictureBrowserStyle style_;
        widgets::ScrollArea* grid_ = nullptr;
        widgets::ListBox* queue_list_ = nullptr;
        widgets::Button* queue_button_ = nullptr;
        widgets::Button* unqueue_button_ = nullptr;
        Widget* picked_ = nullptr; ///< The right-hand side, hidden until a picture is picked
        Widget* picture_box_ = nullptr;
        widgets::Label* name_ = nullptr;
        widgets::Label* size_ = nullptr;
        widgets::Label* suitable_ = nullptr;
        widgets::ScrollArea* sign_list_ = nullptr;
        std::vector<PictureTile> entries_;
        std::vector<widgets::Button*> tiles_;
        std::vector<PickerRow> sign_data_; ///< What sign_rows_ show; kept as they are while the rows stand
        std::vector<BuildPickerRow*> sign_rows_;
        TextureId picture_ = 0;
        u32 picture_width_ = 0;
        u32 picture_height_ = 0;
        std::optional<usize> chosen_; ///< The entry picked, drawn marked
        std::optional<usize> opened_;
        bool queue_ = false;
        std::optional<usize> unqueue_;
        std::optional<usize> sign_;
    };

} // namespace rct3::ui::screens::build
