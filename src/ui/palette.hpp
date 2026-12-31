// SPDX-License-Identifier: GPL-3.0-or-later
//
// The interface's colours by role. The frames drawn in code (game_frames.hpp), the game's styles
// (game_style.hpp) and the widgets that draw in code take theirs from a palette, so the whole look can be
// swapped, for a dark one say, by building them from another. All of it is data: assets/ui/palette.json holds
// every colour with what it colours, as we measure the game's own look on screen, and a file of the same shape
// in the user's config folder changes the colours it names.
//
// Shadows stay as they are in every palette, and so do colours that carry meaning rather than look: graph
// series, the map, money gained and spent, ratings and bars that read good or bad, and the tints that darken or
// fade the game's pictures to show a state.
#pragma once

#include "ui/draw_list.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace rct3::ui
{

    struct Palette
    {
        // Ink.
        Color text { };
        Color text_disabled { };
        Color text_on_band { }; ///< On the blue strips, panels and bars
        Color accent { };       ///< Window bands, captions, headings and hovered names
        Color selection { };    ///< Behind a highlighted row or menu item
        Color rule { };         ///< Title rules, the drawer's grip, the slider arrows' edges, where a dragged item drops
        Color text_faint { };   ///< The loading screen's waiting stages and detail
        Color text_warning { };
        Color text_selection { };   ///< Behind selected text
        Color text_composition { }; ///< Behind text being composed
        Color band_selection { };   ///< Behind selected text on a blue band
        Color section_text { };     ///< The info panel's section buttons but the shown one
        Color band_title { };       ///< The small window's title, on its band

        // Paper: what content sits on, and the lines on it.
        Color paper { };
        Color paper_tint { }; ///< Where the game's pictures turn faintly pink
        Color paper_line { }; ///< The fine lines across a window's body, in pairs
        Color paper_line_deep { };
        Color stripe { };     ///< Behind every other row, or the chosen one
        Color side { };       ///< The thin sides of windows and the drawer
        Color panel_edge { }; ///< Round the small window's panel, between the track panel's parts
        Color box_line { };   ///< Round boxes, lists and page arrows
        Color button_rim { };
        Color tick_line { };
        Color message_stripe { }; ///< Behind the older messages but every second one
        Color level_band { };     ///< Behind a scenario level's name in the objectives window
        Color table_stripe { };   ///< Over every other row of a table
        Color box_rule { };       ///< The info panel's page box, two lines on its margin's side
        Color divider { };        ///< Between the parts of a page of tools
        Color view_back { };      ///< In a round view that shows nothing
        Color separator { };      ///< Between groups of menu items and toolbar buttons
        Color window_grip { };    ///< Marks in the bottom-right corner of a resizable window
        Color chosen_shade { };   ///< Behind the chosen tool or buttons on a round panel
        Color chosen_ring { };    ///< Round the button picked on a round panel

        // The blues of frames and controls.
        Color border { }; ///< Round lozenges; the face of scroll arrows and riders
        Color patch { };  ///< Selected rows, the park bar, discs, the land brush
        Color patch_border { };
        Color disc_border { };
        Color icon { }; ///< The window's icon disc, the light on button faces, level bars
        Color face_top { };
        Color face_rim { };
        Color line { }; ///< Round the front screen's disc, across its strip
        Color spinner { };
        Color strip { }; ///< The round panels' strips, the title button
        Color backdrop { };
        Color heading_band { }; ///< Behind a table's or a list's headings
        Color slider_rail { };
        Color brush_dot { }; ///< In the middle of the land brush

        // Controls that cannot be used.
        Color disabled_light { };
        Color disabled_fill { };
        Color disabled_rim { };
        Color disabled_spinner { };

        // Small parts.
        Color heading_box { };
        Color heading_sign { };
        Color slider_arrow { };
        Color colour_ring { }; ///< Behind a colour in the colour picker
        Color colour_current { };
        Color colour_back { };
        Color colour_back_line { };

        // The front screen.
        Color veil { }; ///< Round the menu's disc
        Color under_ring { };
        Color ring { };
        Color title_paper { };
        Color label_band { };

        // Bars and graphs.
        Color level_back { }; ///< A level bar set by pressing along it, past its value
        Color bar_shade { };  ///< Behind the filled part of a line's bar
        Color research_bar { };
        Color plot_paper { }; ///< Behind a management window's graph
        Color plot_back { };  ///< Behind a graph on a panel
        Color plot_rule { };  ///< A graph's level lines and ticks
        Color plot_marker { };
        Color progress_track { }; ///< The loading screen's bar
        Color progress_fill { };
        Color progress_edge { }; ///< Round the bar, and the stages' markers

        // The lists of things to build.
        Color hover_wash { }; ///< Over the item under the pointer
        Color picked_wash { };
        Color pack_on { };     ///< Behind a pack filter that is on
        Color locked_veil { }; ///< Over items not invented yet

        // Over the screen.
        Color modal_shade { };  ///< Over what a modal window shuts out
        Color limit_shade { };  ///< Over what a tutorial step shuts out
        Color usable_light { }; ///< Under what a tutorial step leaves usable
        Color focus_mark { };   ///< Round the widget with the keyboard focus
        Color world_label { };  ///< Behind labels over the park

        // The map window's legend.
        Color map_text { };
        Color map_text_off { }; ///< Of a kind of thing hidden on the map
        Color map_hover { };
        Color swatch_line { };

        // The display sequencer.
        Color sequencer_back { };
        Color sequencer_stripe { }; ///< Behind every other lane
        Color sequencer_rule { };   ///< The ruler's marks
        Color sequencer_rule_text { };
        Color sequencer_wave { }; ///< The music's loudness
        Color sequencer_marker { };
        Color sequencer_picked { }; ///< Round the picked bar
    };

    /// The colours `json` names over `base`; an error when it is not a JSON object, names a colour the palette
    /// lacks, or a value is not "#rrggbb" or "#rrggbbaa".
    [[nodiscard]] std::expected<Palette, std::string> parse_palette(std::string_view json, Palette base);

    /// The game's own look (assets/ui/palette.json), read once.
    [[nodiscard]] const Palette& builtin_palette();

    /// Calls `visit(section, name, colour)` for every colour of `palette`, by its name in the palette file.
    template<typename P, typename Visit> void each_palette_colour(P* palette, Visit visit)
    {
        visit("ink", "text", &palette->text);
        visit("ink", "text_disabled", &palette->text_disabled);
        visit("ink", "text_on_band", &palette->text_on_band);
        visit("ink", "accent", &palette->accent);
        visit("ink", "selection", &palette->selection);
        visit("ink", "rule", &palette->rule);
        visit("ink", "text_faint", &palette->text_faint);
        visit("ink", "text_warning", &palette->text_warning);
        visit("ink", "text_selection", &palette->text_selection);
        visit("ink", "text_composition", &palette->text_composition);
        visit("ink", "band_selection", &palette->band_selection);
        visit("ink", "section_text", &palette->section_text);
        visit("ink", "band_title", &palette->band_title);
        visit("paper", "paper", &palette->paper);
        visit("paper", "paper_tint", &palette->paper_tint);
        visit("paper", "paper_line", &palette->paper_line);
        visit("paper", "paper_line_deep", &palette->paper_line_deep);
        visit("paper", "stripe", &palette->stripe);
        visit("paper", "side", &palette->side);
        visit("paper", "panel_edge", &palette->panel_edge);
        visit("paper", "box_line", &palette->box_line);
        visit("paper", "button_rim", &palette->button_rim);
        visit("paper", "tick_line", &palette->tick_line);
        visit("paper", "message_stripe", &palette->message_stripe);
        visit("paper", "level_band", &palette->level_band);
        visit("paper", "table_stripe", &palette->table_stripe);
        visit("paper", "box_rule", &palette->box_rule);
        visit("paper", "divider", &palette->divider);
        visit("paper", "view_back", &palette->view_back);
        visit("paper", "separator", &palette->separator);
        visit("paper", "window_grip", &palette->window_grip);
        visit("paper", "chosen_shade", &palette->chosen_shade);
        visit("paper", "chosen_ring", &palette->chosen_ring);
        visit("blues", "border", &palette->border);
        visit("blues", "patch", &palette->patch);
        visit("blues", "patch_border", &palette->patch_border);
        visit("blues", "disc_border", &palette->disc_border);
        visit("blues", "icon", &palette->icon);
        visit("blues", "face_top", &palette->face_top);
        visit("blues", "face_rim", &palette->face_rim);
        visit("blues", "line", &palette->line);
        visit("blues", "spinner", &palette->spinner);
        visit("blues", "strip", &palette->strip);
        visit("blues", "backdrop", &palette->backdrop);
        visit("blues", "heading_band", &palette->heading_band);
        visit("blues", "slider_rail", &palette->slider_rail);
        visit("blues", "brush_dot", &palette->brush_dot);
        visit("disabled", "disabled_light", &palette->disabled_light);
        visit("disabled", "disabled_fill", &palette->disabled_fill);
        visit("disabled", "disabled_rim", &palette->disabled_rim);
        visit("disabled", "disabled_spinner", &palette->disabled_spinner);
        visit("small_parts", "heading_box", &palette->heading_box);
        visit("small_parts", "heading_sign", &palette->heading_sign);
        visit("small_parts", "slider_arrow", &palette->slider_arrow);
        visit("small_parts", "colour_ring", &palette->colour_ring);
        visit("small_parts", "colour_current", &palette->colour_current);
        visit("small_parts", "colour_back", &palette->colour_back);
        visit("small_parts", "colour_back_line", &palette->colour_back_line);
        visit("front_screen", "veil", &palette->veil);
        visit("front_screen", "under_ring", &palette->under_ring);
        visit("front_screen", "ring", &palette->ring);
        visit("front_screen", "title_paper", &palette->title_paper);
        visit("front_screen", "label_band", &palette->label_band);
        visit("bars", "level_back", &palette->level_back);
        visit("bars", "bar_shade", &palette->bar_shade);
        visit("bars", "research_bar", &palette->research_bar);
        visit("bars", "plot_paper", &palette->plot_paper);
        visit("bars", "plot_back", &palette->plot_back);
        visit("bars", "plot_rule", &palette->plot_rule);
        visit("bars", "plot_marker", &palette->plot_marker);
        visit("bars", "progress_track", &palette->progress_track);
        visit("bars", "progress_fill", &palette->progress_fill);
        visit("bars", "progress_edge", &palette->progress_edge);
        visit("build_lists", "hover_wash", &palette->hover_wash);
        visit("build_lists", "picked_wash", &palette->picked_wash);
        visit("build_lists", "pack_on", &palette->pack_on);
        visit("build_lists", "locked_veil", &palette->locked_veil);
        visit("overlays", "modal_shade", &palette->modal_shade);
        visit("overlays", "limit_shade", &palette->limit_shade);
        visit("overlays", "usable_light", &palette->usable_light);
        visit("overlays", "focus_mark", &palette->focus_mark);
        visit("overlays", "world_label", &palette->world_label);
        visit("map", "map_text", &palette->map_text);
        visit("map", "map_text_off", &palette->map_text_off);
        visit("map", "map_hover", &palette->map_hover);
        visit("map", "swatch_line", &palette->swatch_line);
        visit("sequencer", "sequencer_back", &palette->sequencer_back);
        visit("sequencer", "sequencer_stripe", &palette->sequencer_stripe);
        visit("sequencer", "sequencer_rule", &palette->sequencer_rule);
        visit("sequencer", "sequencer_rule_text", &palette->sequencer_rule_text);
        visit("sequencer", "sequencer_wave", &palette->sequencer_wave);
        visit("sequencer", "sequencer_marker", &palette->sequencer_marker);
        visit("sequencer", "sequencer_picked", &palette->sequencer_picked);
    }

} // namespace rct3::ui
