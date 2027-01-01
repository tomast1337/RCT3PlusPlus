// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/build_menus.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/track/old_designs.hpp"
#include "save/old_design.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/build/rows.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/screens/park_view/top_bar.hpp"
#include "ui/widgets/button.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <map>
#include <string_view>
#include <utility>

namespace rct3::scene
{

    namespace
    {

        namespace skins = ui::game_skins;

        constexpr std::string_view kListName = "build_list";
        constexpr std::string_view kAllShown = "Rct3pp_AllItemsShown";
        constexpr std::string_view kDesignExtension = ".trk";

        /// The kind a design's ride symbol names, as the build lists name it ("Giga" of "Giga:trr").
        std::string_view design_kind(const DesignFile* design)
        {
            const std::string_view symbol = design->summary.ride_symbol;
            return symbol.substr(0, symbol.find(':'));
        }

    } // namespace

    BuildMenus start_build_menus(const config::game::GameInstall* install, const save::model::RequiredContent* content)
    {
        BuildMenus menus;
        menus.items = std::async(std::launch::async, [root = install->root()] { return rct3::park::read_build_catalogue(&root); }).share();
        if (content != nullptr)
            menus.offer = rct3::park::BuildOffer(content);
        return menus;
    }

    void start_design_scan(BuildMenus* menus, std::vector<std::filesystem::path> folders)
    {
        menus->designs = std::async(std::launch::async, [folders = std::move(folders)] {
                             std::vector<DesignFile> designs;
                             for (const std::filesystem::path& folder : folders)
                             {
                                 const usize first = designs.size();
                                 std::error_code error;
                                 for (auto it = std::filesystem::directory_iterator(folder, error); !error && it != std::filesystem::directory_iterator(); it.increment(error))
                                 {
                                     const std::string extension = it->path().extension().string();
                                     const bool earlier_game = rct3::park::track::old_design_file(&it->path());
                                     if (!strings::equals_ignoring_case(extension, kDesignExtension) && !earlier_game)
                                         continue;
                                     std::ifstream in(it->path(), std::ios::binary);
                                     const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                                     if (earlier_game)
                                     {
                                         // Listed under the ride kind it becomes; its track is matched when it is built.
                                         const auto old = save::read_old_design(std::as_bytes(std::span(raw)));
                                         const auto kind = old ? rct3::park::track::old_ride_kind(&*old) : std::nullopt;
                                         if (!kind)
                                             logging::logger("park").info("design {}: {}", it->path().filename().string(), old ? "no ride like it here" : save::to_string(old.error()));
                                         else
                                             designs.push_back({ it->path(), rct3::park::track::old_design_summary(&*old, *kind) });
                                         continue;
                                     }
                                     auto summary = save::model::read_design_summary(std::as_bytes(std::span(raw)));
                                     if (!summary)
                                     {
                                         logging::logger("park").info("design {}: {}", it->path().filename().string(), save::model::to_string(summary.error()));
                                         continue;
                                     }
                                     summary->picture = { }; // Read again for the one shown, rather than kept for every design
                                     designs.push_back({ it->path(), std::move(*summary) });
                                 }
                                 std::ranges::sort(designs.begin() + static_cast<std::ptrdiff_t>(first), designs.end(), { }, &DesignFile::path);
                             }
                             return designs;
                         }).share();
    }

    std::vector<DesignFile> designs_for(const BuildMenus* menus, std::string_view symbol)
    {
        std::vector<DesignFile> found;
        for (const DesignFile& d : menus->designs.valid() ? menus->designs.get() : std::vector<DesignFile> { })
            if (strings::equals_ignoring_case(design_kind(&d), symbol))
                found.push_back(d);
        return found;
    }

    namespace
    {
        /// Widens `into` to take in every shown button under `w`; the groups holding them span the screen.
        void take_in_shown(const ui::Widget* w, ui::Rect* into)
        {
            if (!w->visible)
                return;
            if (w->children().empty())
            {
                const ui::Rect& r = w->rect();
                *into = { std::min(into->x0, r.x0), std::min(into->y0, r.y0), std::max(into->x1, r.x1), std::max(into->y1, r.y1) };
            }
            for (const auto& child : w->children())
                take_in_shown(&*child, into);
        }
    } // namespace

    bool open_build_list(const BuildMenus* menus, ui::Widget* root, ui::screens::park_view::ToolItem item, const ui::Widget* button, const ui::screens::park_view::ToolRow* bar, const ui::StringTable* strings, const ui::Palette* palette, const ui::InterfaceLayout* layout, const ui::Currency* currency, std::optional<usize> marked)
    {
        const auto list = ui::screens::build::build_list(item);
        if (!list || !menus->items.valid())
            return false;
        // The layout was checked when the program started.
        auto held = ui::screens::build::build_picker_window(layout, palette);
        if (!held)
            return false;
        close_build_list(root);
        // How many saved designs each tracked ride kind has, once they are read.
        std::map<std::string, usize, strings::LessIgnoringCase> design_counts;
        if (menus->designs.valid() && menus->designs.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            for (const DesignFile& d : menus->designs.get())
                ++design_counts[std::string(design_kind(&d))];
        auto rows = ui::screens::build::picker_rows(*list, menus->items.get(), &menus->offer, strings, currency, &design_counts, menus->researching, menus->animals);
        // The billboards are picked in the custom image browser, under the picture they are to show.
        if (*list == rct3::park::BuildList::Billboards)
            rows = { { .name = std::u16string(strings->get("AdMenu_CustomImage")), .key = "AdMenu_CustomImage", .icon = "Obj_Scenery_Adverts", .item = kCustomImageItem } };
        const auto* menu_button = dynamic_cast<const ui::widgets::Button*>(button);
        auto& picker = root->add<ui::screens::build::BuildPicker>(std::string(kListName), skins::build_picker_style(palette), std::move(*held), strings, button->tooltip, menu_button != nullptr ? menu_button->icon : std::string { }, std::move(rows), ui::screens::build::has_theme_filters(*list) ? ui::screens::build::picker_themes(menus->items.get()) : std::vector<ui::screens::build::PickerTheme> { });
        picker.kinds_off = menus->kinds_off;
        picker.styles_off = menus->styles_off;
        picker.packs_only = menus->packs_only;
        if (!menus->offer.known())
            picker.note = std::u16string(strings->get(kAllShown));
        if (marked)
            picker.show_item(*marked);
        // Beside the tool bar and its open menu, so it hides none of their buttons: above them and in their
        // middle along the bottom; on the left edge to their right, level with the button that asked for it and
        // below the park bar. Layout keeps it on the screen.
        const ui::Rect& r = root->rect();
        ui::Rect shown = button->rect();
        take_in_shown(bar, &shown);
        const ui::Point size = menus->size.value_or(ui::Point { picker.placement.offsets.width(), picker.placement.offsets.height() });
        f32 x = (shown.x0 + shown.x1) / 2 - size.x / 2 - r.x0;
        f32 y = shown.y0 - ui::screens::build::build_picker::kGap - size.y - r.y0;
        if (bar->edge() == ui::screens::park_view::ToolRowEdge::Left)
        {
            x = shown.x1 + ui::screens::build::build_picker::kGap - r.x0;
            y = std::max(button->rect().y0 - r.y0, ui::screens::park_view::park_bar::kHeight + ui::screens::build::build_picker::kGap);
        }
        picker.placement = ui::top_left(x, y, size.x, size.y);
        return true;
    }

    bool open_list_of(const BuildMenus* menus, ui::Widget* root, usize index, const ui::screens::park_view::ToolRow* bar, const ui::StringTable* strings, const ui::Palette* palette, const ui::InterfaceLayout* layout, const ui::Currency* currency)
    {
        const std::span<const rct3::park::BuildItem> items = loaded_items(menus);
        const auto item = index < items.size() ? ui::screens::build::list_item(items[index].list) : std::nullopt;
        return item && open_build_list(menus, root, *item, &bar->item(*item), bar, strings, palette, layout, currency, index);
    }

    void close_build_list(ui::Widget* root)
    {
        if (auto open = root->find(kListName))
            root->remove(&*open);
    }

    bool build_list_open(const ui::Widget* root)
    {
        return root->find(kListName).has_value();
    }

    std::optional<rct3::park::BuildItem> update_build_menus(BuildMenus* menus, const ui::Widget* root, std::optional<units::Money> cash)
    {
        menus->hovered.reset();
        if (menus->asked)
        {
            menus->offer_designs = std::exchange(menus->asked_designs, false);
            return std::exchange(menus->asked, std::nullopt);
        }
        auto picker = root->find_as<ui::screens::build::BuildPicker>(kListName);
        if (!picker)
            return std::nullopt;
        picker->cash = cash;
        if (const auto hovered = picker->hovered_item(); hovered != kCustomImageItem)
            menus->hovered = hovered;
        menus->kinds_off = picker->kinds_off;
        menus->styles_off = picker->styles_off;
        menus->packs_only = picker->packs_only;
        const ui::Rect& o = picker->placement.offsets;
        menus->size = ui::Point { o.x1 - o.x0, o.y1 - o.y0 };
        if (const auto picked = picker->take_picked(); picked == kCustomImageItem)
            menus->custom_image = true;
        else if (picked && menus->items.valid())
        {
            const auto& items = menus->items.get();
            if (*picked < items.size())
            {
                logging::logger("ui").info("picked {} from {}", items[*picked].symbol, items[*picked].overlay);
                menus->offer_designs = true;
                return items[*picked];
            }
        }
        return std::nullopt;
    }

} // namespace rct3::scene
