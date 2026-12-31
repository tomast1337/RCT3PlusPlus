// SPDX-License-Identifier: GPL-3.0-or-later
//
// ovl-dump: print the structure of an OVL common/unique pair.
//
//   ovl-dump [--symbols] [--loaders] [--text] [--sound] [--ftx] [--shs] [--svd] [--ban] [--bsh] [--flt] [--btbl] [--gsi] [--psi] [--tex] [--fct] [--flic] [--int] [--spl] [--san] [--modelanim] [--mdl] [--wad] [--was] [--ssk] [--mam] [--tks] [--trr] [--ric] [--rit] [--anr] [--sta] [--sat] [--tex-export DIR|-] [--obj DIR] PATH
//
// PATH names either file of the pair (X.common.ovl or X.unique.ovl) or the stem X.
#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/animal/items.hpp"
#include "ovl/animal/model.hpp"
#include "ovl/animal/motions.hpp"
#include "ovl/animal/species.hpp"
#include "ovl/animated_ride.hpp"
#include "ovl/bitmap_table.hpp"
#include "ovl/bone_anim.hpp"
#include "ovl/bone_shape.hpp"
#include "ovl/carried_item.hpp"
#include "ovl/costume.hpp"
#include "ovl/enclosure_fence.hpp"
#include "ovl/flexi_texture.hpp"
#include "ovl/flic.hpp"
#include "ovl/float_value.hpp"
#include "ovl/font.hpp"
#include "ovl/frame_mesh.hpp"
#include "ovl/gui_skin.hpp"
#include "ovl/integer_value.hpp"
#include "ovl/manifold_mesh.hpp"
#include "ovl/mesh.hpp"
#include "ovl/model_anim.hpp"
#include "ovl/overlay.hpp"
#include "ovl/particle_skin.hpp"
#include "ovl/person_parts.hpp"
#include "ovl/piece_set.hpp"
#include "ovl/research_category.hpp"
#include "ovl/ride_car.hpp"
#include "ovl/ride_train.hpp"
#include "ovl/room_type.hpp"
#include "ovl/scenery_item.hpp"
#include "ovl/scenery_visual.hpp"
#include "ovl/simple_anim.hpp"
#include "ovl/simple_skin.hpp"
#include "ovl/skeleton.hpp"
#include "ovl/sound.hpp"
#include "ovl/special_attraction.hpp"
#include "ovl/spline.hpp"
#include "ovl/stall.hpp"
#include "ovl/static_shape.hpp"
#include "ovl/terrain_type.hpp"
#include "ovl/text.hpp"
#include "ovl/texture/image.hpp"
#include "ovl/texture/texture.hpp"
#include "ovl/track_section.hpp"
#include "ovl/tracked_ride.hpp"
#include "strings/unicode.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    // Reports go out as plain lines, problems to standard error.
    const rct3::logging::Logger out = rct3::logging::logger("ovl-dump");
} // namespace

namespace
{

    using rct3::ovl::Part;

    // Which listings to print: each one is turned on by its flag in kListingFlags.
    struct Options
    {
        bool symbols = false;
        bool loaders = false;
        bool text = false;
        bool sound = false;
        bool ftx = false;
        bool shs = false;
        bool svd = false;
        bool ban = false;
        bool bsh = false;
        bool flic = false;
        bool int_values = false;
        bool spl = false;
        bool san = false;
        bool modelanim = false;
        bool mdl = false;
        bool wad = false;
        bool was = false;
        bool ssk = false;
        bool mam = false;
        bool fct = false;
        bool tex = false;
        bool gsi = false;
        bool btbl = false;
        bool psi = false;
        bool flt = false;
        bool tks = false;
        bool trr = false;
        bool ric = false;
        bool rit = false;
        bool anr = false;
        bool sta = false;
        bool sat = false;
        // Scenery and placement item types, printed after the parts.
        bool sid = false;
        bool cid = false;
        bool ced = false;
        bool rcg = false;
        bool ter = false;
        bool ptd = false;
        bool qtd = false;
        bool pty = false;
        bool enc = false;
        bool chg = false;
        bool vwg = false;
        bool ent = false;
        bool mms = false;
        // Animal enclosure items, then the parts people are built from.
        bool asd = false;
        bool wai = false;
        bool fence = false;
        bool ppg = false;
        bool prt = false;
        bool phd = false;
        bool sal = false;
    };

    struct ListingFlag
    {
        std::string_view flag { };
        bool Options::* listing { };
    };

    // `&Options::text` names the field `text` of any Options, so one table turns on whichever field a flag names.
    constexpr std::array kListingFlags = {
        ListingFlag { "--symbols", &Options::symbols }, ListingFlag { "--loaders", &Options::loaders }, ListingFlag { "--text", &Options::text }, ListingFlag { "--sound", &Options::sound },    ListingFlag { "--ftx", &Options::ftx }, ListingFlag { "--shs", &Options::shs },     ListingFlag { "--svd", &Options::svd },
        ListingFlag { "--ban", &Options::ban },         ListingFlag { "--bsh", &Options::bsh },         ListingFlag { "--flic", &Options::flic }, ListingFlag { "--int", &Options::int_values }, ListingFlag { "--spl", &Options::spl }, ListingFlag { "--san", &Options::san },     ListingFlag { "--modelanim", &Options::modelanim },
        ListingFlag { "--mdl", &Options::mdl },         ListingFlag { "--wad", &Options::wad },         ListingFlag { "--was", &Options::was },   ListingFlag { "--ssk", &Options::ssk },        ListingFlag { "--mam", &Options::mam }, ListingFlag { "--fct", &Options::fct },     ListingFlag { "--tex", &Options::tex },
        ListingFlag { "--gsi", &Options::gsi },         ListingFlag { "--btbl", &Options::btbl },       ListingFlag { "--psi", &Options::psi },   ListingFlag { "--flt", &Options::flt },        ListingFlag { "--tks", &Options::tks }, ListingFlag { "--trr", &Options::trr },     ListingFlag { "--ric", &Options::ric },
        ListingFlag { "--rit", &Options::rit },         ListingFlag { "--anr", &Options::anr },         ListingFlag { "--sta", &Options::sta },   ListingFlag { "--sat", &Options::sat },        ListingFlag { "--sid", &Options::sid }, ListingFlag { "--cid", &Options::cid },     ListingFlag { "--ced", &Options::ced },
        ListingFlag { "--rcg", &Options::rcg },         ListingFlag { "--ter", &Options::ter },         ListingFlag { "--ptd", &Options::ptd },   ListingFlag { "--qtd", &Options::qtd },        ListingFlag { "--pty", &Options::pty }, ListingFlag { "--enc", &Options::enc },     ListingFlag { "--chg", &Options::chg },
        ListingFlag { "--vwg", &Options::vwg },         ListingFlag { "--ent", &Options::ent },         ListingFlag { "--mms", &Options::mms },   ListingFlag { "--asd", &Options::asd },        ListingFlag { "--wai", &Options::wai }, ListingFlag { "--fence", &Options::fence }, ListingFlag { "--ppg", &Options::ppg },
        ListingFlag { "--prt", &Options::prt },         ListingFlag { "--phd", &Options::phd },         ListingFlag { "--sal", &Options::sal },
    };

    void print_part(const char* title, const rct3::ovl::Overlay* overlay, const Part* part, const Options* opt)
    {
        const auto& file = part->file;
        const auto& header = file.header;
        out.info("== {}", title);

        // 1. The header: references, loaders and the block types.
        {
            out.info("layout         {:d}", std::to_underlying(header.layout));
            out.info("flags          0x{:02x}", header.flags);
            out.info("header end     0x{:x}", header.end_offset);

            out.info("external refs  {:d}", header.external_refs.size());
            for (const auto& r : header.external_refs)
                out.info("  {}", r);
            out.info("secondary refs {:d}", header.secondary_refs.size());
            for (const auto& r : header.secondary_refs)
                out.info("  {}", r);

            out.info("loaders        {:d}", header.loaders.size());
            out.info("  {:<6} {:<14} {:<4} {:<5} {}", "loader", "name", "type", "tag", "symbols");
            for (const auto& l : header.loaders)
            {
                out.info("  {:<6} {:<14} {:<4d} {:<5} {:d}", l.loader, l.name, l.loader_type, l.tag, l.symbol_count);
            }

            out.info("block types");
            out.info("  {:<4} {:<7} {:<10} {:<10} {}", "type", "blocks", "bytes", "unknown", "extra");
            for (usize t = 0; t < file.block_types.size(); ++t)
            {
                const auto& type = file.block_types[t];
                u64 bytes = 0;
                for (const auto& b : type.blocks)
                    bytes += b.size;
                out.info("  {:<4d} {:<7d} {:<10d} {:<10d} {:d}", t, type.blocks.size(), static_cast<u64>(bytes), type.unknown, type.extra);
            }
            out.info("data size      {:d}", file.data_size);
            out.info("base           {:d}", part->base);
            out.info("unknown bytes  {:d}", file.unknown_bytes.size());
            out.info("unknown words  {:d}", file.unknown_words.size());
        }

        // 2. Relocations: each names a 32-bit pointer, so all four bytes must lie in one block.
        {
            usize misplaced = 0;
            usize leaving = 0; // stored pointer values past the end of the shared address space
            for (const auto address : file.relocations)
            {
                const auto at = file.locate(address, part->base);
                if (!at || at->offset + 4 > file.block_types[at->type].blocks[at->index].size)
                {
                    ++misplaced;
                    continue;
                }
                u32 value = 0;
                std::memcpy(&value, part->bytes.data() + file.block_types[at->type].blocks[at->index].file_offset + at->offset, 4);
                if (value >= part->base + file.data_size)
                    ++leaving;
            }
            out.info("relocations    {:d} ({:d} outside blocks, {:d} pointing past own data)", file.relocations.size(), misplaced, leaving);
            usize stream_pairs = 0;
            for (const auto& table : file.stream_relocations)
                stream_pairs += table.size();
            out.info("streams        {:d} ({:d} relocation pairs)", file.stream_relocations.size(), stream_pairs);
        }

        // 3. Symbols: names that did not resolve or carry no tag.
        {
            usize unresolved = 0;
            usize untagged = 0;
            for (const auto& sym : part->symbols)
            {
                if (sym.name.empty())
                    ++unresolved;
                else if (rct3::ovl::split_symbol_name(sym.name).tag.empty())
                    ++untagged;
            }
            u64 loader_symbols = 0;
            for (const auto& l : header.loaders)
                loader_symbols += l.symbol_count;
            out.info("symbols        {:d} ({:d} unresolved names, {:d} without a tag, {:d} counted by loaders)", part->symbols.size(), unresolved, untagged, static_cast<u64>(loader_symbols));
        }

        // 4. Loader rows and the bytes left over.
        {
            usize chunks = 0;
            u64 chunk_bytes = 0;
            for (const auto& list : part->loaders.extra)
            {
                chunks += list.size();
                for (const auto& ch : list)
                    chunk_bytes += ch.size;
            }
            usize bad_type = 0;
            usize unlinked = 0; // rows whose symbol address does not land on a symbol table row
            // A symbol table row is 12 bytes in files without streams, 16 with them; the table is block 0 of type 2.
            const usize stride = header.layout == rct3::ovl::OvlLayout::NoStream ? 12 : 16;
            for (const auto& e : part->loaders.entries)
            {
                if (e.loader_type >= header.loaders.size())
                    ++bad_type;
                if (e.symbol_address == 0)
                    continue;
                const auto at = file.locate(e.symbol_address, part->base);
                if (!at || at->type != 2 || at->index != 0 || at->offset % stride != 0)
                    ++unlinked;
            }
            out.info("loader rows    {:d} ({:d} bad type, {:d} with an unusable symbol address)", part->loaders.entries.size(), bad_type, unlinked);
            out.info("extra chunks   {:d} ({:d} bytes)", chunks, static_cast<u64>(chunk_bytes));
            out.info("trailing       {:d} bytes after relocations", part->bytes.size() - file.end_offset);
            out.info("unparsed tail  {:d} bytes", part->bytes.size() - part->loaders.end_offset);
        }

        // 5. The listings asked for on the command line, one block per item type.
        if (opt->symbols)
        {
            for (const auto& sym : part->symbols)
            {
                out.info("  {:<8} {:08x} {}", sym.is_pointer ? "pointer" : "value", sym.data, sym.name.empty() ? "<unresolved>" : sym.name);
            }
        }
        if (opt->ftx)
        {
            const auto textures = rct3::ovl::read_flexi_textures(overlay, part);
            const auto bad = std::ranges::count_if(textures, [](const auto& item) { return !item.texture; });
            out.info("flexi textures {:d} ({:d} unreadable)", textures.size(), bad);
            for (const auto& item : textures)
            {
                if (!item.texture)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& t = *item.texture;
                usize alpha = 0;
                for (const auto& f : t.frames)
                    alpha += f.alpha.has_value();
                out.info("  {:<32} {:d}x{:d} frames {:d} sequence {:d} alpha {:d} animation {:d} flags {:d}", item.name, t.width, t.height, t.frames.size(), t.sequence.size(), alpha, t.animation, t.flags);
            }
        }
        if (opt->shs)
        {
            const auto shapes = rct3::ovl::read_static_shapes(overlay, part);
            const auto bad = std::ranges::count_if(shapes, [](const auto& item) { return !item.shape; });
            out.info("static shapes  {:d} ({:d} unreadable)", shapes.size(), bad);
            for (const auto& item : shapes)
            {
                if (!item.shape)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& sh = *item.shape;
                usize untextured = 0;
                for (const auto& m : sh.meshes)
                    untextured += m.texture.empty();
                out.info("  {:<32} meshes {:d} vertices {:d} indices {:d} effects {:d} untextured {:d}", item.name, sh.meshes.size(), sh.vertex_total, sh.index_total, sh.effects.size(), untextured);
                for (const auto& e : sh.effects)
                    out.info("    effect {} at {:.2f} {:.2f} {:.2f}", e.name, e.transform[12], e.transform[13], e.transform[14]);
            }
        }
        if (opt->svd)
        {
            const auto visuals = rct3::ovl::read_scenery_visuals(overlay, part);
            const auto bad = std::ranges::count_if(visuals, [](const auto& item) { return !item.visual; });
            out.info("scenery visuals {:d} ({:d} unreadable)", visuals.size(), bad);
            for (const auto& item : visuals)
            {
                if (!item.visual)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& v = *item.visual;
                out.info("  {:<32} flags {:08x} sway {:g} lods {:d}", item.name, v.flags, v.sway, v.lods.size());
                for (const auto& lod : v.lods)
                {
                    const std::string_view target = lod.mesh_type == 0 ? lod.static_shape : lod.mesh_type == 3 ? lod.bone_shape : lod.texture;
                    out.info("    type {:d} {:<24} distance {:g} animations {:d}", lod.mesh_type, target, lod.distance, lod.animations.size());
                    for (const std::string_view anim : lod.animations)
                        out.info("      animation {}", anim);
                }
            }
        }
        if (opt->ban)
        {
            const auto anims = rct3::ovl::read_bone_anims(overlay, part);
            const auto bad = std::ranges::count_if(anims, [](const auto& item) { return !item.anim; });
            out.info("bone anims     {:d} ({:d} unreadable)", anims.size(), bad);
            for (const auto& item : anims)
            {
                if (!item.anim)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                usize keys = 0;
                for (const auto& b : item.anim->bones)
                    keys += b.positions.size() + b.rotations.size();
                out.info("  {:<32} bones {:d} keyframes {:d} duration {:g}", item.name, item.anim->bones.size(), keys, item.anim->duration);
            }
        }
        if (opt->bsh)
        {
            const auto shapes = rct3::ovl::read_bone_shapes(overlay, part);
            const auto bad = std::ranges::count_if(shapes, [](const auto& item) { return !item.shape; });
            out.info("bone shapes    {:d} ({:d} unreadable)", shapes.size(), bad);
            for (const auto& item : shapes)
            {
                if (!item.shape)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& sh = *item.shape;
                usize untextured = 0;
                for (const auto& m : sh.meshes)
                    untextured += m.texture.empty();
                out.info("  {:<32} meshes {:d} vertices {:d} indices {:d} bones {:d} untextured {:d}", item.name, sh.meshes.size(), sh.vertex_total, sh.index_total, sh.bones.size(), untextured);
                for (const auto& b : sh.bones)
                    out.info("    bone {:<24} parent {} at {:g} {:g} {:g}", b.name, b.parent ? std::format("{}", b.parent->value) : "none", b.world[12], b.world[13], b.world[14]);
            }
        }
        if (opt->flt)
        {
            const auto floats = rct3::ovl::read_floats(overlay, part);
            out.info("float values   {:d}", floats.size());
            for (const auto& item : floats)
            {
                out.info("  {:<32} {:g}", item.name, item.value);
            }
        }
        if (opt->int_values)
        {
            const auto values = rct3::ovl::read_integers(overlay, part);
            out.info("integer values {:d}", values.size());
            for (const auto& item : values)
            {
                out.info("  {:<32} {:d}", item.name, item.value);
            }
        }
        if (opt->spl)
        {
            const auto splines = rct3::ovl::read_splines(overlay, part);
            const auto bad = std::ranges::count_if(splines, [](const auto& item) { return !item.spline; });
            out.info("splines        {:d} ({:d} unreadable)", splines.size(), bad);
            for (const auto& item : splines)
            {
                if (!item.spline)
                {
                    out.info("  {:<32} <unreadable>", item.name);
                    continue;
                }
                out.info("  {:<32} nodes {:d} length {:g}{}", item.name, item.spline->nodes.size(), item.spline->length, item.spline->closed ? " closed" : "");
                for (const auto& node : item.spline->nodes)
                    out.info("    node {:g} {:g} {:g} in {:g} {:g} {:g} out {:g} {:g} {:g}", node.position[0], node.position[1], node.position[2], node.tangent_in[0], node.tangent_in[1], node.tangent_in[2], node.tangent_out[0], node.tangent_out[1], node.tangent_out[2]);
            }
        }
        if (opt->san)
        {
            const auto anims = rct3::ovl::read_simple_anims(overlay, part);
            const auto bad = std::ranges::count_if(anims, [](const auto& item) { return !item.anim; });
            out.info("simple anims   {:d} ({:d} unreadable)", anims.size(), bad);
            for (const auto& item : anims)
            {
                if (!item.anim)
                {
                    out.info("  {:<32} <unreadable>", item.name);
                    continue;
                }
                out.info("  {:<32} keys {:d} channels {:d}", item.name, item.anim->times.size(), item.anim->channels);
            }
        }
        if (opt->modelanim)
        {
            const auto anims = rct3::ovl::read_model_anims(overlay, part);
            const auto bad = std::ranges::count_if(anims, [](const auto& item) { return !item.anim; });
            out.info("model anims    {:d} ({:d} unreadable)", anims.size(), bad);
            for (const auto& item : anims)
            {
                if (!item.anim)
                {
                    out.info("  {:<32} <unreadable>", item.name);
                    continue;
                }
                out.info("  {:<32} frames {:d} duration {:g} moving {:d} turning {:d}", item.name, item.anim->frame_count, item.anim->duration, item.anim->position_bones.size(), item.anim->rotation_bones.size());
            }
        }
        if (opt->mdl)
        {
            const auto models = rct3::ovl::animal::read_animal_models(overlay, part);
            const auto bad = std::ranges::count_if(models, [](const auto& item) { return !item.model; });
            out.info("animal models  {:d} ({:d} unreadable)", models.size(), bad);
            for (const auto& item : models)
            {
                if (!item.model)
                {
                    out.info("  {:<32} <unreadable>", item.name);
                    continue;
                }
                std::string levels;
                for (const auto& level : item.model->levels)
                {
                    usize vertices = 0;
                    for (const auto& mesh : level)
                        vertices += mesh.vertex_count;
                    levels += std::format(" {}/{}", level.size(), vertices);
                }
                out.info("  {:<32} bones {:d} levels (meshes/vertices){}", item.name, item.model->bones.size(), levels);
                if (item.model->levels.empty())
                    continue;
                for (const auto& mesh : item.model->levels.front())
                    out.info("    material {} vertices {:d} triangles {:d}", mesh.texture, mesh.vertex_count, mesh.index_count / 3);
            }
        }
        if (opt->was)
        {
            for (const auto& item : rct3::ovl::animal::read_animal_species(overlay, part))
            {
                if (!item.species)
                {
                    out.info("  {:<32} <unreadable>", item.name);
                    continue;
                }
                std::string danger;
                for (const auto& variant : item.species->variants)
                    danger += variant ? std::format(" {}", variant->danger) : std::string(" -");
                std::string prey;
                for (const std::string_view p : item.species->prey)
                    prey += std::format(" {}", p);
                out.info("  {:<32} danger by age{} shelter {} fence {:g} prey{}", item.name, danger, item.species->shelter, item.species->fence_strength, prey);
            }
        }
        if (opt->wad)
        {
            for (const auto& item : rct3::ovl::animal::read_animal_motions(overlay, part))
            {
                if (!item.motions)
                {
                    out.info("  {:<32} <unreadable>", item.name);
                    continue;
                }
                out.info("  {:<32} slots {:d}", item.name, item.motions->animations.size());
                for (usize slot = 0; slot < item.motions->animations.size(); ++slot)
                {
                    if (!item.motions->animations[slot].empty())
                        out.info("    {:>2} {} {:g}s", slot, item.motions->animations[slot], item.motions->seconds[slot]);
                }
            }
        }
        if (opt->ssk)
        {
            const auto skins = rct3::ovl::read_simple_skins(overlay, part);
            const auto bad = std::ranges::count_if(skins, [](const auto& item) { return !item.skin; });
            out.info("simple skins   {:d} ({:d} unreadable)", skins.size(), bad);
            for (const auto& item : skins)
            {
                if (!item.skin)
                {
                    out.info("  {:<32} <unreadable>", item.name);
                    continue;
                }
                usize outside = 0;
                for (const auto index : item.skin->indices)
                {
                    if (index >= item.skin->vertices.size())
                        ++outside;
                }
                out.info("  {:<32} parts {:d} vertices {:d} triangles {:d} outside {:d}", item.name, item.skin->part_ids.size(), item.skin->vertices.size(), item.skin->indices.size() / 3, outside);
            }
        }
        if (opt->mam)
        {
            const auto meshes = rct3::ovl::read_manifold_meshes(overlay, part);
            const auto bad = std::ranges::count_if(meshes, [](const auto& item) { return !item.mesh; });
            out.info("manifold meshes {:d} ({:d} unreadable)", meshes.size(), bad);
            for (const auto& item : meshes)
            {
                if (!item.mesh)
                {
                    out.info("  {:<32} <unreadable>", item.name);
                    continue;
                }
                out.info("  {:<32} vertices {:d} triangles {:d}", item.name, item.mesh->vertices.size(), item.mesh->indices.size() / 3);
            }
        }
        if (opt->tks)
        {
            const auto items = rct3::ovl::read_track_sections(overlay, part);
            const auto bad = std::ranges::count_if(items, [](const auto& item) { return !item.section; });
            out.info("track sections {:d} ({:d} unreadable)", items.size(), bad);
            for (const auto& item : items)
            {
                if (!item.section)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& s = *item.section;
                out.info("  {:<32} sid {:<24} role {:d} flags {:#x} {:#x} widths {:d} {:d} side {:d} splines {} {} {} {} extra {} {} refs {:d}", item.name, s.scenery_item, s.role, s.flags[0], s.flags[1], s.widths[0], s.widths[1], s.side, s.splines[0], s.splines[1], s.splines[2], s.splines[3], s.extra_splines[0].empty() ? "-" : s.extra_splines[0], s.extra_splines[1].empty() ? "-" : s.extra_splines[1], s.references.size());
                for (const auto& r : s.references)
                    out.info("    +0x{:02x} {}:{}", r.offset, r.name, r.tag);
                if (s.drop_off)
                    out.info("    drop off {:.2f}", *s.drop_off);
                for (const auto& p : s.pushes)
                    out.info("    push {:g} N at {:g} to {:g} m/s, from {:g} to {:g} m", p.force, p.least, p.most, p.from, p.to);
                for (const auto& q : s.squares)
                    out.info("    square {:d} {:d} height {:d} flags {:#x}", q.x, q.z, q.height, q.flags);
            }
        }
        if (opt->ric)
        {
            const auto items = rct3::ovl::read_ride_cars(overlay, part);
            const auto bad = std::ranges::count_if(items, [](const auto& item) { return !item.car; });
            out.info("ride cars      {:d} ({:d} unreadable)", items.size(), bad);
            for (const auto& item : items)
            {
                if (!item.car)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                out.info("  {:<32} kind {:d} visual {} refs {:d} mass {:g}", item.name, item.car->kind, item.car->visual, item.car->references.size(), item.car->mass);
                for (const auto& ref : item.car->references)
                    out.info("    ref +{:d} {}:{}", ref.offset, ref.name, ref.tag);
                for (usize i = 0; i < item.car->moves.size(); ++i)
                    if (const auto& m = item.car->moves[i])
                        out.info("    moving part {:d}: motion {:d} damping {:g} centring {:g} fastest {} pull {:g} spring {:g} friction {:g} furthest {}", i, std::to_underlying(m->motion), m->damping.value, m->centring.value, m->fastest ? std::format("{:g}", m->fastest->value) : "none", m->pull.value, m->spring, m->friction, m->furthest ? std::format("{:g}", m->furthest->value) : "none");
            }
        }
        if (opt->rit)
        {
            const auto items = rct3::ovl::read_ride_trains(overlay, part);
            const auto bad = std::ranges::count_if(items, [](const auto& item) { return !item.train; });
            out.info("ride trains    {:d} ({:d} unreadable)", items.size(), bad);
            for (const auto& item : items)
            {
                if (!item.train)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                std::string line = std::format("  {:<32} cars", item.name);
                for (const auto car : item.train->cars)
                    line += std::format(" {}", car.empty() ? std::string_view("-") : car);
                out.info("{} platform {} cars {}..{} (usually {}) rolling {:g} resting {:g} air {:g}", line, item.train->platform.empty() ? std::string_view("-") : item.train->platform, item.train->fewest_cars, item.train->most_cars, item.train->usual_cars, item.train->rolling, item.train->resting, item.train->air);
            }
        }
        if (opt->trr)
        {
            const auto items = rct3::ovl::read_tracked_rides(overlay, part);
            const auto bad = std::ranges::count_if(items, [](const auto& item) { return !item.ride; });
            out.info("tracked rides  {:d} ({:d} unreadable)", items.size(), bad);
            for (const auto& item : items)
            {
                if (!item.ride)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& r = *item.ride;
                out.info("  {:<32} type {:d} flags {:#x} text {} splines {} sections {}", item.name, r.info.type_id, r.info.flags, r.info.name_text, r.splines[0], r.track_sections[0]);
                out.info("    car rotation {} car facing {} most trains {} most height {}", r.rules.car_rotation, r.rules.car_facing, r.rules.most_trains ? std::format("{}", *r.rules.most_trains) : "any", r.rules.most_height ? std::format("{}", *r.rules.most_height) : "any");
                if (const auto& d = r.operating)
                    out.info(
                        "    mode {:d} allowed 0x{:x} station {:g} launch {:g} [{:g}, {:g}] lift {:g} [{:g}, {:g}] brake {:g} ({:g} N) block {:g} ({:g} N) fixed {:g} water {:g} {:g} flow {:g} ({:g} N, held {:g} N{}) cost {:d} height cost {:d}", d->mode, d->allowed_modes, d->station_speed, d->launch_speed, d->launch_min, d->launch_max, d->lift_speed, d->lift_min, d->lift_max, d->brake_speed, d->brake_force, d->block_brake_speed, d->block_brake_force, d->fixed_speed.value_or(-1), d->water_pace, d->water_hold,
                        d->flow_speed, d->flow_force, d->flow_hold, d->flow_alone ? ", alone" : "", d->cost, d->height_cost);
                if (const auto& d = r.operating)
                    for (const std::string_view train : d->trains)
                        out.info("    train {}", train);
                if (const auto& d = r.operating)
                {
                    out.info("    platform {}", d->platform);
                    if (d->out_and_back)
                        out.info("    out and back");
                    if (d->top_wait.value != 0 || d->top_short.value != 0)
                        out.info("    waits {:g} s at the top, {:g} m short of it", d->top_wait.value, d->top_short.value);
                    if (!d->lift_car.empty())
                        out.info("    lift car {} up {:g} down {:g}", d->lift_car, d->lift_car_up, d->lift_car_down);
                }
                std::string listed = std::format("    pieces {}:", r.pieces.size());
                for (const std::string_view piece : r.pieces)
                    listed += std::format(" {}", piece);
                out.info("{}", listed);
            }
        }
        if (opt->anr)
        {
            const auto items = rct3::ovl::read_animated_rides(overlay, part);
            const auto bad = std::ranges::count_if(items, [](const auto& item) { return !item.ride; });
            out.info("animated rides {:d} ({:d} unreadable)", items.size(), bad);
            for (const auto& item : items)
            {
                if (!item.ride)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& i = item.ride->info;
                out.info("  {:<32} type {:d} text {} icon {} sid {} seating {} flags {:#x}", item.name, i.type_id, i.name_text, i.icon, i.style, item.ride->seating ? std::format("{}", *item.ride->seating) : "-", i.flags);
            }
        }
        if (opt->sta)
        {
            const auto items = rct3::ovl::read_stalls(overlay, part);
            const auto bad = std::ranges::count_if(items, [](const auto& item) { return !item.stall; });
            out.info("stalls         {:d} ({:d} unreadable)", items.size(), bad);
            for (const auto& item : items)
            {
                if (!item.stall)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& i = item.stall->info;
                out.info("  {:<32} type {:d} text {} icon {} sid {}", item.name, i.type_id, i.name_text, i.icon, i.style);
                for (const auto& g : item.stall->goods)
                    out.info("    sells {} at {:d}", g.item, g.price);
            }
        }
        if (opt->sat)
        {
            const auto items = rct3::ovl::read_special_attractions(overlay, part);
            const auto bad = std::ranges::count_if(items, [](const auto& item) { return !item.attraction; });
            out.info("special attrs  {:d} ({:d} unreadable)", items.size(), bad);
            for (const auto& item : items)
            {
                if (!item.attraction)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& i = item.attraction->info;
                out.info("  {:<32} type {:d} text {} icon {} sid {}", item.name, i.type_id, i.name_text, i.icon, i.style);
            }
        }
        if (opt->btbl)
        {
            const auto tables = rct3::ovl::read_bitmap_tables(overlay, part);
            const auto bad = std::ranges::count_if(tables, [](const auto& item) { return !item.table; });
            out.info("bitmap tables  {:d} ({:d} unreadable)", tables.size(), bad);
            for (const auto& item : tables)
            {
                if (!item.table)
                {
                    out.info("  row {:d} <unreadable>", item.row);
                    continue;
                }
                usize bytes = 0;
                for (const auto& b : item.table->bitmaps)
                    bytes += b.data.size();
                out.info("  row {:<6d} bitmaps {:d} bytes {:d}", item.row, item.table->bitmaps.size(), bytes);
            }
        }
        if (opt->gsi)
        {
            const auto skins = rct3::ovl::read_gui_skins(overlay, part);
            const auto bad = std::ranges::count_if(skins, [](const auto& item) { return !item.skin; });
            out.info("gui skins      {:d} ({:d} unreadable)", skins.size(), bad);
            for (const auto& item : skins)
            {
                if (!item.skin)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& s = *item.skin;
                out.info("  {:<40} kind {:d} values {:d} texture {} at {}", item.name, s.kind, s.coordinates.size(), s.texture.empty() ? "<none>" : s.texture, s.coordinates);
            }
        }
        if (opt->psi)
        {
            for (const auto& item : rct3::ovl::read_particle_skins(overlay, part))
            {
                if (!item.skin)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& s = *item.skin;
                out.info("  {:<24} frames {:<3d} {} {} loop {:.2f} texture {}", item.name, s.frames.size(), s.blended ? "blended " : "additive", s.animated ? "animated" : "single  ", static_cast<f64>(s.loop_time), s.texture.empty() ? "<none>" : s.texture);
            }
        }
        if (opt->tex)
        {
            const auto textures = rct3::ovl::texture::read_textures(overlay, part);
            const auto bad = std::ranges::count_if(textures, [](const auto& item) { return !item.texture; });
            out.info("textures       {:d} ({:d} unreadable)", textures.size(), bad);
            for (const auto& item : textures)
            {
                if (!item.texture)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& t = *item.texture;
                out.info("  {:<32} style {:<24} params {:d} {:d} {:d} first {:d} count {:d} node {}", item.name, t.style, t.parameters[0], t.parameters[1], t.parameters[2], t.first, t.count, t.node ? "yes" : "no");
            }
        }
        if (opt->fct)
        {
            const auto fonts = rct3::ovl::read_fonts(overlay, part);
            const auto bad = std::ranges::count_if(fonts, [](const auto& item) { return !item.font; });
            out.info("fonts          {:d} ({:d} unreadable)", fonts.size(), bad);
            for (const auto& item : fonts)
            {
                if (!item.font)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& f = *item.font;
                out.info("  {:<28} face {:<20} texture {:<24} weight {:d} glyphs {:d}", item.name, f.face, f.texture, f.weight, f.glyphs.size());
            }
        }
        if (opt->flic)
        {
            const auto flics = rct3::ovl::read_flics(overlay, part);
            const auto bad = std::ranges::count_if(flics, [](const auto& item) { return !item.flic; });
            out.info("flics          {:d} ({:d} unreadable)", flics.size(), bad);
            for (const auto& item : flics)
            {
                if (!item.flic)
                {
                    out.info("  {:08x} <unreadable>", item.address);
                    continue;
                }
                const auto& f = *item.flic;
                std::string line = std::format("  {:08x} rev {:d} frames {:d} rate {:g} data {:d}", item.address, f.revision, f.frame_count, f.rate, f.data.size());
                if (f.image)
                {
                    line += std::format(" image {:d}x{:d} format {:d} levels {:d}", f.image->width, f.image->height, f.image->format, f.image->level_count);
                }
                out.info("{}", line);
            }
        }
        if (opt->sound)
        {
            const auto sounds = rct3::ovl::read_sounds(overlay, part);
            usize bad = 0;
            usize no_samples = 0;
            for (const auto& item : sounds)
            {
                if (!item.info)
                    ++bad;
                else if (!item.info->samples)
                    ++no_samples;
            }
            out.info("sounds         {:d} ({:d} unreadable, {:d} without samples)", sounds.size(), bad, no_samples);
            for (const auto& item : sounds)
            {
                if (!item.info)
                {
                    out.info("  {} <unreadable>", item.name);
                    continue;
                }
                const auto& s = *item.info;
                out.info("  {:<32} fmt {:d} ch {:d} rate {:d} bits {:d} size {:d} addr {:08x} loops {:d} fade {:g}/{:g}s near {:g} far {:g}", item.name, s.format_tag, s.channels, s.sample_rate, s.bits_per_sample, s.data_size, s.data_address, s.loops, s.fade_in_seconds, s.fade_out_seconds, s.near_distance, s.far_distance);
            }
        }
        if (opt->text)
        {
            const auto texts = rct3::ovl::read_texts(overlay, part);
            const auto bad = std::ranges::count_if(texts, [](const auto& item) { return !item.value; });
            out.info("texts          {:d} ({:d} unreadable)", texts.size(), bad);
            for (const auto& item : texts)
            {
                if (item.value)
                {
                    // One line per text: line breaks and tabs inside it are written as \n, \r and \t, a backslash as \\.
                    std::string text;
                    for (const char c : rct3::strings::to_utf8(*item.value))
                        text += c == '\n' ? "\\n" : c == '\r' ? "\\r" : c == '\t' ? "\\t" : c == '\\' ? "\\\\" : std::string(1, c);
                    out.info("  {} = {}", item.name, text);
                }
                else
                    out.info("  {} = <unreadable>", item.name);
            }
        }
        if (opt->loaders)
        {
            for (usize i = 0; i < part->loaders.entries.size(); ++i)
            {
                const auto& e = part->loaders.entries[i];
                out.info("  type {:<3d} data {:08x} symbol {:08x} resolve {:<3d} chunks {:d}", e.loader_type, e.data, e.symbol_address, e.symbols_to_resolve, part->loaders.extra[i].size());
            }
        }
    }

    // One line per piece item: name text and shape of the first visual, to see that the run decoded sensibly.
    void print_piece_items(const std::vector<rct3::ovl::SceneryItem>* items)
    {
        for (const auto& it : *items)
        {
            out.info("    item v{:d} type {:d} flags {:08x} squares {:d}x{:d} visuals {:d} text {} group {}", it.version, it.type, it.flags, it.x_squares, it.z_squares, it.visuals.size(), it.name_text, it.group);
        }
    }

    void print_scenery_types(const char* title, const rct3::ovl::Overlay* overlay, const Part* part, const Options* opt)
    {
        // 1. Carried items, then the extras sold with them.
        if (opt->cid)
        {
            const auto items = rct3::ovl::read_carried_items(overlay, part);
            const auto bad = std::ranges::count_if(items, [](const auto& entry) { return !entry.item; });
            out.info("carried items ({}) {:d} ({:d} unreadable)", title, items.size(), bad);
            for (const auto& entry : items)
            {
                if (!entry.item)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                const auto& it = *entry.item;
                out.info("  {:<28} flags {:08x} extras {:d} text {} remains '{}' food {} drink {} nausea {} cost {} worth {} {} {}", entry.name, it.flags, it.extras.size(), it.name_text, it.remains, it.effects[0], it.effects[1], it.effects[2], it.cost, it.worth[0], it.worth[1], it.worth[2]);
            }
        }
        if (opt->ced)
        {
            const auto extras = rct3::ovl::read_carried_item_extras(overlay, part);
            const auto bad = std::ranges::count_if(extras, [](const auto& entry) { return !entry.extra; });
            out.info("carried item extras ({}) {:d} ({:d} unreadable)", title, extras.size(), bad);
            for (const auto& entry : extras)
            {
                if (!entry.extra)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                const auto& x = *entry.extra;
                out.info("  {:<28} text {} icon {} cost {} food {} drink {} nausea {}", entry.name, entry.extra->name_text, entry.extra->icon, x.cost, x.effects[0], x.effects[1], x.effects[2]);
            }
        }
        // 2. Frame meshes and costumes.
        if (opt->mms)
        {
            for (const auto& entry : rct3::ovl::read_frame_meshes(overlay, part))
            {
                std::string motions;
                for (const auto& a : entry.mesh ? entry.mesh->animations : std::vector<rct3::ovl::FrameAnimation> { })
                    motions += std::format(" {}:{:.2f}", a.name, a.times.empty() ? 0.0f : a.times.back());
                out.info("frame mesh ({}) {}{}", title, entry.name, entry.mesh ? motions : " <unreadable>");
            }
        }
        if (opt->ent)
        {
            for (const auto& entry : rct3::ovl::read_costumes(overlay, part))
            {
                std::string sections;
                for (const std::string_view s : entry.costume ? entry.costume->sections : std::vector<std::string_view> { })
                    sections += std::format(" [{}]", s);
                out.info("costume ({}) {} {}{}", title, entry.name, entry.costume ? entry.costume->name : "<unreadable>", sections);
            }
        }
        // 3. Research categories and terrain types.
        if (opt->rcg)
        {
            const auto categories = rct3::ovl::read_research_categories(overlay, part);
            const auto bad = std::ranges::count_if(categories, [](const auto& entry) { return !entry.category; });
            out.info("research categories ({}) {:d} ({:d} unreadable)", title, categories.size(), bad);
            for (const auto& entry : categories)
            {
                if (!entry.category)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                const auto& c = *entry.category;
                out.info("  {:<28} kind {:d} prerequisites {:d} text {}", entry.name, c.kind, c.prerequisites.size(), c.name_text);
            }
        }
        if (opt->ter)
        {
            const auto types = rct3::ovl::read_terrain_types(overlay, part);
            const auto bad = std::ranges::count_if(types, [](const auto& entry) { return !entry.terrain; });
            out.info("terrain types ({}) {:d} ({:d} unreadable)", title, types.size(), bad);
            for (const auto& entry : types)
            {
                if (!entry.terrain)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                out.info("  {:<28} index {:d} texture {} label {}", entry.name, entry.terrain->index, entry.terrain->texture, entry.terrain->label_name);
            }
        }
        // 4. Path, queue, pool and enclosure types, with the piece items each run holds.
        if (opt->ptd)
        {
            const auto types = rct3::ovl::read_path_types(overlay, part);
            const auto bad = std::ranges::count_if(types, [](const auto& entry) { return !entry.path; });
            out.info("path types ({}) {:d} ({:d} unreadable)", title, types.size(), bad);
            for (const auto& entry : types)
            {
                if (!entry.path)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                out.info("  {:<20} header {:08x} names {:d} research {:d} items {:d} text {}", entry.name, entry.path->header_word, entry.path->piece_names.size(), entry.path->research.size(), entry.path->items.size(), entry.path->name_text);
                std::string line = "    names";
                for (const std::string_view n : entry.path->piece_names)
                    line += std::format(" {}", n);
                out.info("{}", line);
                print_piece_items(&entry.path->items);
            }
        }
        if (opt->qtd)
        {
            const auto types = rct3::ovl::read_queue_types(overlay, part);
            const auto bad = std::ranges::count_if(types, [](const auto& entry) { return !entry.queue; });
            out.info("queue types ({}) {:d} ({:d} unreadable)", title, types.size(), bad);
            for (const auto& entry : types)
            {
                if (!entry.queue)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                out.info("  {:<20} research {:d} items {:d} text {} ground {}", entry.name, entry.queue->research.size(), entry.queue->items.size(), entry.queue->name_text, entry.queue->ground);
                std::string line = "    names";
                for (const std::string_view n : entry.queue->piece_names)
                    line += std::format(" {}", n);
                out.info("{}", line);
                print_piece_items(&entry.queue->items);
            }
        }
        if (opt->pty)
        {
            const auto types = rct3::ovl::read_pool_types(overlay, part);
            const auto bad = std::ranges::count_if(types, [](const auto& entry) { return !entry.pool; });
            out.info("pool types ({}) {:d} ({:d} unreadable)", title, types.size(), bad);
            for (const auto& entry : types)
            {
                if (!entry.pool)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                out.info("  {:<20} names {:d} splines {:d} items {:d} text {}", entry.name, entry.pool->piece_names.size(), entry.pool->splines.size(), entry.pool->items.size(), entry.pool->name_text);
                print_piece_items(&entry.pool->items);
            }
        }
        if (opt->enc)
        {
            const auto types = rct3::ovl::read_enclosure_types(overlay, part);
            const auto bad = std::ranges::count_if(types, [](const auto& entry) { return !entry.enclosure; });
            out.info("enclosure types ({}) {:d} ({:d} unreadable)", title, types.size(), bad);
            for (const auto& entry : types)
            {
                if (!entry.enclosure)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                out.info("  {:<20} items {:d} text {}", entry.name, entry.enclosure->items.size(), entry.enclosure->name_text);
                print_piece_items(&entry.enclosure->items);
            }
        }
        // 5. Changing rooms and viewing galleries.
        if (opt->chg)
        {
            const auto rooms = rct3::ovl::read_changing_rooms(overlay, part);
            const auto bad = std::ranges::count_if(rooms, [](const auto& entry) { return !entry.room; });
            out.info("changing rooms ({}) {:d} ({:d} unreadable)", title, rooms.size(), bad);
            for (const auto& entry : rooms)
            {
                if (!entry.room)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                out.info("  {:<20} item {} text {}", entry.name, entry.room->scenery_item, entry.room->name_text);
            }
        }
        if (opt->vwg)
        {
            const auto galleries = rct3::ovl::read_viewing_galleries(overlay, part);
            const auto bad = std::ranges::count_if(galleries, [](const auto& entry) { return !entry.gallery; });
            out.info("viewing galleries ({}) {:d} ({:d} unreadable)", title, galleries.size(), bad);
            for (const auto& entry : galleries)
            {
                if (!entry.gallery)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                out.info("  {:<20} text {}", entry.name, entry.gallery->name_text);
            }
        }
        // 6. Animal enclosure items: shelters, toys and fences.
        if (opt->asd)
        {
            // Shelters whose record does not fit are left out by the reader, so compare with the tagged symbols.
            const auto shelters = rct3::ovl::animal::read_shelters(overlay, part);
            const auto tagged = std::ranges::count_if(part->symbols, [](const auto& sym) { return sym.is_pointer && rct3::ovl::split_symbol_name(sym.name).tag == "asd"; });
            out.info("shelters ({}) {:d} ({:d} unreadable)", title, shelters.size(), static_cast<usize>(tagged) - shelters.size());
            for (const auto& entry : shelters)
                out.info("  {:<28} item {} hut {}", entry.name, entry.scenery, entry.hut.empty() ? "<none>" : entry.hut);
        }
        if (opt->wai)
        {
            const auto toys = rct3::ovl::animal::read_animal_toys(overlay, part);
            const auto bad = std::ranges::count_if(toys, [](const auto& entry) { return !entry.toy; });
            out.info("animal toys ({}) {:d} ({:d} unreadable)", title, toys.size(), bad);
            for (const auto& entry : toys)
            {
                if (!entry.toy)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                const auto& t = *entry.toy;
                out.info("  {:<28} shape {} price {} wear {:g} for{}{}{} text {}", entry.name, t.shape, t.price, t.wear, t.fit.plant_eaters ? " plant" : "", t.fit.meat_eaters ? " meat" : "", t.fit.strong ? " strong" : "", t.name_text);
            }
        }
        if (opt->fence)
        {
            const auto fences = rct3::ovl::read_enclosure_fences(overlay, part);
            const auto bad = std::ranges::count_if(fences, [](const auto& entry) { return !entry.fence; });
            out.info("enclosure fences ({}) {:d} ({:d} unreadable)", title, fences.size(), bad);
            for (const auto& entry : fences)
            {
                if (!entry.fence)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                const auto& f = *entry.fence;
                out.info("  {:<20} strength {:g} fence {} / {} gate {} / {} panel {} text {}", entry.name, f.strength, f.fence_cost, f.fence_refund, f.gate_cost, f.gate_refund, f.pieces[0], f.name_text);
            }
        }
        // 7. People: body sections, their pieces, head rigs, and the skeletons of simple animations.
        if (opt->ppg)
        {
            const auto sections = rct3::ovl::read_body_sections(overlay, part);
            const auto bad = std::ranges::count_if(sections, [](const auto& entry) { return !entry.section; });
            out.info("body sections ({}) {:d} ({:d} unreadable)", title, sections.size(), bad);
            for (const auto& entry : sections)
            {
                if (!entry.section)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                const auto& s = *entry.section;
                std::string levels;
                for (const auto& level : s.levels)
                    levels += std::format(" {}+{}", level.fixed.size(), level.optional.size());
                out.info("  {:<28} age {:d} sex {:d} kind {:d} pieces (fixed+optional){} head {}", entry.name, s.age_group, s.sex, s.kind, levels, s.head.empty() ? "<none>" : s.head);
            }
        }
        if (opt->prt)
        {
            const auto pieces = rct3::ovl::read_body_pieces(overlay, part);
            const auto bad = std::ranges::count_if(pieces, [](const auto& entry) { return !entry.piece; });
            out.info("body pieces ({}) {:d} ({:d} unreadable)", title, pieces.size(), bad);
            for (const auto& entry : pieces)
            {
                if (!entry.piece)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                out.info("  {:<28} mesh {} texture {} channel {:d}", entry.name, entry.piece->mesh, entry.piece->texture.empty() ? "<none>" : entry.piece->texture, entry.piece->channel);
            }
        }
        if (opt->phd)
        {
            const auto heads = rct3::ovl::read_head_rigs(overlay, part);
            const auto bad = std::ranges::count_if(heads, [](const auto& entry) { return !entry.head; });
            out.info("head rigs ({}) {:d} ({:d} unreadable)", title, heads.size(), bad);
            for (const auto& entry : heads)
            {
                if (!entry.head)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                out.info("  {:<28} bones {} texture {} first skin {}", entry.name, entry.head->bones, entry.head->texture, entry.head->skins[0]);
            }
        }
        if (opt->sal)
        {
            const auto skeletons = rct3::ovl::read_skeletons(overlay, part);
            const auto bad = std::ranges::count_if(skeletons, [](const auto& entry) { return !entry.skeleton; });
            out.info("skeletons ({}) {:d} ({:d} unreadable)", title, skeletons.size(), bad);
            for (const auto& entry : skeletons)
            {
                if (!entry.skeleton)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                std::string animations;
                for (const std::string_view a : entry.skeleton->animation_names)
                    animations += std::format(" {}", a);
                out.info("  {:<28} bones {:d} animations{}", entry.name, entry.skeleton->bones.size(), animations);
            }
        }
        // 8. Scenery items.
        if (opt->sid)
        {
            const auto items = rct3::ovl::read_scenery_items(overlay, part);
            const auto bad = std::ranges::count_if(items, [](const auto& item) { return !item.item; });
            out.info("scenery items ({}) {:d} ({:d} unreadable)", title, items.size(), bad);
            for (const auto& entry : items)
            {
                if (!entry.item)
                {
                    out.info("  {} <unreadable>", entry.name);
                    continue;
                }
                const auto& it = *entry.item;
                usize masks = 0, without_masks = 0;
                for (const auto& sq : it.squares)
                {
                    masks += sq.height_masks.size();
                    if (sq.height_masks.empty())
                        ++without_masks;
                }
                out.info(
                    "  {:<32} v{:d}{} type {:d} positioning {:d} flags {:08x} squares {:d}x{:d} ({:d} without masks) masks {:d} cost {:d} visuals {:d} "
                    "sounds {:d} params {:d} nodes {:d} colours {} {} {}",
                    entry.name, it.version, it.compact ? " compact" : "", it.type, static_cast<u32>(it.positioning), it.flags, it.x_squares, it.z_squares, without_masks, masks, it.cost, it.visuals.size(), it.sounds.size(), it.parameters.size(), it.nodes.size(), it.default_colours[0], it.default_colours[1], it.default_colours[2]);
                for (const auto& sq : it.squares)
                    out.info("    square flags {:03x} levels {:d}..{:d}", sq.flags, sq.min_height, sq.max_height);
                for (const auto& p : it.parameters)
                    out.info("    param {} = {}", p.name, p.value);
                for (const auto& v : it.visuals)
                    out.info("    visual {}", v);
            }
        }
    }

    // Where --tex-export writes its pictures, and the overlay's stem that starts each file name.
    struct TextureExport
    {
        std::optional<std::string> folder { }; ///< None for "--tex-export -": only count, write nothing
        std::string stem { };
    };

    // Decodes every flexi texture frame, bitmap-table bitmap and revision 2 flic image of a part, and writes each
    // as an uncompressed TGA when the export has a folder. Meant for checking the decoders against real files.
    void export_textures(const char* title, const rct3::ovl::Overlay* overlay, const Part* part, const TextureExport* to)
    {
        namespace ovl = rct3::ovl;
        constexpr usize kFormats = 32;
        usize frames = 0, frames_bad = 0, bitmaps = 0, bitmaps_bad = 0, flics = 0, flics_bad = 0, images = 0;
        std::array<usize, kFormats> by_format { };

        auto save = [&](const ovl::texture::RgbaImage& image, const std::string& name) {
            ++images;
            if (!to->folder)
                return;
            const auto tga = ovl::texture::encode_tga(&image);
            std::string safe = name;
            for (char& c : safe)
            {
                if (c == '/' || c == '\\' || c == '\0')
                    c = '_';
            }
            const std::string path = std::format("{}/{}_{}_{}.tga", *to->folder, to->stem, title, safe);
            if (std::FILE* f = std::fopen(path.c_str(), "wb"))
            {
                std::fwrite(tga.data(), 1, tga.size(), f);
                std::fclose(f);
            }
        };
        auto save_levels = [&](const std::vector<ovl::texture::RgbaImage>& levels, const std::string& name) {
            for (usize m = 0; m < levels.size(); ++m)
                save(levels[m], std::format("{}_m{}", name, m));
        };

        // 1. Flexi texture frames.
        for (const auto& item : ovl::read_flexi_textures(overlay, part))
        {
            if (!item.texture)
                continue;
            for (usize i = 0; i < item.texture->frames.size(); ++i)
            {
                ++frames;
                const auto image = ovl::texture::decode_flexi_frame(&item.texture->frames[i]);
                if (!image)
                {
                    ++frames_bad;
                    continue;
                }
                save(*image, std::format("ftx_{}_f{}", item.name, i));
            }
        }
        // 2. Bitmap tables, counted by pixel format.
        for (const auto& item : ovl::read_bitmap_tables(overlay, part))
        {
            if (!item.table)
                continue;
            for (usize i = 0; i < item.table->bitmaps.size(); ++i)
            {
                const auto& b = item.table->bitmaps[i];
                ++bitmaps;
                auto levels = ovl::texture::decode_bitmap(&b);
                if (levels.empty())
                {
                    ++bitmaps_bad;
                    continue;
                }
                if (b.format < kFormats)
                    ++by_format[b.format];
                save_levels(levels, std::format("btbl{}_b{}", item.row, i));
            }
        }
        // 3. Flic images; only revision 2 holds one.
        for (const auto& item : ovl::read_flics(overlay, part))
        {
            if (!item.flic || item.flic->revision != 2)
                continue;
            ++flics;
            auto levels = ovl::texture::decode_flic_image(&*item.flic);
            if (levels.empty())
            {
                ++flics_bad;
                continue;
            }
            if (item.flic->image && item.flic->image->format < kFormats)
                ++by_format[item.flic->image->format];
            save_levels(levels, std::format("flic{}", item.address));
        }
        // 4. The counts.
        out.info("tex export     {}: frames {:d} ({:d} failed) bitmaps {:d} ({:d} failed) flics {:d} ({:d} failed) images {:d}", title, frames, frames_bad, bitmaps, bitmaps_bad, flics, flics_bad, images);
        for (usize f = 0; f < kFormats; ++f)
        {
            if (by_format[f] > 0)
                out.info("tex format     {}: {:d} x format {:d}", title, by_format[f], f);
        }
    }
    bool write_text_file(std::filesystem::path path, std::string text)
    {
        std::ofstream f(path, std::ios::binary);
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        return static_cast<bool>(f);
    }

    // Writes one mesh as <prefix>__<kind>_<name>.obj and .mtl in `dir`, with every character a file name may not
    // safely hold turned into '_'. Returns false when a file cannot be written.
    bool export_mesh(std::filesystem::path dir, std::string_view prefix, std::string_view name, const char* kind, const rct3::ovl::Mesh* mesh)
    {
        std::string base = std::format("{}__{}_{}", prefix, kind, name);
        for (char& c : base)
        {
            const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
            if (!safe)
                c = '_';
        }
        return write_text_file(dir / std::format("{}.obj", base), rct3::ovl::write_obj(mesh, std::format("{}.mtl", base))) && write_text_file(dir / std::format("{}.mtl", base), rct3::ovl::write_mtl(mesh));
    }

    struct MeshExport
    {
        usize written { };
        usize failed { }; ///< Unreadable, or a file could not be written
    };

    // Writes every static shape and bone shape (rest pose) of one part.
    MeshExport export_part_meshes(std::filesystem::path dir, std::string_view prefix, const rct3::ovl::Overlay* overlay, const Part* part)
    {
        MeshExport counts;
        for (const auto& item : rct3::ovl::read_static_shapes(overlay, part))
        {
            if (!item.shape)
            {
                ++counts.failed;
                out.error("  {} <unreadable static shape>", item.name);
                continue;
            }
            const auto mesh = rct3::ovl::mesh_from_static_shape(&*item.shape);
            if (export_mesh(dir, prefix, item.name, "shs", &mesh))
                ++counts.written;
            else
                ++counts.failed;
        }
        for (const auto& item : rct3::ovl::read_bone_shapes(overlay, part))
        {
            if (!item.shape)
            {
                ++counts.failed;
                out.error("  {} <unreadable bone shape>", item.name);
                continue;
            }
            const auto mesh = rct3::ovl::mesh_from_bone_shape(&*item.shape);
            if (export_mesh(dir, prefix, item.name, "bsh", &mesh))
                ++counts.written;
            else
                ++counts.failed;
        }
        return counts;
    }
} // namespace

int main(int argc, char** argv)
{
    const rct3::logging::Config config { .memory_capacity = 0, .plain = true };
    rct3::logging::configure(&config);

    // 1. Read the arguments: listing flags, the two export folders and one path.
    Options opt;
    const char* path = nullptr;
    const char* tex_export_dir = nullptr;
    const char* obj_dir = nullptr;
    bool several_paths = false;
    for (i32 i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        const bool has_value = i + 1 < argc;
        if (const auto listing = std::ranges::find(kListingFlags, arg, &ListingFlag::flag); listing != kListingFlags.end())
            opt.*listing->listing = true;
        else if (arg == "--tex-export" && has_value)
            tex_export_dir = argv[++i];
        else if (arg == "--obj" && has_value)
            obj_dir = argv[++i];
        else if (!path)
            path = argv[i];
        else
        {
            several_paths = true;
            break;
        }
    }
    if (!path || several_paths)
    {
        out.error("usage: {} [--symbols] [--loaders] [--text] [--sound] [--ftx] [--shs] [--svd] [--ban] [--bsh] [--flt] [--btbl] [--gsi] [--psi] [--tex] [--fct] [--flic] [--int] [--spl] [--san] [--modelanim] [--mdl] [--wad] [--was] [--ssk] [--mam] [--tks] [--trr] [--ric] [--rit] [--anr] [--sta] [--sat] [--tex-export DIR|-] [--obj DIR] PATH", argv[0]);
        out.error("scenery types: [--sid] [--cid] [--ced] [--rcg] [--ter] [--ptd] [--qtd] [--pty] [--enc] [--chg] [--vwg] [--ent] [--mms] [--asd] [--wai] [--fence] [--ppg] [--prt] [--phd] [--sal]");
        return 2;
    }

    // 2. Load the pair.
    const std::filesystem::path file = path;
    auto overlay = rct3::ovl::Overlay::load(&file);
    if (!overlay)
    {
        out.error("{}: {}", path, rct3::ovl::to_string(overlay.error()));
        return 1;
    }
    const auto unique = overlay->unique();

    // 3. The structure of each part, with the listings asked for.
    print_part("common", &*overlay, &overlay->common(), &opt);
    if (unique)
        print_part("unique", &*overlay, &*unique, &opt);
    else
        out.info("== unique\n(none)");

    // 4. Decode the pictures, and write them when given a folder.
    if (tex_export_dir)
    {
        const TextureExport to {
            .folder = std::string_view(tex_export_dir) == "-" ? std::nullopt : std::optional<std::string>(tex_export_dir),
            .stem = std::filesystem::path(path).stem().string(),
        };
        if (to.folder)
            std::filesystem::create_directories(*to.folder);
        export_textures("common", &*overlay, &overlay->common(), &to);
        if (unique)
            export_textures("unique", &*overlay, &*unique, &to);
    }

    // 5. Scenery and placement item types.
    print_scenery_types("common", &*overlay, &overlay->common(), &opt);
    if (unique)
        print_scenery_types("unique", &*overlay, &*unique, &opt);

    // 6. Write the meshes as OBJ, named after the pair's stem.
    if (obj_dir)
    {
        std::error_code ec;
        std::filesystem::create_directories(obj_dir, ec);
        if (ec)
        {
            out.error("{}: {}", obj_dir, ec.message());
            return 1;
        }
        std::string stem = std::filesystem::path(path).filename().string();
        for (const std::string_view suffix : { ".common.ovl", ".unique.ovl", ".ovl" })
        {
            if (stem.size() > suffix.size() && stem.ends_with(suffix))
            {
                stem.resize(stem.size() - suffix.size());
                break;
            }
        }
        const MeshExport common = export_part_meshes(obj_dir, std::format("{}_c", stem), &*overlay, &overlay->common());
        const MeshExport unique_part = unique ? export_part_meshes(obj_dir, std::format("{}_u", stem), &*overlay, &*unique) : MeshExport { };
        const usize failed = common.failed + unique_part.failed;
        out.info("exported meshes {:d} ({:d} failed)", common.written + unique_part.written, failed);
        if (failed != 0)
            return 1;
    }
    return 0;
}
