// SPDX-License-Identifier: GPL-3.0-or-later
#include "image/png_encoder.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <fstream>
#include <limits>
#include <span>
#include <string_view>
#include <system_error>

namespace rct3::image
{

    namespace
    {

        constexpr std::array<u32, 256> kCrcTable = [] {
            std::array<u32, 256> table { };
            for (u32 n = 0; n < 256; ++n)
            {
                u32 c = n;
                for (i32 k = 0; k < 8; ++k)
                    c = (c & 1) != 0 ? 0xedb88320u ^ (c >> 1) : c >> 1;
                table[n] = c;
            }
            return table;
        }();

        u32 crc32(std::span<const std::byte> bytes)
        {
            u32 c = 0xffffffffu;
            for (const std::byte b : bytes)
                c = kCrcTable[(c ^ std::to_integer<u32>(b)) & 0xff] ^ (c >> 8);
            return c ^ 0xffffffffu;
        }

        void put_u32(std::vector<std::byte>* out, u32 v)
        {
            for (i32 shift = 24; shift >= 0; shift -= 8)
                out->push_back(static_cast<std::byte>((v >> shift) & 0xff));
        }

        void put_chunk(std::vector<std::byte>* out, std::string_view type, std::span<const std::byte> data)
        {
            put_u32(out, static_cast<u32>(data.size()));
            const usize start = out->size();
            for (const char c : type)
                out->push_back(static_cast<std::byte>(c));
            out->insert(out->end(), data.begin(), data.end());
            put_u32(out, crc32(std::span(*out).subspan(start)));
        }

        /// Writes deflate's bits, least significant first, as it packs them.
        struct BitWriter
        {
            std::vector<std::byte>* out;
            u32 bits = 0;
            u32 count = 0;

            void put(u32 value, u32 n)
            {
                bits |= value << count;
                count += n;
                while (count >= 8)
                {
                    out->push_back(static_cast<std::byte>(bits & 0xff));
                    bits >>= 8;
                    count -= 8;
                }
            }

            /// A Huffman code, which deflate packs from its most significant bit.
            void code(u32 value, u32 n)
            {
                u32 reversed = 0;
                for (u32 i = 0; i < n; ++i)
                    reversed |= ((value >> i) & 1) << (n - 1 - i);
                put(reversed, n);
            }

            /// A literal byte or length symbol in the fixed codes.
            void symbol(u32 s)
            {
                if (s < 144)
                    code(0x30 + s, 8);
                else if (s < 256)
                    code(0x190 + s - 144, 9);
                else if (s < 280)
                    code(s - 256, 7);
                else
                    code(0xc0 + s - 280, 8);
            }
        };

        constexpr std::array<u16, 29> kLengthBase { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
        constexpr std::array<u8, 29> kLengthExtra { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
        constexpr std::array<u16, 30> kDistanceBase { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
        constexpr std::array<u8, 30> kDistanceExtra { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

        /// A zlib stream of `raw` in one deflate block of the fixed codes, repeats found by a hash of the next three
        /// bytes over the last 32 KiB. Smaller than the best encoders make, but a fraction of the stored size.
        std::vector<std::byte> deflate_zlib(std::span<const std::byte> raw)
        {
            constexpr usize kWindow = 32768;
            constexpr usize kHashBits = 15;
            constexpr i32 kChainTries = 16; // Earlier places with the same hash tried before taking the longest
            constexpr usize kNone = std::numeric_limits<usize>::max();
            std::vector<std::byte> out { std::byte { 0x78 }, std::byte { 0x01 } };
            BitWriter w { .out = &out };
            w.put(1, 1); // The last block
            w.put(1, 2); // of fixed codes
            std::vector<usize> head(usize { 1 } << kHashBits, kNone);
            std::vector<usize> prev(kWindow, kNone);
            const auto at = [&](usize i) { return std::to_integer<u32>(raw[i]); };
            const auto hash = [&](usize i) { return ((at(i) << 10) ^ (at(i + 1) << 5) ^ at(i + 2)) & ((1u << kHashBits) - 1); };
            const auto remember = [&](usize i) {
                if (i + 2 >= raw.size())
                    return;
                const u32 h = hash(i);
                prev[i % kWindow] = head[h];
                head[h] = i;
            };
            usize i = 0;
            while (i < raw.size())
            {
                usize best = 0;
                usize best_distance = 0;
                if (i + 2 < raw.size())
                {
                    usize candidate = head[hash(i)];
                    const usize most = std::min<usize>(258, raw.size() - i);
                    for (i32 tries = 0; tries < kChainTries && candidate != kNone && i - candidate <= kWindow - 1; ++tries)
                    {
                        usize n = 0;
                        while (n < most && raw[candidate + n] == raw[i + n])
                            ++n;
                        if (n > best)
                        {
                            best = n;
                            best_distance = i - candidate;
                            if (n == most)
                                break;
                        }
                        const usize earlier = prev[candidate % kWindow];
                        if (earlier == kNone || earlier >= candidate)
                            break;
                        candidate = earlier;
                    }
                }
                if (best < 3)
                {
                    w.symbol(at(i));
                    remember(i);
                    ++i;
                    continue;
                }
                const auto length = static_cast<usize>(std::ranges::upper_bound(kLengthBase, best) - kLengthBase.begin() - 1);
                w.symbol(257 + static_cast<u32>(length));
                w.put(static_cast<u32>(best - kLengthBase[length]), kLengthExtra[length]);
                const auto distance = static_cast<usize>(std::ranges::upper_bound(kDistanceBase, best_distance) - kDistanceBase.begin() - 1);
                w.code(static_cast<u32>(distance), 5);
                w.put(static_cast<u32>(best_distance - kDistanceBase[distance]), kDistanceExtra[distance]);
                for (usize k = 0; k < best; ++k)
                    remember(i + k);
                i += best;
            }
            w.symbol(256);
            w.put(0, 7); // Pads the last byte

            u32 a = 1;
            u32 b = 0;
            for (const std::byte v : raw)
            {
                a = (a + std::to_integer<u32>(v)) % 65521;
                b = (b + a) % 65521;
            }
            put_u32(&out, (b << 16) | a);
            return out;
        }

    } // namespace

    std::vector<std::byte> encode_png(const ovl::texture::RgbaImage* image)
    {
        const usize row = usize { image->width } * 4;
        if (image->width == 0 || image->height == 0 || image->pixels.size() < row * image->height)
            return { };

        // Each row starts with its filter: the one of PNG's five whose bytes add up smallest, taken as signed, which
        // most often packs best.
        std::vector<std::byte> raw;
        raw.reserve((row + 1) * image->height);
        std::array<std::vector<u8>, 5> tried;
        for (std::vector<u8>& t : tried)
            t.resize(row);
        for (u32 y = 0; y < image->height; ++y)
        {
            const u8* line = image->pixels.data() + row * y;
            const u8* above = y > 0 ? line - row : nullptr;
            for (usize i = 0; i < row; ++i)
            {
                const i32 left = i >= 4 ? line[i - 4] : 0;
                const i32 up = above != nullptr ? above[i] : 0;
                const i32 corner = above != nullptr && i >= 4 ? above[i - 4] : 0;
                const i32 guess = left + up - corner;
                const i32 to_left = std::abs(guess - left), to_up = std::abs(guess - up), to_corner = std::abs(guess - corner);
                const i32 paeth = to_left <= to_up && to_left <= to_corner ? left : to_up <= to_corner ? up : corner;
                tried[0][i] = line[i];
                tried[1][i] = static_cast<u8>(line[i] - left);
                tried[2][i] = static_cast<u8>(line[i] - up);
                tried[3][i] = static_cast<u8>(line[i] - (left + up) / 2);
                tried[4][i] = static_cast<u8>(line[i] - paeth);
            }
            const auto cost = [](const std::vector<u8>& t) {
                u64 sum = 0;
                for (const u8 v : t)
                    sum += static_cast<u64>(std::abs(static_cast<i32>(static_cast<i8>(v))));
                return sum;
            };
            const auto filter = static_cast<usize>(std::ranges::min_element(tried, { }, cost) - tried.begin());
            raw.push_back(static_cast<std::byte>(filter));
            for (const u8 v : tried[filter])
                raw.push_back(static_cast<std::byte>(v));
        }

        std::vector<std::byte> out;
        for (const u8 v : std::to_array<u8>({ 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' }))
            out.push_back(static_cast<std::byte>(v));
        std::vector<std::byte> header;
        put_u32(&header, image->width);
        put_u32(&header, image->height);
        // 8 bits per channel, colour type 6 (RGBA), deflate, adaptive filtering, no interlace.
        for (const u8 v : std::to_array<u8>({ 8, 6, 0, 0, 0 }))
            header.push_back(static_cast<std::byte>(v));
        put_chunk(&out, "IHDR", header);
        put_chunk(&out, "IDAT", deflate_zlib(raw));
        put_chunk(&out, "IEND", { });
        return out;
    }

    std::expected<void, std::string> save_png(const std::filesystem::path* path, const ovl::texture::RgbaImage* image)
    {
        const std::vector<std::byte> bytes = encode_png(image);
        if (bytes.empty())
            return std::unexpected("empty image");
        std::ofstream file(*path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!file)
            return std::unexpected(std::format("cannot write {}", path->string()));
        return { };
    }

    std::expected<std::filesystem::path, std::string> save_numbered_png(const std::filesystem::path* folder, std::string_view named, const ovl::texture::RgbaImage* image)
    {
        // Prefixes carry names players type, so nothing in them may lead out of the folder or upset a file system.
        std::string prefix { named };
        for (char& c : prefix)
            if (static_cast<unsigned char>(c) < 0x80 && !std::isalnum(static_cast<unsigned char>(c)) && c != ' ' && c != '-' && c != '_')
                c = '_';
        const std::vector<std::byte> bytes = encode_png(image);
        if (bytes.empty())
            return std::unexpected("empty image");
        u32 highest = 0;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(*folder, ec))
        {
            const std::string name = entry.path().filename().string();
            if (!name.starts_with(prefix) || !name.ends_with(".png"))
                continue;
            const std::string_view digits = std::string_view(name).substr(prefix.size(), name.size() - prefix.size() - 4);
            u32 n = 0;
            const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), n);
            if (error == std::errc { } && end == digits.data() + digits.size() && !digits.empty())
                highest = std::max(highest, n);
        }
        if (ec)
            return std::unexpected(std::format("cannot read {}: {}", folder->string(), ec.message()));
        // A file made since the folder was read is passed over rather than replaced.
        constexpr i32 kTries = 16;
        for (u32 n = highest + 1; n <= highest + kTries; ++n)
        {
            std::filesystem::path path = *folder / std::format("{}{:04}.png", prefix, n);
            std::ofstream file(path, std::ios::binary | std::ios::noreplace);
            if (!file.is_open())
                continue;
            file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (!file)
                return std::unexpected(std::format("cannot write {}", path.string()));
            return path;
        }
        return std::unexpected(std::format("cannot make a new file in {}", folder->string()));
    }

} // namespace rct3::image
