// SPDX-License-Identifier: GPL-3.0-or-later
//
// design-import: how coaster designs of the two earlier games (.td4, .td6) come over as this game's tracks.
//
//   design-import --game DIR FILE...
//
// For each file: the kind of ride it becomes, how many of its pieces have a counterpart in that ride's track, each
// piece left out and why, and whether its track closes into a circuit.
#include "config/game/install.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "park/build_catalogue.hpp"
#include "park/track/old_designs.hpp"
#include "park/track/pieces.hpp"
#include "park/track/rules.hpp"
#include "save/old_design.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    const rct3::logging::Logger out = rct3::logging::logger("design-import");
} // namespace

using namespace rct3;

// NOLINTNEXTLINE(misc-const-correctness): the standard fixes main's signature
int main(int argc, char** argv)
{
    const logging::Config config { .memory_capacity = 0, .plain = true };
    logging::configure(&config);
    std::filesystem::path game;
    std::vector<std::filesystem::path> files;
    for (i32 i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if (arg == "--game" && i + 1 < argc)
            game = argv[++i];
        else
            files.emplace_back(arg);
    }
    if (game.empty() || files.empty())
    {
        out.error("usage: design-import --game DIR FILE...");
        return 2;
    }
    const auto install = config::game::open_game_install(&game);
    if (!install)
    {
        out.error("{}: not a game folder", game.string());
        return 2;
    }
    const std::vector<park::BuildItem> items = park::read_build_catalogue(&install->root());
    const save::model::TerrainGrid grid { .tile_size_x = 4, .tile_size_z = 4 };
    // Each ride kind's pieces, shaped for it, loaded once.
    struct Kind
    {
        park::track::PieceCatalogue catalogue;
        park::track::TrackRules rules;
    };
    std::map<std::string, Kind, std::less<>> kinds;
    i32 failed = 0;
    usize total = 0, matched = 0;
    for (const std::filesystem::path& path : files)
    {
        std::ifstream in(path, std::ios::binary);
        const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto design = save::read_old_design(std::as_bytes(std::span(raw)));
        const std::string name = path.filename().string();
        if (!design)
        {
            out.info("{}: refused: {}", name, save::to_string(design.error()));
            ++failed;
            continue;
        }
        const auto kind = park::track::old_ride_kind(&*design);
        if (!kind)
        {
            out.info("{}: refused: no ride like type {} here", name, design->ride_type);
            ++failed;
            continue;
        }
        // 1. The ride kind's pieces, as a new ride of it builds them.
        if (!kinds.contains(*kind))
        {
            const auto item = std::ranges::find_if(items, [&](const park::BuildItem& b) { return b.kind == park::BuildKind::TrackedRide && strings::equals_ignoring_case(b.symbol, *kind); });
            const auto file = item != items.end() ? install->find(std::format("{}.common.ovl", item->overlay)) : std::nullopt;
            Kind loaded;
            if (const auto overlay = file ? std::optional(ovl::Overlay::load(&*file)) : std::nullopt; overlay && *overlay)
            {
                loaded.rules = park::track::load_track_rules(&*file, item->symbol);
                for (const std::string& named : park::track::named_overlays(&**overlay, item->overlay))
                    if (const auto found = install->find(std::format("{}.common.ovl", named)))
                        if (auto pieces = park::track::load_piece_catalogue(&*found, named); pieces && !pieces->pieces.empty())
                        {
                            loaded.catalogue = std::move(*pieces);
                            break;
                        }
                park::track::shape_for_ride(&loaded.catalogue.pieces, &loaded.rules);
            }
            kinds.emplace(std::string(*kind), std::move(loaded));
        }
        const Kind& ride = kinds.find(*kind)->second;
        if (ride.catalogue.pieces.empty())
        {
            out.info("{}: refused: no pieces for {}", name, *kind);
            ++failed;
            continue;
        }
        // 2. Its track in those pieces.
        const auto track = park::track::import_old_track(design->pieces, &ride.catalogue, &ride.rules, &grid);
        total += design->pieces.size();
        matched += track.matched;
        out.info("{}: {} (type {}, vehicle {}{}): {}/{} pieces matched, {} laid, {} stand-ins, {} chains lost, {}{}", name, *kind, design->ride_type, design->vehicle.empty() ? std::to_string(design->vehicle_number) : design->vehicle, design->game == save::OldGame::Second ? "" : ", first game", track.matched, design->pieces.size(), track.pieces.size(), track.stand_ins, track.lost_chains, track.closed ? "closed" : "open", design->scenery > 0 ? std::format(", {} scenery items dropped", design->scenery) : "");
        // Left out, by type: one line each.
        std::map<std::pair<u8, park::track::OldMiss>, i32> missed;
        for (const park::track::OldPieceMiss& m : track.missed)
            ++missed[{ m.type, m.why }];
        for (const auto& [key, n] : missed)
            out.info("    {}x {} ({}): {}", n, park::track::old_shape(key.first).name, key.first, park::track::to_string(key.second));
    }
    out.info("{} of {} pieces matched over {} files, {} refused", matched, total, files.size(), failed);
    return failed == static_cast<i32>(files.size()) ? 1 : 0;
}
