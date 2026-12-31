// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/texture/texture.hpp"

#include "core/types.hpp"
#include "ovl/reference_names.hpp"

#include <cstring>

namespace rct3::ovl::texture
{

    namespace
    {

        constexpr std::string_view kTextureTag = "tex";
        constexpr std::string_view kStyleTag = "txs";
        // Where the fields sit. Two shipped items use an older, packed record: the leading table is sixteen
        // bytes instead of sixteen u16, so everything after it sits 0x10 earlier.
        struct Layout
        {
            usize header_size = 0; ///< Up to and including the node pointer
            usize table_entry = 0; ///< Bytes per value of the leading table
            u16 table_value = 0;
            usize parameters = 0;
            usize style = 0;
            usize counts = 0;
            usize node = 0;
        };
        constexpr Layout kLayout { .header_size = 0x38, .table_entry = 2, .table_value = 7, .parameters = 0x20, .style = 0x2c, .counts = 0x30, .node = 0x34 };
        constexpr Layout kPackedLayout { .header_size = 0x28, .table_entry = 1, .table_value = 6, .parameters = 0x10, .style = 0x1c, .counts = 0x20, .node = 0x24 };
        constexpr usize kNodeSize = 12;

        u32 u32_at(std::span<const std::byte> b, usize at)
        {
            u32 v = 0;
            std::memcpy(&v, b.data() + at, sizeof v);
            return v;
        }

        u16 u16_at(std::span<const std::byte> b, usize at)
        {
            u16 v = 0;
            std::memcpy(&v, b.data() + at, sizeof v);
            return v;
        }

        std::optional<Texture> read_texture(const AddressSpace* space, const ReferenceNames* refs, u32 address)
        {
            // Read as much as the smaller packed record first: its leading bytes tell which layout this is.
            const auto packed = space->bytes_at(address, kPackedLayout.header_size);
            if (!packed)
                return std::nullopt;
            const Layout* layout = &kLayout;
            if (std::to_integer<u8>((*packed)[0]) == kPackedLayout.table_value && std::to_integer<u8>((*packed)[1]) == kPackedLayout.table_value)
                layout = &kPackedLayout;
            const auto raw = space->bytes_at(address, layout->header_size);
            if (!raw)
                return std::nullopt;

            Texture texture;
            for (usize i = 0; i < texture.table.size(); ++i)
            {
                if (layout->table_entry == 1)
                    texture.table[i] = std::to_integer<u8>((*raw)[i]);
                else
                    texture.table[i] = u16_at(*raw, i * 2);
                if (texture.table[i] != layout->table_value)
                    return std::nullopt;
            }
            for (usize i = 0; i < texture.parameters.size(); ++i)
            {
                texture.parameters[i] = u32_at(*raw, layout->parameters + i * 4);
            }
            texture.style = refs->find(address + layout->style, kStyleTag);
            texture.first = u16_at(*raw, layout->counts);
            texture.count = u16_at(*raw, layout->counts + 2);

            // A pointer to a cell that holds the address of the node, or 0.
            if (const u32 cell_address = u32_at(*raw, layout->node); cell_address != 0)
            {
                const auto cell = space->bytes_at(cell_address, 4);
                if (!cell)
                    return std::nullopt;
                const auto node = space->bytes_at(u32_at(*cell, 0), kNodeSize);
                if (!node)
                    return std::nullopt;
                TextureNode out;
                out.address = u32_at(*cell, 0);
                out.first = u32_at(*node, 0);
                out.second = u32_at(*node, 4);
                std::memcpy(&out.scale, node->data() + 8, sizeof out.scale);
                texture.node = out;
            }
            return texture;
        }

    } // namespace

    std::vector<TextureItem> read_textures(const Overlay* overlay, const Part* part)
    {
        const AddressSpace space = overlay->space();
        const ReferenceNames refs(part, &space);

        std::vector<TextureItem> items;
        for (const auto& symbol : part->symbols)
        {
            if (!symbol.is_pointer)
                continue;
            const SymbolName parts = split_symbol_name(symbol.name);
            if (parts.tag != kTextureTag)
                continue;
            items.push_back({ parts.name, read_texture(&space, &refs, symbol.data) });
        }
        return items;
    }

} // namespace rct3::ovl::texture