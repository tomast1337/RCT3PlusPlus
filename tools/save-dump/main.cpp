// SPDX-License-Identifier: GPL-3.0-or-later
//
// save-dump: print the container structure of a park or scenario save file.
//
//   save-dump --people PATH...   (people and animals model: counts and validation summary)
//   save-dump --people --animals PATH...   (and every wild animal: duck, gull, fish)
//   save-dump --fences PATH...   (each ride's kind and the fence it has)
//   save-dump --music PATH...    (the tune each ride and loudspeaker plays, by file name)
//   save-dump --trains PATH...   (saved trains and cars grouped by state number, with what each shows)
//   save-dump --paths PATH...    (raised paths and queues grouped by stored slope, with their pieces and heights)
//   save-dump --effect PATH...   (particle effects: emitters, particles, the pictures they use and the most alive at once)
//   save-dump --display PATH...  (firework displays: launchers, shots and how long they run)
//   save-dump --show-effect PATH... (laser, water jet and laser drawing files: their settings and timelines)
//   save-dump --round-trip PATH...  (each file read and written again: guest groups (.txt) and flight files (.fcr)
//                                    byte for byte; effect files (.frw .las .wjt .lwr) the same once written; a park's
//                                    camera flights through a flight file and back)
//   save-dump [--classes] [--objects] [--values CLASS] [--object ID] [--check] PATH
//   save-dump [--classes] [--objects] [--values CLASS] [--object ID] [--check] [--rides] PATH
//
// Prints the section table, header words, the class table summary and per-class object counts.
// --values CLASS and --object ID print decoded attribute values of the matching objects. --check decodes
// every object and reports how many values were produced, left raw or failed to fit their layout, and how
// many references resolve to an object in the file.
// Exit status is 0 when the file parses and its checksum (if any) matches.
#include "core/types.hpp"
#include "image/png_encoder.hpp"
#include "logging/log.hpp"
#include "park/camera_flight.hpp"
#include "park/person/group_file.hpp"
#include "particles/display.hpp"
#include "particles/effect.hpp"
#include "particles/show_effect.hpp"
#include "particles/simulation.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/park/rating.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    // Reports go out as plain lines, problems to standard error.
    const rct3::logging::Logger out = rct3::logging::logger("save-dump");
} // namespace

namespace
{

    using rct3::save::Value;
    using rct3::save::ValueKind;

    // Each value takes one line, after its indent and its name in a struct.
    void print_value(const Value* v, usize indent, std::optional<std::string_view> name)
    {
        const std::string head = std::format("{}{}", std::string(indent, ' '), name ? std::format("{} = ", *name) : "");
        switch (v->kind())
        {
            case ValueKind::Raw:
            {
                const auto raw = v->raw();
                std::string line = std::format("{}raw[{}]", head, raw.size());
                for (usize i = 0; i < raw.size() && i < 16; ++i)
                    line += std::format(" {:02x}", static_cast<u32>(raw[i]));
                if (raw.size() > 16)
                    line += " ...";
                out.info("{}", line);
                return;
            }
            case ValueKind::Bool:
                out.info("{}{}", head, v->as_bool() ? "true" : "false");
                return;
            case ValueKind::Integer:
                out.info("{}{}", head, v->as_integer());
                return;
            case ValueKind::Float:
                out.info("{}{:g}", head, static_cast<f64>(v->as_float()));
                return;
            case ValueKind::String:
                out.info("{}\"{}\"", head, v->text());
                return;
            case ValueKind::Reference:
                if (v->as_reference() == 0)
                    out.info("{}null", head);
                else
                    out.info("{}ref {}", head, v->as_reference());
                return;
            case ValueKind::Vector3:
            case ValueKind::Orientation:
            case ValueKind::Matrix44:
            case ValueKind::FloatArray:
            {
                std::string line = std::format("{}{}[", head, rct3::save::to_string(v->kind()));
                const auto f = v->floats();
                for (usize i = 0; i < f.size() && i < 24; ++i)
                    line += std::format("{}{:g}", i ? " " : "", static_cast<f64>(f[i]));
                if (f.size() > 24)
                    line += std::format(" ... ({})", f.size());
                out.info("{}]", line);
                return;
            }
            case ValueKind::List:
            {
                out.info("{}list[{}]", head, v->items().size());
                usize shown = 0;
                for (const auto& item : v->items())
                {
                    if (++shown > 8)
                    {
                        out.info("{}...", std::string(indent + 2, ' '));
                        break;
                    }
                    print_value(&item, indent + 2, std::nullopt);
                }
                return;
            }
            case ValueKind::Struct:
            {
                out.info("{}{{", head);
                for (usize i = 0; i < v->items().size(); ++i)
                    print_value(&v->items()[i], indent + 2, v->names()[i]);
                out.info("{}}}", std::string(indent, ' '));
                return;
            }
        }
    }

    struct RefCount
    {
        usize total = 0;
        usize null = 0;
        usize resolved = 0;
    };

    void count_refs(const Value* v, const rct3::save::ObjectIndex* index, RefCount* rc)
    {
        if (v->kind() == ValueKind::Reference)
        {
            ++rc->total;
            if (v->as_reference() == 0)
                ++rc->null;
            else if (index->find(v->as_reference()))
                ++rc->resolved;
        }
        for (const auto& item : v->items())
            count_refs(&item, index, rc);
    }

    // The sweeps over many files are picked by a flag anywhere on the command line.
    bool has_flag(i32 argc, char** argv, std::string_view flag)
    {
        return std::any_of(argv + 1, argv + argc, [&](const char* a) { return a == flag; });
    }

    // The whole file, or nothing when it cannot be read.
    std::vector<char> read_file(const char* path)
    {
        std::ifstream in(path, std::ios::binary);
        return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    }

    // Prints the world model summary of one save. Returns false when loading fails or issues were found.
    bool world_report(const rct3::save::SaveFile* file, const char* path, const char* png_path)
    {
        using namespace rct3::save;
        using namespace rct3::save::model;
        const ObjectIndex index(file);
        const auto world = load_world(file, &index);
        if (!world)
        {
            out.info("world {}: load failed: {}", path, to_string(world.error()));
            return false;
        }
        const WorldModel& w = *world;
        const TerrainGrid& g = w.terrain;
        out.info("world {}", path);

        // 1. Terrain: size, heights, who owns the land, and the flag bytes.
        if (g.empty())
        {
            out.info("  terrain      none");
        }
        else
        {
            f32 lo = g.cells[0].corners[0], hi = lo;
            std::array<usize, 6> own { };
            std::set<i32> surfaces, cliffs;
            usize flat = 0;
            std::map<i32, usize> flag_values;
            for (const auto& c : g.cells)
            {
                lo = std::min(lo, c.min_height());
                hi = std::max(hi, c.max_height());
                ++own[static_cast<usize>(c.ownership())];
                surfaces.insert(c.surface);
                cliffs.insert(c.cliff_style);
                if (c.min_height() == c.max_height())
                    ++flat;
                ++flag_values[c.flags];
            }
            out.info("  terrain      {:d}x{:d} cells, {} layout, trailing {:d}, tile {:g} x {:g}, origin ({:g}, {:g})", g.width, g.height, g.layout == TerrainCellLayout::Cell24 ? "24-byte" : "20-byte", g.trailing_bytes, static_cast<f64>(g.tile_size_x), static_cast<f64>(g.tile_size_z), static_cast<f64>(g.origin_x), static_cast<f64>(g.origin_z));
            out.info("  heights      {:g} .. {:g}, flat tiles {:d}, surfaces {:d} distinct, cliff styles {:d} distinct", static_cast<f64>(lo), static_cast<f64>(hi), flat, surfaces.size(), cliffs.size());
            std::string owned = "  ownership   ";
            for (usize i = 0; i < own.size(); ++i)
            {
                owned += std::format(" {}={}", to_string(static_cast<Ownership>(i)), own[i]);
            }
            out.info("{}", owned);
            std::string flags = "  flag bytes  ";
            for (const auto& [v, n] : flag_values)
                flags += std::format(" {:02x}:{}", static_cast<u32>(v), n);
            out.info("{}", flags);
        }

        // 2. Water: lakes, then pools against the ground under them.
        {
            std::string water = std::format("  water        {} bodies, {} triangles, map {}x{}", w.water.bodies.size(), w.water.triangle_count(), w.water.width, w.water.height);
            for (usize i = 0; i < w.water.bodies.size() && i < 4; ++i)
                water += std::format(" [level {:g}, {} tris]", static_cast<f64>(w.water.bodies[i].level), w.water.bodies[i].tris.size());
            out.info("{}", water);
            if (!w.pool_water.empty())
            {
                // How the pools' surfaces stand against the ground under them, highest corner.
                std::map<i32, usize> above;
                for (const PoolWater& p : w.pool_water)
                    if (w.terrain.contains(p.col, p.row))
                        ++above[p.surface - static_cast<i32>(std::ceil(w.terrain.at(p.col, p.row).max_height()))];
                std::string pools = std::format("  pools        {} squares of water; surface minus ground:", w.pool_water.size());
                for (const auto& [d, n] : above)
                    pools += std::format(" {} x{}", d, n);
                out.info("{}", pools);
                for (const auto& f : w.waterfalls)
                    out.info("  waterfall    lip ({:g}, {:g}, {:g}) to ({:g}, {:g}, {:g}), lakes {:g} over {:g}", f.lip_left.x, f.lip_left.y, f.lip_left.z, f.lip_right.x, f.lip_right.y, f.lip_right.z, f.top.y, f.bottom.y);
            }
        }

        // 3. Paths and queues.
        {
            std::array<usize, 4> kinds { };
            usize with_underground = 0;
            std::map<std::pair<i32, i32>, usize> per_tile;
            for (const auto& p : w.paths)
            {
                ++kinds[static_cast<usize>(p.kind)];
                ++per_tile[{ p.col, p.row }];
                if (p.elevation && p.elevation->underground)
                    ++with_underground;
            }
            usize stacked = 0;
            for (const auto& [_, n] : per_tile)
                stacked += n > 1;
            out.info(
                "  paths        {:d} tiles (ground {:d}, flying {:d}, queue {:d}, unknown {:d}), {:d} distinct positions, "
                "{:d} positions with several, {:d} queue lines, {:d} underground",
                w.paths.size(), kinds[0], kinds[1], kinds[2], kinds[3], per_tile.size(), stacked, w.queue_lines.size(), with_underground);
        }

        // 4. Placed scenery.
        {
            usize free_standing = 0, hidden = 0, unset = 0, adjust = 0, named = 0;
            std::set<std::string> symbols;
            for (const auto& o : w.objects)
            {
                free_standing += o.free_standing();
                hidden += o.hidden;
                unset += !o.base_height;
                adjust += o.height_adjust.has_value();
                named += !o.symbol.empty();
                symbols.insert(o.symbol);
            }
            out.info(
                "  scenery      {:d} placed (free-standing {:d}, hidden {:d}, height unset {:d}, with adjust {:d}, "
                "symbol resolved {:d}, {:d} distinct symbols), skirt trees {:d}, blocking blob {:d} bytes",
                w.objects.size(), free_standing, hidden, unset, adjust, named, symbols.size(), w.skirt_trees.size(), w.blocking_scenery.size());
        }

        // 5. Orientation check: paths and scenery sit on bought land, so the (col,row) reading should hit owned
        //    tiles far more often than the transposed (row,col) reading.
        if (!g.empty())
        {
            usize direct = 0, swapped = 0, total = 0;
            i32 max_col = -1, max_row = -1;
            const auto owned = [&](i32 c, i32 r) { return g.contains(c, r) && g.at(c, r).ownership() == Ownership::Owned; };
            for (const auto& p : w.paths)
            {
                ++total;
                direct += owned(p.col, p.row);
                swapped += owned(p.row, p.col);
                max_col = std::max<i32>(max_col, p.col);
                max_row = std::max<i32>(max_row, p.row);
            }
            for (const auto& o : w.objects)
            {
                ++total;
                direct += owned(o.col, o.row);
                swapped += owned(o.row, o.col);
                max_col = std::max(max_col, o.col);
                max_row = std::max(max_row, o.row);
            }
            out.info("  orientation  paths+scenery on owned tiles: (col,row) {:d}, (row,col) {:d} of {:d}; max col {:d}, max row {:d}", direct, swapped, total, max_col, max_row);
        }

        // 6. Weather, sky, time of day and camera.
        if (w.weather)
        {
            const Weather& k = *w.weather;
            out.info("  weather      {} (raw {:d}), forecast {}, climate {:d}, {:g} degC, wind {:g}", to_string(k.type), k.raw_type, to_string(k.forecast), k.climate, static_cast<f64>(k.temperature.value), static_cast<f64>(k.wind_speed));
        }
        if (w.sky_background)
            out.info("  sky          background {:d}", *w.sky_background);
        if (w.time)
            out.info("  time         day fraction {:g}, time {:g}", static_cast<f64>(w.time->day_fraction), static_cast<f64>(w.time->time.value));
        if (w.camera)
            out.info("  camera       pos ({:g}, {:g}, {:g}) orientation ({:g}, {:g}, {:g})", static_cast<f64>(w.camera->position.x), static_cast<f64>(w.camera->position.y), static_cast<f64>(w.camera->position.z), static_cast<f64>(w.camera->orientation.x), static_cast<f64>(w.camera->orientation.y), static_cast<f64>(w.camera->orientation.z));

        // 7. Issues the loader found.
        const bool ok = w.issues.empty();
        for (const auto& i : w.issues)
            out.info("  ISSUE        {} x{:d} (first object {:d})", to_string(i.kind), i.count, static_cast<u64>(i.first_object));

        // 8. The height map as a grey picture, three pixels a tile, row 0 at the top.
        if (png_path && !g.empty())
        {
            f32 lo = g.cells[0].corners[0], hi = lo;
            for (const auto& c : g.cells)
            {
                lo = std::min(lo, c.min_height());
                hi = std::max(hi, c.max_height());
            }
            const f32 span = hi > lo ? hi - lo : 1.0f;
            constexpr i32 kScale = 3;
            rct3::ovl::texture::RgbaImage picture {
                .width = static_cast<u32>(g.width * kScale),
                .height = static_cast<u32>(g.height * kScale),
                .pixels = std::vector<u8>(static_cast<usize>(g.width * kScale) * static_cast<usize>(g.height * kScale) * 4, 255),
            };
            for (u32 y = 0; y < picture.height; ++y)
            {
                for (u32 x = 0; x < picture.width; ++x)
                {
                    const f32 v = (g.at(static_cast<i32>(x) / kScale, static_cast<i32>(y) / kScale).corners[0] - lo) / span;
                    const auto grey = static_cast<u8>(std::clamp(v, 0.0f, 1.0f) * 255.0f);
                    u8* pixel = &picture.pixels[(static_cast<usize>(y) * picture.width + x) * 4];
                    pixel[0] = pixel[1] = pixel[2] = grey;
                }
            }
            const auto path = std::filesystem::path(png_path);
            if (rct3::image::save_png(&path, &picture))
                out.info("  png          wrote {} (row 0 at the top)", png_path);
            else
                out.info("  png          cannot write {}", png_path);
        }
        return ok;
    }

} // namespace

int main(int argc, char** argv)
{
    const rct3::logging::Config config { .memory_capacity = 0, .plain = true };
    rct3::logging::configure(&config);
    // `save-dump --effect FILE...`: each particle effect read as the game shows it, or why it could not be.
    if (has_flag(argc, argv, "--effect"))
    {
        i32 bad = 0;
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> chars = read_file(argv[i]);
            const auto effect = rct3::particles::read_effect(std::as_bytes(std::span(chars)));
            if (!effect)
            {
                out.info("{}: {}", argv[i], rct3::particles::to_string(effect.error()));
                ++bad;
                continue;
            }
            std::string skins;
            for (const auto& p : effect->particles)
                skins += std::format(" {}", p.skin.empty() ? "-" : p.skin);
            // Ten seconds of it running round, for the most particles it keeps alive at once.
            rct3::particles::EffectRun run(&*effect, rct3::random::stream(rct3::random::Seed { 1 }, rct3::random::RandomStream::Particles), true, 1u << 20);
            usize peak = 0;
            for (i32 frame = 0; frame < 600; ++frame)
            {
                run.advance(1 / 60.0f);
                peak = std::max(peak, run.particles().count());
            }
            out.info("{}: life {:.2f}, {:d} roots, {:d} emitters, {:d} particles, peak {:d} live:{}", argv[i], static_cast<f64>(effect->lifetime), effect->roots.size(), effect->emitters.size(), effect->particles.size(), peak, skins);
        }
        return bad == 0 ? 0 : 1;
    }

    // `save-dump --round-trip FILE...`: each file read and written back, by its extension.
    if (has_flag(argc, argv, "--round-trip"))
    {
        i32 bad = 0;
        const auto report = [&](const std::string& path, std::string_view what, bool same) {
            out.info("{}: {} {}", path, what, same ? "same" : "DIFFERENT");
            bad += same ? 0 : 1;
        };
        // An effect is the same once written when writing what was read back gives the same bytes again.
        const auto settles = [&]<class Read, class Write>(const std::string& path, std::span<const std::byte> bytes, Read read, Write write) {
            const auto first = read(bytes);
            if (!first)
            {
                out.info("{}: not read", path);
                ++bad;
                return;
            }
            const auto once = first ? write(&*first) : std::nullopt;
            const auto again = once ? read(std::span(*once)) : decltype(first) { };
            const auto twice = again ? write(&*again) : std::nullopt;
            report(path, "written and read again", once && twice && *once == *twice);
        };
        const auto bytes_of = [](auto e) { return e ? std::optional(std::move(*e)) : std::nullopt; };
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> chars = read_file(argv[i]);
            const auto bytes = std::as_bytes(std::span(chars));
            const std::string path = argv[i];
            const std::string extension = path.substr(std::min(path.rfind('.'), path.size()));
            if (extension == ".txt")
            {
                const auto group = rct3::park::person::read_group(bytes);
                report(path, std::format("guest group of {:d}, byte for byte", group ? group->members.size() : 0), group && std::ranges::equal(rct3::park::person::write_group(&*group), bytes));
            }
            else if (extension == ".fcr")
            {
                const auto flight = rct3::park::read_flight(bytes);
                const auto written = flight ? bytes_of(rct3::park::write_flight(&*flight)) : std::nullopt;
                report(path, "flight file, byte for byte", written && std::ranges::equal(*written, bytes));
            }
            else if (extension == ".wjt")
                settles(path, bytes, [&](std::span<const std::byte> b) { return bytes_of(rct3::particles::read_water_jet(b)); }, [&](const rct3::particles::JetPattern* j) { return bytes_of(rct3::particles::write_water_jet(j)); });
            else if (extension == ".las")
                settles(path, bytes, [&](std::span<const std::byte> b) { return bytes_of(rct3::particles::read_laser(b)); }, [&](const rct3::particles::Laser* l) { return bytes_of(rct3::particles::write_laser(l)); });
            else if (extension == ".lwr")
                settles(path, bytes, [&](std::span<const std::byte> b) { return bytes_of(rct3::particles::read_laser_drawing(b)); }, [&](const rct3::particles::LaserDrawing* d) { return bytes_of(rct3::particles::write_laser_drawing(d)); });
            else if (extension == ".frw")
                settles(path, bytes, [&](std::span<const std::byte> b) { return bytes_of(rct3::particles::read_effect(b)); }, [&](const rct3::particles::Effect* e) { return bytes_of(rct3::particles::write_effect(e)); });
            else
            {
                const auto file = rct3::save::read_save(bytes, { .verify_checksum = false });
                if (!file)
                {
                    out.info("{}: read error {}", path, rct3::save::to_string(file.error()));
                    ++bad;
                    continue;
                }
                for (const rct3::park::CameraFlight& flight : rct3::park::flights_in(&*file))
                {
                    const auto written = bytes_of(rct3::park::write_flight(&flight));
                    auto back = written ? bytes_of(rct3::park::read_flight(*written)) : std::nullopt;
                    if (back)
                    {
                        back->id = flight.id;
                        back->flags = flight.flags.has_value() ? back->flags : std::nullopt;
                    }
                    report(path, std::format("flight \"{}\" of {:d} points, speed {:.3f}, through a flight file", flight.name, flight.points.size(), flight.speed), back && *back == flight);
                }
            }
        }
        return bad == 0 ? 0 : 1;
    }

    // `save-dump --show-effect FILE...`: each laser, water jet or laser drawing file, by its extension.
    if (has_flag(argc, argv, "--show-effect"))
    {
        const auto points = [](const rct3::particles::Curve& c) {
            std::string text;
            for (usize i = 0; i < c.times.size(); ++i)
                text += std::format(" {:.2f}:{:.3f}", c.times[i], c.values[i]);
            return text;
        };
        i32 bad = 0;
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> chars = read_file(argv[i]);
            const auto bytes = std::as_bytes(std::span(chars));
            const std::string path = argv[i];
            const std::string extension = path.substr(std::min(path.rfind('.'), path.size()));
            if (extension == ".wjt")
            {
                const auto jet = rct3::particles::read_water_jet(bytes);
                if (!jet)
                {
                    out.info("{}: {}", path, rct3::particles::to_string(jet.error()));
                    ++bad;
                    continue;
                }
                out.info("{}: water jet \"{}\", {:.2f} s", path, jet->name, jet->seconds);
                out.info("  pressure{}", points(jet->pressure));
                out.info("  elevation{}", points(jet->elevation));
                out.info("  widening{}", points(jet->widening));
                out.info("  opacity{}", points(jet->colour[3]));
            }
            else if (extension == ".lwr")
            {
                const auto drawing = rct3::particles::read_laser_drawing(bytes);
                if (!drawing)
                {
                    out.info("{}: {}", path, rct3::particles::to_string(drawing.error()));
                    ++bad;
                    continue;
                }
                const auto lit = std::ranges::count(drawing->points, true, &rct3::particles::LaserPoint::lit);
                out.info("{}: laser drawing, {:.2f} s, {:d} points, {:d} lit", path, drawing->seconds, drawing->points.size(), lit);
            }
            else
            {
                const auto laser = rct3::particles::read_laser(bytes);
                if (!laser)
                {
                    out.info("{}: {}", path, rct3::particles::to_string(laser.error()));
                    ++bad;
                    continue;
                }
                usize drawn = 0;
                for (const auto& d : laser->drawings)
                    drawn += d.points.size();
                out.info("{}: laser \"{}\", {:.2f} s, look {:d}, {:d} beams, power {:.1f}, trail {:.3f} s, drawing scale {:.1f}, {:d} drawings of {:d} points", path, laser->name, laser->seconds, static_cast<i32>(laser->look), laser->beams, laser->power, laser->trail_seconds, laser->drawing_scale, laser->drawings.size(), drawn);
                out.info("  red{}", points(laser->colour[0]));
                out.info("  opacity{}", points(laser->colour[3]));
                out.info("  elevation{}", points(laser->elevation));
                out.info("  spin{}", points(laser->spin));
                out.info("  width{}", points(laser->width));
            }
        }
        return bad == 0 ? 0 : 1;
    }

    // `save-dump --display FILE...`: each firework display, its launchers and when its shots go off.
    if (has_flag(argc, argv, "--display"))
    {
        i32 bad = 0;
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> chars = read_file(argv[i]);
            const auto display = rct3::particles::read_display(std::as_bytes(std::span(chars)));
            if (!display)
            {
                out.info("{}: {}", argv[i], rct3::particles::to_string(display.error()));
                ++bad;
                continue;
            }
            std::map<std::string, i32> effects;
            i32 lanes = 0, tubes = 0;
            for (const auto& shot : display->shots)
            {
                ++effects[shot.effect];
                lanes = std::max(lanes, shot.lane + 1);
                tubes = std::max(tubes, shot.tube + 1);
            }
            out.info("{}: \"{}\" to {}, months {:04x}, at {:02d}:{:02d}, {:d} launchers, {:d} shots over {:.1f} s, {:d} lanes, {:d} tubes", argv[i], display->name, display->music_file, display->months, display->start_minutes / 60, display->start_minutes % 60, display->launchers.size(), display->shots.size(), display->shots.empty() ? 0.0 : static_cast<f64>(display->shots.back().seconds), lanes, tubes);
            for (const auto& l : display->launchers)
                out.info("  launcher {} at {:d},{:d} corner {:d} turned {:d}", l.item, l.col, l.row, l.corner, l.direction);
            for (const auto& [name, count] : effects)
                out.info("  {:4d} {}", count, name);
        }
        return bad == 0 ? 0 : 1;
    }

    // `save-dump --park [--root INSTALL_DIR] FILE...`: the decoded park summary and checks.
    if (has_flag(argc, argv, "--park"))
    {
        const char* root = nullptr;
        i32 bad = 0;
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strcmp(argv[i], "--root") == 0 && i + 1 < argc)
                root = argv[i + 1];
        }
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strcmp(argv[i], "--park") == 0)
                continue;
            if (std::strcmp(argv[i], "--root") == 0)
            {
                ++i;
                continue;
            }
            const std::vector<char> raw = read_file(argv[i]);
            const auto bytes = std::as_bytes(std::span(raw));
            const auto file = rct3::save::read_save(bytes, { .verify_checksum = false });
            if (!file)
            {
                out.info("{}: read error {}", argv[i], rct3::save::to_string(file.error()));
                ++bad;
                continue;
            }
            const rct3::save::ObjectIndex index(&*file);
            const auto model = rct3::save::model::load_park(&*file, &index);
            if (!model)
            {
                out.info("{}: park load error {}", argv[i], rct3::save::to_string(model.error()));
                ++bad;
                continue;
            }
            const auto& m = *model;
            const auto date = m.clock.date();
            out.info("{}", argv[i]);
            out.info("  park       rating {:g} guests {:g} flags {:x} open {:d}..{:d}", static_cast<f64>(m.park.rating().value_or(-1.0f)), static_cast<f64>(m.park.guests_in_park.latest().value_or(-1.0f)), m.park.flags.raw, m.park.opening_minutes, m.park.closing_minutes);
            out.info("  clock      time {:g} year {:d} month {:d} week {:d}", static_cast<f64>(m.clock.time), static_cast<i64>(date.year), date.month, date.week);
            out.info("  finance    cash {:d} loan {:d}/{:d} ledger periods {:d} sum0 {:d}", m.finance.cash, m.finance.loan, m.finance.max_loan, m.finance.ledger.size(), static_cast<i64>(m.finance.ledger.empty() ? 0 : m.finance.ledger.front().raw_sum()));
            if (const auto rides = rct3::save::model::load_rides(&*file, &index))
                out.info("  value      saved {:.0f} ours {:d}", static_cast<f64>(m.finance.park_value.latest().value_or(-1.0f)), rct3::simulation::park::park_value(static_cast<i32>(m.park.guests_in_park.latest().value_or(0.0f)), &*rides).value);
            out.info(
                "  scenario   objectives {:d} conditions {:d} challenges {:d} categories {:d} messages {:d}/{:d}"
                " particles {:d}",
                m.objectives.objectives.size(), m.objectives.conditions.size(), m.objectives.challenges.size(), m.research.categories.size(), m.messages.ordered.size(), m.messages.ring_size, m.particle_objects);
            out.info("  content    requirements {:d} without overlay {:d} invented {:d}", m.content.entries.size(), m.content.entries_without_overlay, m.content.invented_count());
            if (root)
            {
                const std::filesystem::path install_root = root;
                const auto rep = rct3::save::model::check_content(&m.content, &install_root);
                out.info(
                    "  install    resolved {:d} (exact {:d}, other case {:d}, with unique {:d}) missing {:d}"
                    " ({:d} distinct stems)",
                    rep.resolved, rep.exact_case, rep.resolved - rep.exact_case, rep.with_unique, rep.missing, rep.missing_stems.size());
            }
            for (const auto& v : rct3::save::model::validate(&m))
            {
                out.info("  VIOLATION  {}", v);
                ++bad;
            }
        }
        return bad ? 1 : 0;
    }

    // `save-dump --path-uses FILE...`: how guests use benches and bins in each save, to tune the simulation against:
    // guests sitting and why, bench seats taken, how full bins are and the litter lying about.
    if (has_flag(argc, argv, "--path-uses"))
    {
        using namespace rct3::save;
        using namespace rct3::save::model;
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> raw = read_file(argv[i]);
            const auto file = read_save(std::as_bytes(std::span(raw)), { .verify_checksum = false });
            if (!file)
                continue;
            const ObjectIndex index(&*file);
            const auto people = load_people(&*file, &index);
            const auto world = load_world(&*file, &index);
            if (!people || !world)
                continue;
            std::map<u64, const ItemHolder*> holders;
            for (const ItemHolder& h : people->holders)
                holders[h.id] = &h;
            const auto eating = [&](const Guest& g) {
                const auto h = holders.find(g.person.holder.id);
                return h != holders.end() && h->second->consuming_slot.value_or(-1) >= 0;
            };
            // Who sits, by what they are doing, against the guests walking about.
            struct Tally
            {
                usize n = 0, tired = 0, queasy = 0, eating = 0;
                f64 energy = 0;
                std::map<i32, usize> subs { };
                std::array<usize, 10> energies { }; // By tenths of energy
            };
            Tally sitting, walking;
            for (const Guest& g : people->guests)
            {
                if (!g.in_park)
                    continue;
                Tally* t = &walking;
                if (std::to_underlying(g.person.state) == std::to_underlying(GuestState::HeadingForBench))
                    t = &sitting;
                ++t->n;
                ++t->subs[t == &sitting ? g.person.sub_state : static_cast<i32>(std::to_underlying(g.person.state))];
                t->energy += g.mood_now.energy;
                ++t->energies[std::clamp(static_cast<usize>(g.mood_now.energy * 10), usize { 0 }, usize { 9 })];
                t->tired += g.mood_now.energy < 0.45f ? 1 : 0;
                t->queasy += g.mood_now.nausea >= 0.5f ? 1 : 0;
                t->eating += eating(g) ? 1 : 0;
            }
            usize full_bins = 0, half_bins = 0;
            f64 fill = 0;
            std::map<i32, usize> pieces; // Bins by what they hold, in pieces of rubbish
            for (const BinState& b : world->bins)
            {
                ++pieces[static_cast<i32>(std::lround(b.contents / 0.01f))];
                const f64 share = b.capacity > 0 ? static_cast<f64>(b.contents / b.capacity) : 0.0;
                fill += share;
                half_bins += share >= 0.5 ? 1 : 0;
                full_bins += share >= 0.999 ? 1 : 0;
            }
            const usize lying = static_cast<usize>(std::ranges::count_if(people->litter, [](const Litter& l) { return l.state == LitterState::OnGround && l.type < kFirstDungType; }));
            const auto share = [](usize a, usize b) { return b > 0 ? 100.0 * static_cast<f64>(a) / static_cast<f64>(b) : 0.0; };
            std::string subs;
            for (const auto& [s, n] : sitting.subs)
                subs += std::format(" {}:{}", s, n);
            subs += " | others' states";
            for (const auto& [s, n] : walking.subs)
                subs += std::format(" {}:{}", s, n);
            out.info("{:<44} guests {:5d} benches {:4d} sitting {:4d} ({:.2f}% of the others) subs{}", std::filesystem::path(argv[i]).filename().string(), people->guests.size(), world->benches.size(), sitting.n, share(sitting.n, walking.n), subs);
            for (const auto& [name, t] : { std::pair { "sitting", &sitting }, std::pair { "others", &walking } })
                out.info("  {:<8} energy {:.2f} {} tired {:4.1f}% queasy {:4.1f}% eating {:4.1f}%", name, t->n > 0 ? t->energy / static_cast<f64>(t->n) : 0.0, t->energies, share(t->tired, t->n), share(t->queasy, t->n), share(t->eating, t->n));
            std::string held;
            for (const auto& [n, bins] : pieces)
                held += std::format(" {}:{}", n, bins);
            out.info("  bins by pieces held{}", held);
            out.info("  bins {:4d} mean fill {:4.1f}% half full {:4.1f}% full {:4.1f}%; litter lying {:d}", world->bins.size(), world->bins.empty() ? 0.0 : 100.0 * fill / static_cast<f64>(world->bins.size()), share(half_bins, world->bins.size()), share(full_bins, world->bins.size()), lying);
        }
        return 0;
    }

    // `save-dump --rating FILE...`: our park rating model's score for each save, beside the rating it holds.
    if (has_flag(argc, argv, "--rating"))
    {
        using namespace rct3::save;
        using namespace rct3::save::model;
        f64 error_sum = 0;
        usize compared = 0;
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> raw = read_file(argv[i]);
            const auto file = read_save(std::as_bytes(std::span(raw)), { .verify_checksum = false });
            if (!file)
                continue;
            const ObjectIndex index(&*file);
            const auto park = load_park(&*file, &index);
            const auto people = load_people(&*file, &index);
            const auto ride_model = load_rides(&*file, &index);
            if (!park || !people || !ride_model || !park->park.rating())
                continue;
            auto input = rct3::simulation::park::rating_input(&*people, &*ride_model, &park->awards, park->clock.time);
            input.guests = static_cast<i32>(park->park.guests_in_park.latest().value_or(0.0f));
            input.harder = park->park.flags.has(ParkFlag::HarderRating);
            const auto p = rct3::simulation::park::rate_park(&input);
            const f32 saved = *park->park.rating();
            error_sum += std::abs(static_cast<f64>(p.total) - static_cast<f64>(saved));
            ++compared;
            out.info("{:<44} saved {:4.0f} ours {:4d}  happy {:3d} rides {:3d} up {:3d} guests {:3d} litter {:4d} lost {:4d} awards {:4d} harder {:4d}  ({:d} guests, {:d} rides)", std::filesystem::path(argv[i]).filename().string(), static_cast<f64>(saved), p.total, p.happiness, p.rides, p.reliability, p.guests, p.litter, p.lost_guests, p.awards, p.harder, input.guests, input.rides.size());
        }
        if (compared > 0)
            out.info("mean difference {:.0f} over {:d} saves", error_sum / static_cast<f64>(compared), compared);
        return 0;
    }
    // `save-dump --fences FILE...`: each ride's kind and the fence it has.
    if (has_flag(argc, argv, "--fences"))
    {
        using namespace rct3::save;
        using namespace rct3::save::model;
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> raw = read_file(argv[i]);
            const auto file = read_save(std::as_bytes(std::span(raw)), { .verify_checksum = false });
            if (!file)
                continue;
            const ObjectIndex index(&*file);
            const auto model = load_rides(&*file, &index);
            if (!model)
                continue;
            for (const Ride& ride : model->rides)
                out.info("fence {} | {} | {} | {} | {}", argv[i], ride.base.symbol, ride.base.overlay_path, ride.fence_symbol, ride.fence_overlay);
        }
        return 0;
    }

    // `save-dump --music FILE...`: the tune each ride and loudspeaker plays, as the save names its file.
    if (has_flag(argc, argv, "--music"))
    {
        using namespace rct3::save;
        using namespace rct3::save::model;
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> raw = read_file(argv[i]);
            const auto file = read_save(std::as_bytes(std::span(raw)), { .verify_checksum = false });
            if (!file)
                continue;
            const ObjectIndex index(&*file);
            if (const auto model = load_rides(&*file, &index))
                for (const Ride& ride : model->rides)
                    if (!ride.music.empty())
                        out.info("music {} | ride {} | {}", argv[i], ride.base.name, ride.music);
            if (const auto world = load_world(&*file, &index))
                for (const ItemSetupState& setup : world->item_setups)
                    if (!setup.music.empty())
                        out.info("music {} | speaker {} | {}", argv[i], setup.name, setup.music);
        }
        return 0;
    }

    // `save-dump --trains FILE...`: every saved train and car, grouped by the state number it holds, with what
    // the save shows about them in that state, to tell what each number means.
    if (has_flag(argc, argv, "--trains"))
    {
        using namespace rct3::save;
        using namespace rct3::save::model;
        struct Seen
        {
            usize count = 0, still = 0, platform = 0, riders = 0, files = 0;
            f64 speed = 0, time = 0, accel = 0;
            std::map<std::string, usize> pieces;
            std::map<i32, usize> others; ///< Car states for trains, train states for cars
            std::string last_file;
        };
        // One train or car seen in a save.
        struct Sighting
        {
            std::string_view file { };
            f32 speed { };
            f32 time { };
            f32 accel { };
            bool on_platform { };
            i32 riders { };
            std::string piece { };
            i32 other_state { }; ///< The front car's state for a train (-1 without cars), the train's for a car
        };
        std::map<i32, Seen> trains, cars;
        // The piece's shape without the ride's prefix, e.g. "Station" from "WoodenCoaster_Station".
        const auto shape = [](const std::string& symbol) {
            const auto at = symbol.find('_');
            std::string s = at == std::string::npos ? symbol : symbol.substr(at + 1);
            if (const auto colon = s.find(':'); colon != std::string::npos)
                s.resize(colon);
            return s;
        };
        const auto note = [](Seen& seen, const Sighting& sighting) {
            ++seen.count;
            seen.still += std::abs(sighting.speed) < 0.01f;
            seen.platform += sighting.on_platform;
            seen.riders += sighting.riders > 0;
            seen.speed += std::abs(sighting.speed);
            seen.time += sighting.time;
            seen.accel += sighting.accel;
            ++seen.pieces[sighting.piece];
            ++seen.others[sighting.other_state];
            if (seen.last_file != sighting.file)
            {
                ++seen.files;
                seen.last_file = sighting.file;
            }
        };

        // 1. Note each train and car under the state number it holds.
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> raw = read_file(argv[i]);
            const auto file = read_save(std::as_bytes(std::span(raw)), { .verify_checksum = false });
            if (!file)
                continue;
            const ObjectIndex index(&*file);
            const auto model = load_rides(&*file, &index);
            if (!model)
                continue;
            for (const Ride& ride : model->rides)
            {
                std::map<ObjectId, const TrackPiece*> pieces;
                if (ride.track)
                    for (const TrackPiece& p : ride.track->pieces)
                        pieces[p.id] = &p;
                const auto piece = [&](ObjectId id) -> const TrackPiece* {
                    const auto it = pieces.find(id);
                    return it == pieces.end() ? nullptr : it->second;
                };
                for (const Train& t : ride.trains)
                {
                    i32 riders = 0;
                    for (const Car& c : t.cars)
                        riders += c.passengers;
                    const TrackPiece* front = piece(t.front_piece);
                    note(
                        trains[static_cast<i32>(t.state)],
                        {
                            .file = argv[i],
                            .speed = t.speed.value,
                            .time = t.state_time.value,
                            .accel = t.acceleration,
                            .on_platform = front != nullptr && front->platform.has_value(),
                            .riders = riders,
                            .piece = front ? shape(front->symbol) : "-",
                            .other_state = t.cars.empty() ? -1 : static_cast<i32>(t.cars.front().state),
                        });
                    for (const Car& c : t.cars)
                    {
                        const TrackPiece* at = piece(c.front_piece);
                        note(
                            cars[static_cast<i32>(c.state)],
                            {
                                .file = argv[i],
                                .speed = c.speed.value,
                                .time = t.state_time.value,
                                .accel = t.acceleration,
                                .on_platform = at != nullptr && at->platform.has_value(),
                                .riders = c.passengers,
                                .piece = at ? shape(at->symbol) : "-",
                                .other_state = static_cast<i32>(t.state),
                            });
                    }
                }
            }
        }

        // 2. Each state: how often it was seen, how the trains or cars in it move, and where they stand.
        const auto print = [](const char* what, const char* other, const std::map<i32, Seen>& seen) {
            out.info("{} states", what);
            for (const auto& [state, s] : seen)
            {
                const auto n = static_cast<f64>(s.count);
                out.info("  {:3d}  {:5d} in {:3d} files  still {:3.0f}%  platform {:3.0f}%  riders {:3.0f}%  speed {:5.1f}  accel {:6.2f}  time {:6.1f}", state, s.count, s.files, 100 * static_cast<f64>(s.still) / n, 100 * static_cast<f64>(s.platform) / n, 100 * static_cast<f64>(s.riders) / n, s.speed / n, s.accel / n, s.time / n);
                std::vector<std::pair<usize, std::string>> top;
                for (const auto& [name, k] : s.pieces)
                    top.emplace_back(k, name);
                std::ranges::sort(top, std::greater { });
                std::string pieces = "       pieces";
                for (usize k = 0; k < top.size() && k < 4; ++k)
                    pieces += std::format(" {} {:.0f}%", top[k].second, 100 * static_cast<f64>(top[k].first) / n);
                out.info("{}", pieces);
                std::string others = std::format("       {}", other);
                for (const auto& [o, k] : s.others)
                    others += std::format(" {}:{}", o, k);
                out.info("{}", others);
            }
        };
        print("train", "front car states", trains);
        print("car", "train states", cars);
        return 0;
    }

    // `save-dump --paths FILE...`: the raised paths and queues of the saves, grouped by kind and stored slope,
    // with the pieces that draw them and how their heights stand against each other and the ground.
    if (has_flag(argc, argv, "--paths"))
    {
        using namespace rct3::save;
        using namespace rct3::save::model;
        struct Seen
        {
            usize count = 0, underground = 0, no_base = 0;
            std::map<std::string, usize> pieces;
            std::map<i32, usize> quantised_minus_4base, base_minus_ground, piece_minus_base, direction;
        };
        std::map<std::pair<std::string, i32>, Seen> seen;
        // PATHS_ALL also prints every queue line, entrance, tile and queue; PATHS_RAW the first few pieces of each group.
        const bool print_all = std::getenv("PATHS_ALL") != nullptr;
        const bool print_raw = std::getenv("PATHS_RAW") != nullptr;

        // 1. Group the raised paths of each save by kind and slope.
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> raw = read_file(argv[i]);
            const auto file = read_save(std::as_bytes(std::span(raw)), { .verify_checksum = false });
            if (!file)
                continue;
            const ObjectIndex index(&*file);
            const auto world = load_world(&*file, &index);
            if (!world)
                continue;
            std::map<u64, const PlacedObject*> objects;
            for (const PlacedObject& o : world->objects)
                objects[o.id] = &o;
            if (print_all)
            {
                for (const QueueLine& q : world->queue_lines)
                    out.info("line {} {:d} {:d} {:d} {:d} {:d}", argv[i], static_cast<u64>(q.id), static_cast<u64>(q.head_ref), q.length, static_cast<u64>(q.ride_ref), q.station_index);
                if (const auto rides = load_rides(&*file, &index))
                {
                    for (const Ride& ride : rides->rides)
                    {
                        for (const Station& st : ride.stations)
                        {
                            if (st.entrance_spot)
                                out.info("entrance {} {:d} {:d} {:d} {:d} {:d}", argv[i], st.entrance_spot->col, st.entrance_spot->row, st.entrance_spot->height, st.entrance_spot->direction, static_cast<u64>(st.queue_line));
                        }
                    }
                }
            }
            for (const PathTile& p : world->paths)
            {
                if (print_all && world->terrain.contains(p.col, p.row))
                {
                    const auto& c = world->terrain.at(p.col, p.row).corners;
                    const auto o = p.elevation ? objects.find(p.elevation->scenery_ref) : objects.end();
                    out.info("tile {} {}{} {:d} {:d} {:d} {:d} {:d} {:.2f} {:.2f} {:.2f} {:.2f} {} {:d}", argv[i], to_string(p.kind), p.elevation && p.elevation->underground ? "-under" : "", p.elevation ? p.elevation->slope : -1, p.direction, p.col, p.row, p.elevation ? p.elevation->quantised_height : 0, c[0], c[1], c[2], c[3], o != objects.end() ? o->second->symbol : "-", o != objects.end() ? o->second->rotation : -1);
                }
                if (print_all && p.queue)
                {
                    const auto deck = p.elevation ? objects.find(p.elevation->scenery_ref) : objects.end();
                    if (deck != objects.end())
                        out.info("qdeck {}|{:d} {:d} {:d} {:d} {:d} {} {:d} {:d}", argv[i], p.elevation->slope, p.direction, p.queue->start_direction, p.queue->end_direction, p.elevation->quantised_height, deck->second->symbol, deck->second->rotation, deck->second->base_height.value_or(-999));
                }
                if (print_all && p.queue)
                    out.info(
                        "queue {} {:d} {:d} {:d} {:d} {:d} {:d} {:d} {:d} {} {} {} {:d},{:d},{:d} {:d},{:d},{:d}", argv[i], static_cast<u64>(p.id), p.col, p.row, p.elevation ? p.elevation->quantised_height : 0, p.elevation ? p.elevation->slope : -1, p.queue->start_direction, p.queue->end_direction, static_cast<u64>(p.queue->queue_line_ref), p.surface_name, p.queue->fence_symbol, p.queue->fence_overlay, p.surface_colours ? (*p.surface_colours)[0] : -1, p.surface_colours ? (*p.surface_colours)[1] : -1,
                        p.surface_colours ? (*p.surface_colours)[2] : -1, p.queue->fence_colours[0], p.queue->fence_colours[1], p.queue->fence_colours[2]);
                if (!p.elevation)
                    continue;
                Seen& s = seen[{ to_string(p.kind), p.elevation->slope }];
                ++s.count;
                s.underground += p.elevation->underground;
                ++s.direction[p.direction];
                s.no_base += !p.elevation->base_height;
                const i32 quantised = p.elevation->quantised_height;
                const f32 ground = world->terrain.contains(p.col, p.row) ? world->terrain.at(p.col, p.row).min_height() : 0;
                ++s.quantised_minus_4base[quantised % 4];
                ++s.base_minus_ground[quantised - static_cast<i32>(std::floor(ground * 4))];
                if (const auto o = objects.find(p.elevation->scenery_ref); o != objects.end())
                {
                    std::string symbol = o->second->symbol;
                    // Without the style's prefix: "Concrete_Slope" and "Tarmac_Slope" are the same piece.
                    if (const auto at = symbol.find('_'); at != std::string::npos)
                        symbol = symbol.substr(at + 1);
                    ++s.pieces[symbol];
                    if (print_raw && s.count <= 4)
                        out.info(
                            "raw {} slope {:d} dir {:d} tile {:d},{:d} corners {:.2f} {:.2f} {:.2f} {:.2f} quant {:d} | {} @{} base {:d} rot {:d} adjust {:.2f} absolute {:d} offset {:d}", to_string(p.kind), p.elevation->slope, p.direction, p.col, p.row, world->terrain.at(p.col, p.row).corners[0], world->terrain.at(p.col, p.row).corners[1], world->terrain.at(p.col, p.row).corners[2], world->terrain.at(p.col, p.row).corners[3], quantised, o->second->symbol, o->second->overlay,
                            o->second->base_height.value_or(-999), o->second->rotation, o->second->height_adjust.value_or(-9), o->second->force_absolute_height, o->second->height_offset);
                    if (o->second->base_height)
                        ++s.piece_minus_base[*o->second->base_height * 4 - quantised];
                }
            }
        }

        // 2. Each group, with its most common pieces and height differences.
        const auto top = [](const auto& counts, usize n) {
            std::vector<std::pair<usize, std::string>> sorted;
            for (const auto& [k, c] : counts)
                sorted.emplace_back(c, std::format("{}", k));
            std::ranges::sort(sorted, std::greater { });
            std::string listed;
            for (usize i = 0; i < sorted.size() && i < n; ++i)
                listed += std::format(" {} x{}", sorted[i].second, sorted[i].first);
            return listed;
        };
        for (const auto& [key, s] : seen)
        {
            out.info("{} slope {:d}: {:d} (underground {:d}, no base {:d})", key.first, key.second, s.count, s.underground, s.no_base);
            out.info("  pieces            {}", top(s.pieces, 8));
            out.info("  quantised % 4     {}", top(s.quantised_minus_4base, 6));
            out.info("  quantised - 4*grnd{}", top(s.base_minus_ground, 6));
            out.info("  4*piece - quant   {}", top(s.piece_minus_base, 6));
            out.info("  direction         {}", top(s.direction, 5));
        }
        return 0;
    }

    // `save-dump --people FILE...`: the people and animals of each save, with the problems validation finds.
    if (has_flag(argc, argv, "--people"))
    {
        using namespace rct3::save;
        using namespace rct3::save::model;
        PeopleModel total;
        std::map<std::string, usize> issue_counts;
        std::map<std::string, usize> kinds;
        usize files = 0, failed = 0, shown = 0;
        for (i32 i = 1; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--", 2) == 0)
                continue;
            const std::vector<char> raw = read_file(argv[i]);
            const auto file = read_save(std::as_bytes(std::span(raw)), { .verify_checksum = false });
            if (!file)
            {
                out.info("{}: container error {}", argv[i], to_string(file.error()));
                ++failed;
                continue;
            }
            const ObjectIndex index(&*file);
            auto model = load_people(&*file, &index);
            if (!model)
            {
                out.info("{}: people load error {}", argv[i], to_string(model.error()));
                ++failed;
                continue;
            }
            ++files;
            const auto issues = validate(&*model);
            for (const auto& is : issues)
                ++issue_counts[to_string(is.kind)];
            out.info(
                "{:<40} guests {:5d} staff {:3d} animals {:5d} zoo {:3d} groups {:5d} holders {:5d} carried {:4d} shop {:4d}"
                " litter {:5d} issues {:d}",
                std::filesystem::path(argv[i]).filename().string(), model->guests.size(), model->staff.size(), model->animals.size(), model->zoo_animals.size(), model->groups.size(), model->holders.size(), model->carried_items.size(), model->shop_items.size(), model->litter.size(), issues.size());
            for (const auto& s : model->staff)
                ++kinds[to_string(s.kind)];
            for (const auto& a : model->animals)
                ++kinds[to_string(a.kind)];
            // With --animals too: every wild animal on a line, to see where flocks are and what they do.
            if (has_flag(argc, argv, "--animals"))
                for (const auto& a : model->animals)
                    out.info(
                        "  {} {:d} at ({:.1f} {:.1f} {:.1f}) to ({:.1f} {:.1f} {:.1f}) state {:d}/{:d} timer {:.1f} in park {:.1f} motion {:d} palette {:d} leader {} left {:d} right {:d} route {:d} pecked {:d} attacked {:d} fish {:d}", to_string(a.kind), static_cast<u64>(a.id), static_cast<f64>(a.position.x), static_cast<f64>(a.position.y), static_cast<f64>(a.position.z), static_cast<f64>(a.target.x), static_cast<f64>(a.target.y), static_cast<f64>(a.target.z), a.state, a.sub_state,
                        static_cast<f64>(a.state_timer), static_cast<f64>(a.time_in_park), a.anim_type, a.palette, a.leader, static_cast<u64>(a.left.id), static_cast<u64>(a.right.id), static_cast<u64>(a.flight_route.id), a.litter_pecked, a.guests_attacked, a.fish_type);
            if (shown < 2 && !model->guests.empty())
            {
                const auto& g = model->guests.front();
                out.info("  e.g. guest {:d} {} at ({:.1f} {:.1f} {:.1f}) state {:d}/{:d} cash {:d} food {:.2f} happy {:.2f} group {:d}", static_cast<u64>(g.person.id), to_string(g.person.type), static_cast<f64>(g.person.position.x), static_cast<f64>(g.person.position.y), static_cast<f64>(g.person.position.z), static_cast<i32>(g.person.state), g.person.sub_state, g.cash.current, static_cast<f64>(g.needs.food), static_cast<f64>(g.mood_now.happiness), static_cast<u64>(g.group.id));
                ++shown;
            }
            const auto add = [](auto& dst, auto& src) { std::move(src.begin(), src.end(), std::back_inserter(dst)); };
            add(total.guests, model->guests);
            add(total.staff, model->staff);
            add(total.animals, model->animals);
            add(total.zoo_animals, model->zoo_animals);
            add(total.groups, model->groups);
            add(total.holders, model->holders);
            add(total.carried_items, model->carried_items);
            add(total.shop_items, model->shop_items);
            add(total.litter, model->litter);
        }
        out.info(
            "TOTAL files {:d} failed {:d} guests {:d} staff {:d} animals {:d} zoo {:d} groups {:d} holders {:d} carried {:d}"
            " shop {:d} litter {:d}",
            files, failed, total.guests.size(), total.staff.size(), total.animals.size(), total.zoo_animals.size(), total.groups.size(), total.holders.size(), total.carried_items.size(), total.shop_items.size(), total.litter.size());
        for (const auto& [k, n] : kinds)
            out.info("  kind {:<16} {:d}", k, n);
        for (const auto& [k, n] : issue_counts)
            out.info("  issue {:<30} {:d}", k, n);
        return failed ? 1 : 0;
    }

    // Without a sweep flag: the container of one save, and what its flags ask for.
    // 1. Read the arguments.
    bool classes = false;
    bool objects = false;
    bool check = false;
    bool world = false;
    const char* world_png = nullptr;
    const char* value_class = nullptr;
    const char* object_id = nullptr;
    const char* path = nullptr;
    bool rides = false;
    for (i32 i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--classes") == 0)
            classes = true;
        else if (std::strcmp(argv[i], "--objects") == 0)
            objects = true;
        else if (std::strcmp(argv[i], "--check") == 0)
            check = true;
        else if (std::strcmp(argv[i], "--rides") == 0)
            rides = true;
        else if (std::strcmp(argv[i], "--values") == 0 && i + 1 < argc)
            value_class = argv[++i];
        else if (std::strcmp(argv[i], "--object") == 0 && i + 1 < argc)
            object_id = argv[++i];
        else if (std::strcmp(argv[i], "--world") == 0)
            world = true;
        else if (std::strcmp(argv[i], "--world-png") == 0 && i + 1 < argc)
            world_png = argv[++i];
        else
            path = argv[i];
    }
    if (!path)
    {
        out.error("usage: save-dump [--classes] [--objects] [--values CLASS] [--object ID] [--check] [--world] [--world-png FILE] PATH");
        return 2;
    }

    // 2. Read the container.
    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        out.error("cannot open {}", path);
        return 2;
    }
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto bytes = std::as_bytes(std::span(raw));

    const auto file = rct3::save::read_save(bytes, { .verify_checksum = false });
    if (!file)
    {
        out.info("error: {}", rct3::save::to_string(file.error()));
        return 1;
    }

    // 3. --world and --world-png print the world model instead.
    if (world || world_png)
        return world_report(&*file, path, world_png) ? 0 : 1;

    // 4. The container: size, header, sections and checksum.
    out.info("size           {:d}", raw.size());
    out.info("header         {}", file->has_header ? "yes" : "no");
    if (file->has_header)
    {
        out.info("version        {:d}", file->header.version());
        std::string words = "header words  ";
        for (const auto w : file->header.words)
            words += std::format(" {:x}", w);
        out.info("{}", words);
    }
    out.info("sections");
    for (const auto& s : file->sections)
    {
        out.info("  {:<13} offset {:<9d} size {:d}", rct3::save::to_string(s.kind), s.offset, s.size);
    }
    out.info("classes        {:d}", file->classes.size());
    out.info("objects        {:d}", file->objects.size());
    bool ok = true; // False on a checksum mismatch, or objects --check cannot decode
    if (file->has_checksum)
    {
        ok = file->stored_checksum == file->computed_checksum;
        out.info("checksum       stored {:08x} computed {:08x} {}", file->stored_checksum, file->computed_checksum, ok ? "ok" : "MISMATCH");
    }

    // 5. The class table and the object list.
    {
        std::vector<usize> count(file->classes.size());
        std::vector<usize> size(file->classes.size());
        for (const auto& o : file->objects)
        {
            ++count[o.class_index];
            size[o.class_index] += o.bytes.size();
        }
        if (classes)
        {
            out.info("class table");
            out.info("  {:<4} {:<34} {:<6} {:<8} {}", "idx", "name", "attrs", "objects", "bytes");
            for (usize i = 0; i < file->classes.size(); ++i)
            {
                const auto& c = file->classes[i];
                out.info("  {:<4} {:<34} {:<6} {:<8} {}", i, c.name, c.attributes.size(), count[i], size[i]);
            }
        }
        if (objects)
        {
            out.info("objects");
            for (const auto& o : file->objects)
            {
                const auto& name = file->classes[o.class_index].name;
                out.info("  id {:<10} class {:<4} {:<30} offset {:<9} size {}", o.id, o.class_index, name, o.offset, o.bytes.size());
            }
        }
    }

    // 6. Decoded values of the objects --values and --object pick.
    {
        const auto print_object = [&](const rct3::save::Object& o) {
            const auto decoded = rct3::save::decode_object(&*file, &o);
            if (!decoded)
            {
                out.info("object {:d}: {}", static_cast<u64>(o.id), rct3::save::to_string(decoded.error()));
                return;
            }
            out.info("object {} class {} ({} values, {} opaque, {} fallbacks)", decoded->id, decoded->class_name, decoded->stats.values, decoded->stats.opaque, decoded->stats.fallbacks);
            print_value(&decoded->fields, 2, std::nullopt);
        };
        if (value_class)
        {
            for (const auto& o : file->objects)
            {
                if (file->classes[o.class_index].name == value_class)
                    print_object(o);
            }
        }
        if (object_id)
        {
            const rct3::save::ObjectIndex index(&*file);
            if (const auto o = index.find(std::strtoull(object_id, nullptr, 10)))
                print_object(*o);
            else
                out.info("no object with id {}", object_id);
        }
    }

    // 7. --check: decode every object and count its references.
    if (check)
    {
        const rct3::save::ObjectIndex index(&*file);
        rct3::save::DecodeStats total;
        RefCount refs;
        usize failed = 0;
        for (const auto& o : file->objects)
        {
            const auto decoded = rct3::save::decode_object(&*file, &o);
            if (!decoded)
            {
                ++failed;
                continue;
            }
            total.values += decoded->stats.values;
            total.opaque += decoded->stats.opaque;
            total.fallbacks += decoded->stats.fallbacks;
            if (decoded->stats.fallbacks)
                out.info("fallbacks in {} id {}: {}", decoded->class_name, decoded->id, decoded->stats.fallbacks);
            count_refs(&decoded->fields, &index, &refs);
        }
        out.info("check          objects {:d} failed {:d} values {:d} opaque {:d} fallbacks {:d}", file->objects.size(), failed, total.values, total.opaque, total.fallbacks);
        out.info("references     total {:d} null {:d} resolved {:d} unresolved {:d}", refs.total, refs.null, refs.resolved, refs.total - refs.null - refs.resolved);
        if (failed || total.fallbacks)
            ok = false;
    }

    // 8. --rides: the ride model in one summary, its validation counters and a line per ride.
    if (rides)
    {
        const rct3::save::ObjectIndex index(&*file);
        const auto model = rct3::save::model::load_rides(&*file, &index);
        if (!model)
        {
            out.info("rides          error: {}", rct3::save::to_string(model.error()));
            return 1;
        }
        usize tracked = 0, flat = 0, special = 0, tracks = 0, circuits = 0, pieces = 0, stations = 0;
        usize trains = 0, cars = 0, items = 0, extras = 0, segments = 0;
        for (const auto& r : model->rides)
        {
            tracked += r.kind == rct3::save::model::RideKind::Tracked;
            flat += r.kind == rct3::save::model::RideKind::Flat;
            special += r.kind == rct3::save::model::RideKind::Special;
            stations += r.stations.size();
            trains += r.trains.size();
            for (const auto& t : r.trains)
                cars += t.cars.size();
            if (r.track)
            {
                ++tracks;
                circuits += r.track->circuit;
                pieces += r.track->pieces.size();
                segments += r.track->segments.size();
            }
        }
        for (const auto& s : model->stalls)
        {
            items += s.items.size();
            extras += s.extras.size();
        }
        out.info("rides          tracked {:d} flat {:d} special {:d} stalls {:d}", tracked, flat, special, model->stalls.size());
        out.info("tracks         {:d} circuit {:d} open {:d} segments {:d} pieces {:d} orphan_pieces {:d}", tracks, circuits, tracks - circuits, segments, pieces, model->orphan_pieces);
        out.info("trains         {:d} cars {:d} stations {:d} shop_items {:d} shop_extras {:d}", trains, cars, stations, items, extras);
        const auto& g = model->diagnostics;
        out.info(
            "invariants     track_back {:d} unresolved_tracks {:d} truncated {:d} segment_pieces {:d} piece_segment {:d} "
            "platform_back {:d} open_live_ends {:d} train_back {:d} train_index {:d} car_back {:d} car_index {:d} "
            "car_count {:d} unresolved_trains {:d} unresolved_cars {:d} dup_refs {:d} queue_size {:d} item_back {:d} "
            "unresolved_items {:d}",
            g.track_back_link_mismatch, g.unresolved_tracks, g.truncated_tracks, g.segment_piece_mismatch, g.piece_segment_mismatch, g.platform_back_link_mismatch, g.open_ends_with_live_link, g.train_back_link_mismatch, g.train_index_mismatch, g.car_back_link_mismatch, g.car_index_mismatch, g.car_count_mismatch, g.unresolved_trains, g.unresolved_cars, g.duplicate_refs, g.queue_size_mismatch, g.item_back_link_mismatch, g.unresolved_items);
        for (const auto& r : model->rides)
        {
            out.info("  ride {:<10d} kind {:d} state {:d} mode {:d} ticket {:d} stations {:d} trains {:d} pieces {:d}{}", static_cast<u64>(r.base.id), static_cast<u32>(r.kind), static_cast<i32>(r.base.state), static_cast<i32>(r.mode), static_cast<i64>(r.ticket_price.value), r.stations.size(), r.trains.size(), r.track ? r.track->pieces.size() : 0, r.track ? (r.track->circuit ? " circuit" : " open") : "");
        }
    }
    return ok ? 0 : 1;
}
