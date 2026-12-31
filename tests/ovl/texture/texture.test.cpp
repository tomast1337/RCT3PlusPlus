// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/texture/texture.hpp"

#include "../builder.hpp"
#include "core/types.hpp"

#include <bit>
#include <cstdint>
#include <doctest/doctest.h>
#include <string>
#include <vector>

using namespace rct3::test;
using rct3::ovl::Overlay;
using rct3::ovl::texture::read_textures;

namespace
{

    // Name block, 16 bytes: "T:tex" 0, "Sty:txs" 6. The structure block follows at address 16.
    constexpr u32 kBase = 16;
    constexpr u32 kNameStyle = 6;

    // Offsets inside the structure block.
    constexpr u32 kHeader = 0; // 56 bytes, the last word is the node cell pointer
    constexpr u32 kCell = 56;  // pointer to the node
    constexpr u32 kNode = 60;  // 12 bytes
    constexpr u32 kEnd = 72;

    void words(std::vector<std::byte>* out, std::initializer_list<u32> values)
    {
        for (auto v : values)
            append_u32(out, v);
    }

    std::vector<std::byte> names()
    {
        std::string text("T:tex\0Sty:txs\0", 14);
        text.resize(16, '\0');
        return bytes_of_string(text);
    }

    std::vector<std::byte> symbol_row()
    {
        std::vector<std::byte> out;
        words(&out, { 0, kBase + kHeader });
        append_u16(&out, 1);
        append_u16(&out, 0xFFFF);
        append_u32(&out, 0);
        return out;
    }

    std::vector<std::byte> reference_row(u32 style_field = 0x2c)
    {
        std::vector<std::byte> out;
        words(&out, { kBase + kHeader + style_field, kNameStyle, 0, 0 });
        return out;
    }

    std::vector<std::byte> structure(u32 table_value = 7, u32 cell = kBase + kCell, u32 node_address = kBase + kNode)
    {
        std::vector<std::byte> out;
        for (i32 i = 0; i < 16; ++i)
            append_u16(&out, static_cast<u16>(table_value));
        words(&out, { 1, 8, 16, 0 });                      // parameters and the style field
        append_u16(&out, 1);                               // first
        append_u16(&out, 2);                               // count
        words(&out, { cell });                             // node cell pointer
        words(&out, { node_address });                     // the cell
        words(&out, { 0, 12, std::bit_cast<u32>(30.0f) }); // the node
        REQUIRE(out.size() == kEnd);
        return out;
    }

    // The older packed record: sixteen bytes of 6, then the same fields 0x10 earlier, then its cell and node.
    constexpr u32 kPackedCell = 40;
    constexpr u32 kPackedNode = 44;

    std::vector<std::byte> packed_structure()
    {
        std::vector<std::byte> out(16, std::byte { 6 });
        words(&out, { 1, 20, 16, 0 }); // parameters and the style field
        append_u16(&out, 1);           // first
        append_u16(&out, 0);           // count
        words(&out, { kBase + kPackedCell, kBase + kPackedNode });
        words(&out, { 0, 1, std::bit_cast<u32>(1.0f) });
        REQUIRE(out.size() == kPackedNode + 12);
        return out;
    }

    Overlay make(std::vector<std::byte> block, u32 style_field = 0x2c)
    {
        auto overlay = Overlay::from_bytes(build_file(5, { { names() }, { block }, { symbol_row(), { }, reference_row(style_field) } }, { }), std::nullopt);
        REQUIRE(overlay.has_value());
        return std::move(*overlay);
    }

} // namespace

TEST_CASE("textures expose parameters, style and node")
{
    const auto overlay = make(structure());
    const auto items = read_textures(&overlay, &overlay.common());
    REQUIRE(items.size() == 1);
    CHECK(items[0].name == "T");
    REQUIRE(items[0].texture.has_value());

    const auto& t = *items[0].texture;
    CHECK(t.table[0] == 7);
    CHECK(t.table[15] == 7);
    CHECK(t.parameters[0] == 1);
    CHECK(t.parameters[1] == 8);
    CHECK(t.parameters[2] == 16);
    CHECK(t.style == "Sty");
    CHECK(t.first == 1);
    CHECK(t.count == 2);
    REQUIRE(t.node.has_value());
    CHECK(t.node->address == kBase + kNode);
    CHECK(t.node->first == 0);
    CHECK(t.node->second == 12);
    CHECK(t.node->scale == 30.0f);
}

TEST_CASE("textures in the older packed record read the same fields")
{
    const auto overlay = make(packed_structure(), 0x1c);
    const auto items = read_textures(&overlay, &overlay.common());
    REQUIRE(items.size() == 1);
    REQUIRE(items[0].texture.has_value());

    const auto& t = *items[0].texture;
    CHECK(t.table[0] == 6);
    CHECK(t.table[15] == 6);
    CHECK(t.parameters[1] == 20);
    CHECK(t.style == "Sty");
    CHECK(t.first == 1);
    CHECK(t.count == 0);
    REQUIRE(t.node.has_value());
    CHECK(t.node->address == kBase + kPackedNode);
    CHECK(t.node->second == 1);
}

TEST_CASE("texture edge cases")
{
    SUBCASE("no node pointer means no node")
    {
        const auto overlay = make(structure(7, 0));
        const auto items = read_textures(&overlay, &overlay.common());
        REQUIRE(items.size() == 1);
        REQUIRE(items[0].texture.has_value());
        CHECK_FALSE(items[0].texture->node.has_value());
    }

    SUBCASE("a node that leaves its block makes the texture unreadable")
    {
        const auto overlay = make(structure(7, kBase + kCell, kBase + kEnd - 4));
        const auto items = read_textures(&overlay, &overlay.common());
        REQUIRE(items.size() == 1);
        CHECK_FALSE(items[0].texture.has_value());
    }

    SUBCASE("a different table value is another record layout and is refused")
    {
        const auto overlay = make(structure(6));
        const auto items = read_textures(&overlay, &overlay.common());
        REQUIRE(items.size() == 1);
        CHECK_FALSE(items[0].texture.has_value());
    }

    SUBCASE("a record shorter than its header is unreadable")
    {
        auto block = structure();
        block.resize(40);
        const auto overlay = make(block);
        const auto items = read_textures(&overlay, &overlay.common());
        REQUIRE(items.size() == 1);
        CHECK_FALSE(items[0].texture.has_value());
    }
}
