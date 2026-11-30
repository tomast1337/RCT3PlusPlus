// SPDX-License-Identifier: GPL-3.0-or-later
//
// OVL archives: the container that holds most of the game's content (textures, models, rides, scenery,
// interface skins, text). This parser reads the container, how an archive is laid out and how its parts point
// at each other; what each item type holds inside its data is read by the item parsers next to it. `ovl-dump`
// prints what this reads. Every claim here holds for all the archives in a full install; where we do not know
// what a field means, we say so.
//
// Conventions: all numbers are little-endian. A short string is a u16 length followed by that many bytes, with
// no terminator. A C string is bytes up to and including a zero byte. Offsets in tables are from the start of
// the structure they describe.
//
// Archives come in pairs with the same base name: `Name.common.ovl` holds the string table and the parts other
// archives may share, `Name.unique.ovl` the rest. The two are loaded as one, and their data blocks share one
// address space (see `AddressSpace`): a pointer in either file may name data in either. Item names, for example,
// usually sit in the common file's string table even when the item itself is in the unique file.
//
// Three versions occur, 1, 4 and 5 (`OvlLayout`): the same skeleton in all three, with fields added in the later
// ones. A file is these sections, in this order:
//  1. header (`Header`, `parse_header`);
//  2. two reference lists (`Header::external_refs`, `Header::secondary_refs`);
//  3. the loader list (`Loader`), and in version 5 the symbol counts;
//  4. the block list (`BlockType`);
//  5. extra header data, versions 4 and 5 (`File::unknown_bytes`, `File::unknown_words`);
//  6. the block data (`Block`);
//  7. the relocation table (`File::relocations`);
//  8. stream relocation tables, versions 4 and 5 (`StreamRelocation`);
//  9. extra data chunks (`Chunk`, `read_loaders`);
// 10. trailing bytes: authoring metadata, see `LoaderTable::end_offset`.
//
// Block type 2 holds three tables, each an array of fixed-size rows filling its block exactly: the symbol table
// in block 0 (`Symbol`), the loader table in block 1 (`LoaderEntry`) and the reference table in block 2
// (`Reference`). Block type 0 holds the string table, C strings. The other blocks hold item data, reached
// through those tables.
//
// A small invented example, a version 5 common file holding one texture's name:
//  - header: the magic, flags, version 5, the skipped word, stream count 0, second value 0;
//  - both reference lists empty;
//  - one loader: family FGDK, name FlexiTexture, type 1, tag ftx; then the symbol count row (loader 0, 1 symbol);
//  - block list: type 0 has one block of 10 bytes, "Brick:ftx" and its zero byte; type 2 has one 16-byte block,
//    the symbol table; the other types have none;
//  - block data: the string at address 0, the symbol table at address 10, its one row naming address 0;
//  - a relocation table listing address 10, the row's name field.
// Its unique file would start its blocks at address 26, the common file's data size.
//
// Other projects have documented this format before us, among them the RCT3 Importer's archive dumper and the
// open-rct3 project. Where they disagree with this description, the game's files decide.
#pragma once

#include "core/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ovl
{

    /// One entry of the loader list, which follows the two reference lists: a u32 count, then one entry per item
    /// type the archive contains, as three short strings and a u32 in the order of the fields below (family,
    /// type name, type id, tag).
    struct Loader
    {
        std::string loader; ///< Family the type belongs to, e.g. "FGDK", "RCT3"
        std::string name;   ///< Type name, e.g. "FlexiTexture"
        u32 loader_type;    ///< Numeric type id of the item's loader
        std::string tag;    ///< The short name used after item names, e.g. "ftx"
        /// v5 only, 0 otherwise. A table follows the loader list with one row per entry: a u32 index into the list
        /// and a u32 count of symbols of that type. Rows are matched by their index, not by their position.
        u32 symbol_count = 0;
    };

    /// OVL file layout, by how its data is split into streams; the header stores it as a version number.
    /// Later layouts also grow item records.
    enum class OvlLayout : u32
    {
        NoStream = 1,    ///< data only, no extra streams
        OneStream = 4,   ///< one extra data stream
        ManyStreams = 5, ///< a stream count in the header, plus per-loader symbol counts
    };

    /// The header: 4 bytes of magic (the letters FGRK), a u8 of flags, 3 bytes of padding and the u32 version.
    /// Versions 4 and 5 then have one more u32, which held 16 in every file we read and which the parser skips.
    /// Version 5 then has two i16, `stream_count` and `extra_flag`. When the stream count is not 0, a self-sized
    /// stream block follows: a u32 size counted from the start of the block (at least 16), two u32 that we have
    /// only seen as 0, a C string tag (possibly empty), and padding up to the size. Version 4 files always have one
    /// stream, version 1 files none.
    ///
    /// The two reference lists name other archives this one depends on, each a u32 count followed by that many
    /// short strings. How the game uses the second list is unknown.
    struct Header
    {
        u8 flags = 0; ///< Purpose unknown; version 1 files have 0
        OvlLayout layout = OvlLayout::NoStream;
        i16 stream_count = 0;   ///< ManyStreams only: number of data streams, usually 0
        i16 extra_flag = 0;     ///< ManyStreams only, purpose unknown
        std::string stream_tag; ///< ManyStreams with streams only; may be empty
        std::vector<std::string> external_refs;
        std::vector<std::string> secondary_refs;
        std::vector<Loader> loaders;
        usize end_offset = 0; ///< Stream position after the loader (and v5 symbol count) tables
    };

    enum class Error
    {
        Truncated,
        BadMagic,
        UnsupportedVersion,
        BadStreamBlock,
        BadLoaderIndex,
        ImplausibleCount,
        BadSymbolTable,
        BadLoaderTable,
        BadReferenceTable,
        Io,          ///< A file could not be read
        MissingFile, ///< A required file of a common/unique pair does not exist
    };

    [[nodiscard]] const char* to_string(Error e) noexcept;

    /// Parses the header and type section of an OVL file held in memory.
    [[nodiscard]] std::expected<Header, Error> parse_header(std::span<const std::byte> data);

    /// Block types are always 0..8. Type 0 holds the string table, type 2 the symbol table.
    inline constexpr usize kBlockTypeCount = 9;

    /// One data block. Offsets are positions in the file's own relative address space, which starts at 0 at
    /// the first block of type 0 and grows in type then block order.
    struct Block
    {
        u32 size = 0;
        u32 relative_offset = 0; ///< Start of the block in the relative address space
        usize file_offset = 0;   ///< Start of the block bytes in the file
    };

    /// One entry of the block list, which has one per block type in order: a u32 number of blocks, the two
    /// unknown words where present, then (versions 4 and 5) a u32 size per block. Version 1 has no sizes here:
    /// each block's size is a u32 just before that block's data.
    ///
    /// The block data is the blocks' bytes in block type order and, within a type, in block order. This order
    /// also gives every block its place in the address space: the first block starts at the file's base address
    /// (0 for a common file) and each next block starts where the one before ended.
    struct BlockType
    {
        u32 unknown = 0; ///< Present for version > 1, purpose unknown
        u32 extra = 0;   ///< v5 with a sub-version block only, purpose unknown
        std::vector<Block> blocks;
    };

    /// Where a relative address falls.
    struct BlockLocation
    {
        usize type;
        usize index;
        u32 offset; ///< Byte offset inside the block
    };

    /// A relocation of a streamed data section: the 32-bit pointer at `location` is set to `value`. Both are
    /// addresses in the shared address space.
    struct StreamRelocation
    {
        u32 location = 0;
        u32 value = 0;
    };

    /// Everything up to and including the relocation tables. Loader extra data chunks that follow are not
    /// parsed by `parse`, see `read_loaders`.
    struct File
    {
        Header header;
        std::array<BlockType, kBlockTypeCount> block_types;

        /// Extra header data after the block list: v4 has two u32, v5 a u32 byte count and that many bytes, then a
        /// u32 word count and that many u32. Purpose unknown.
        std::vector<std::byte> unknown_bytes;
        std::vector<u32> unknown_words;

        u32 data_size = 0; ///< Total bytes of all blocks, the size of the relative address space
        /// The relocation table: a u32 count, then that many u32 addresses. Each is the location of a 32-bit field
        /// in the block data that holds another address; a loader turns these into real pointers when it places
        /// the blocks in memory.
        std::vector<u32> relocations;
        /// One table per data stream (v4: one, v5: `header.stream_count`, v1: none). Each is a u32 count, then
        /// that many pairs of u32: the address of a field, and the address it should hold.
        std::vector<std::vector<StreamRelocation>> stream_relocations;
        usize end_offset = 0; ///< Stream position after the last relocation table

        /// Finds the block holding `address`, or nothing when it is outside every block.
        ///
        /// A unique file shares one address space with its common file and starts where the common file's
        /// data ends. Pass the common file's `data_size` as `base` to locate addresses of the unique file.
        /// The bytes of an address are found by subtracting the base and taking the block whose range
        /// (start <= address < start + size) holds it: they are at that block's position in the file plus the
        /// distance from the block's start. An address below the unique file's base belongs to the common file.
        [[nodiscard]] std::optional<BlockLocation> locate(u32 address, u32 base = 0) const noexcept;
    };

    /// Parses a whole OVL file's structure. Block bytes are not copied, use `Block::file_offset`.
    [[nodiscard]] std::expected<File, Error> parse(std::span<const std::byte> data);

    /// Files that share one address space: a common file at base 0 and, optionally, its unique file starting
    /// where the common data ends. Pointers inside either file can name data in either. Holds non-owning
    /// references, so the files and their bytes must outlive it.
    class AddressSpace
    {
    public:
        /// Registers `file`, whose first block sits at address `base`.
        void add(const File& file, std::span<const std::byte> bytes, u32 base);

        /// `length` bytes at `address`, if they lie inside a single block.
        [[nodiscard]] std::optional<std::span<const std::byte>> bytes_at(u32 address, usize length) const noexcept;

        /// NUL-terminated string at `address`, if it ends inside its block.
        [[nodiscard]] std::optional<std::string_view> cstring_at(u32 address) const noexcept;

        /// UTF-16 little-endian string at `address`, up to a 16-bit NUL that must lie inside the same block.
        /// The terminator is not part of the result. Code units are not validated.
        [[nodiscard]] std::optional<std::u16string> utf16_at(u32 address) const;

    private:
        struct Entry
        {
            const File* file;
            std::span<const std::byte> bytes;
            u32 base;
        };
        std::vector<Entry> entries_;
    };

    /// One row of the symbol table (block type 2, block 0), one per named item. Rows are 12 bytes in v1 (u32 name
    /// address, u32 data, u32 is-pointer flag) and 16 bytes later (u32 name address, u32 data, u16 is-pointer
    /// flag, u16 unknown, u32 hash).
    struct Symbol
    {
        u32 name_address = 0;
        u32 data = 0; ///< Address of the data when `is_pointer`, otherwise the value itself
        bool is_pointer = false;
        u16 unknown = 0; ///< v4/v5 only
        u32 hash = 0;    ///< v4/v5 only
        /// Full stored text, a C string of the form "Name:tag" where the tag is a loader's tag, e.g. "Wall:ftx".
        /// Empty if the pointer is bad.
        std::string_view name;
    };

    /// Splits "Name:tag" at the last colon. A name without a colon has an empty tag.
    struct SymbolName
    {
        std::string_view name;
        std::string_view tag;
    };
    [[nodiscard]] SymbolName split_symbol_name(std::string_view full) noexcept;

    /// Reads `file`'s symbol table. Names are resolved through `space`, which must contain `file` and, for
    /// a unique file, its common file, because names usually live in the common file's string table.
    /// The returned `name` views point into `bytes` and live as long as it does.
    [[nodiscard]] std::expected<std::vector<Symbol>, Error> read_symbols(const File& file, std::span<const std::byte> bytes, const AddressSpace& space);

    /// One row of the reference table (block type 2, block 2): the 32-bit field at `location` names an item
    /// that another file or another part of this one provides, by symbol name (for example "Wall:ftx"): the item
    /// the field should point at once both are loaded. Rows are 12 bytes in v1 (field address, name address,
    /// owner, each u32) and 16 bytes later, with a u32 hash added.
    struct Reference
    {
        u32 location = 0;      ///< Address of the field that holds the reference
        u32 name_address = 0;  ///< Address of the referenced item's full symbol name
        u32 owner = 0;         ///< Address next to the loader row of the item the field belongs to
        u32 hash = 0;          ///< v4/v5 only
        std::string_view name; ///< Full symbol name. Empty if the pointer is bad.
    };

    /// Reads `file`'s reference table. Rows are 12 bytes in v1 and 16 bytes later. A file without the table
    /// has no references. Names are resolved through `space` as in `read_symbols`.
    [[nodiscard]] std::expected<std::vector<Reference>, Error> read_references(const File& file, std::span<const std::byte> bytes, const AddressSpace& space);

    /// One 20-byte row of the loader table (block type 2, block 1), one per loaded item: ties it to its type
    /// handler. The fields are u32 in this order, except that in v5 `extra_count` is only the low 16 bits of its
    /// word and `unknown` the high 16.
    struct LoaderEntry
    {
        u32 loader_type = 0;        ///< Index into Header::loaders
        u32 data = 0;               ///< Address of the item's data
        u32 extra_count = 0;        ///< Number of extra data chunks that follow the relocations
        u16 unknown = 0;            ///< v5 only: upper half of the field holding extra_count, purpose unknown
        u32 symbol_address = 0;     ///< Address of the item's symbol row, or 0
        u32 symbols_to_resolve = 0; ///< Number of the item's references to resolve
    };

    /// An extra data chunk: raw data some items carry outside the blocks, right after the relocation tables.
    /// Each is stored as a u32 size followed by that many bytes; the loader table says how many chunks belong to
    /// each item, in loader table order.
    struct Chunk
    {
        usize file_offset = 0;
        u32 size = 0;
    };

    struct LoaderTable
    {
        std::vector<LoaderEntry> entries;
        std::vector<std::vector<Chunk>> extra; ///< Chunks per entry, same order as `entries`
        usize end_offset = 0;                  ///< First byte after the chunk stream
    };

    /// Reads the loader table and the extra data chunk stream that follows the relocation table.
    ///
    /// Every file has more bytes after the chunks, from a few hundred bytes to several megabytes. They are
    /// authoring metadata that the game does not read when it loads the file: records that name the source files
    /// an item was built from (as text paths on the artists' machines, repeated in a small table format that
    /// starts with the word "FilesAndLines"), and in some files the name of a texture tool. They can be ignored
    /// or dropped safely: stop at `end_offset` and do not insist that the file ends there.
    [[nodiscard]] std::expected<LoaderTable, Error> read_loaders(const File& file, std::span<const std::byte> bytes);

} // namespace rct3::ovl
