// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park file's container, shared by the parts that write and read its chunks (see park_file.hpp), and
// the rule that writes a value of the park's models into a chunk field by field:
//
//   bool, integers and enumerations  little-endian, at their own size (an enumeration at its underlying type's)
//   floats                           IEEE 754, little-endian
//   std::string                      u32 byte length, then UTF-8
//   std::vector                      u32 count, then each element
//   std::array, glm vectors and      each element; a std::vector<bool> a byte each
//   quaternions
//   std::bitset                      its bits, eight to a byte, the first lowest
//   std::optional                    u8 1 then the value, or u8 0; a member kept_as_minus_one.hpp names: the
//                                    value, or -1 for none, as the bare type it holds
//   std::variant                     u8 index of the alternative held, then its value (std::monostate: none)
//   a struct                         each member in the order declared; a unit (units/units.hpp) or an id
//                                    (core/id.hpp) as its number
//
// A chunk written this way starts with a u64 hash of its type's layout (the kinds above, nested), so a reader
// whose models have changed since the file was written refuses the chunk rather than misread it.
// Internal to src/parkfile.
#pragma once

#include "core/id.hpp"
#include "core/minus_one.hpp"
#include "core/types.hpp"
#include "parkfile/kept_as_minus_one.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <format>
#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace rct3::parkfile::detail
{

    inline constexpr std::array<char, 8> kMagic { 'R', '3', 'P', 'P', 'P', 'A', 'R', 'K' };
    inline constexpr usize kChunkHeader = 16;

    // ----- writing -----

    class Writer
    {
    public:
        void bytes(const void* data, usize size)
        {
            const auto* p = static_cast<const std::byte*>(data);
            out_.insert(out_.end(), p, p + size);
        }
        template<typename T> void number(T value)
        {
            if constexpr (std::is_floating_point_v<T>)
                number(std::bit_cast<std::conditional_t<sizeof(T) == 4, u32, u64>>(value));
            else
            {
                if constexpr (std::endian::native == std::endian::big)
                    value = std::byteswap(value);
                bytes(&value, sizeof value);
            }
        }
        void text(std::string_view s)
        {
            number(static_cast<u32>(s.size()));
            bytes(s.data(), s.size());
        }
        void vec3(glm::vec3 v)
        {
            number(v.x);
            number(v.y);
            number(v.z);
        }
        usize size() const
        {
            return out_.size();
        }
        /// Overwrites the eight bytes at `at` with `value`.
        void patch(usize at, u64 value)
        {
            if constexpr (std::endian::native == std::endian::big)
                value = std::byteswap(value);
            std::memcpy(out_.data() + at, &value, sizeof value);
        }
        std::vector<std::byte> take()
        {
            return std::move(out_);
        }

    private:
        std::vector<std::byte> out_;
    };

    // ----- reading -----

    /// Reads within a span; past its end, reads give zero and the reader is no longer ok.
    class Reader
    {
    public:
        explicit Reader(std::span<const std::byte> in)
            : in_(in)
        {
        }

        bool take(void* to, usize size)
        {
            if (size > in_.size() - at_)
            {
                ok_ = false;
                at_ = in_.size();
                std::memset(to, 0, size);
                return false;
            }
            std::memcpy(to, in_.data() + at_, size);
            at_ += size;
            return true;
        }
        template<typename T> T number()
        {
            if constexpr (std::is_floating_point_v<T>)
                return std::bit_cast<T>(number<std::conditional_t<sizeof(T) == 4, u32, u64>>());
            else
            {
                T value { };
                take(&value, sizeof value);
                if constexpr (std::endian::native == std::endian::big)
                    value = std::byteswap(value);
                return value;
            }
        }
        std::string text()
        {
            const auto size = number<u32>();
            if (size > left())
            {
                ok_ = false;
                at_ = in_.size();
                return { };
            }
            std::string s(size, '\0');
            take(s.data(), size);
            return s;
        }
        glm::vec3 vec3()
        {
            const f32 x = number<f32>();
            const f32 y = number<f32>();
            const f32 z = number<f32>();
            return { x, y, z };
        }
        std::span<const std::byte> slice(usize size)
        {
            if (size > left())
            {
                ok_ = false;
                at_ = in_.size();
                return { };
            }
            const auto s = in_.subspan(at_, size);
            at_ += size;
            return s;
        }
        usize left() const
        {
            return in_.size() - at_;
        }
        bool ok() const
        {
            return ok_;
        }
        /// Marks what was read as wrong, as running out does.
        void fail()
        {
            ok_ = false;
            at_ = in_.size();
        }

    private:
        std::span<const std::byte> in_;
        usize at_ = 0;
        bool ok_ = true;
    };

    /// Starts a chunk; returns where its length goes, filled in by end_chunk.
    inline usize begin_chunk(Writer* w, std::string_view tag, u32 version)
    {
        w->bytes(tag.data(), 4);
        w->number(version);
        const usize at = w->size();
        w->number(u64 { 0 });
        return at;
    }

    inline void end_chunk(Writer* w, usize length_at)
    {
        w->patch(length_at, w->size() - length_at - 8);
    }

    /// The magic, the format version and the number of chunks to come.
    void write_header(Writer* w, u32 chunks);

    /// Ends a file whose header and chunks are written: adds the checksum over them, and hands the bytes over.
    [[nodiscard]] std::vector<std::byte> finish_file(Writer* w);

    /// Checks the header and the checksum, and calls `chunk` with each chunk's tag, version and payload, in file
    /// order; stops at the first error, its own or the callback's. A chunk the callback reads past its end is an
    /// error; one it leaves unread is skipped (get_chunk refuses bytes left after the value it reads).
    std::expected<void, std::string> read_chunks(std::span<const std::byte> bytes, const std::function<std::expected<void, std::string>(std::string_view tag, u32 version, Reader& body)>& chunk);

    // ----- values field by field -----

    template<typename T> struct IsVector : std::false_type
    {
    };
    template<typename T> struct IsVector<std::vector<T>> : std::true_type
    {
    };
    template<typename T> struct IsOptional : std::false_type
    {
    };
    template<typename T> struct IsOptional<std::optional<T>> : std::true_type
    {
    };
    template<typename T> struct IsArray : std::false_type
    {
    };
    template<typename T, usize N> struct IsArray<std::array<T, N>> : std::true_type
    {
    };
    template<typename T> struct IsGlm : std::false_type
    {
    };
    template<glm::length_t L, typename T, glm::qualifier Q> struct IsGlm<glm::vec<L, T, Q>> : std::true_type
    {
    };

    template<typename T> struct IsBitset : std::false_type
    {
    };
    template<usize N> struct IsBitset<std::bitset<N>> : std::true_type
    {
    };
    template<typename T> struct IsQuat : std::false_type
    {
    };
    template<typename T, glm::qualifier Q> struct IsQuat<glm::qua<T, Q>> : std::true_type
    {
    };

    template<typename T> struct IsId : std::false_type
    {
    };
    template<typename Tag, typename T> struct IsId<core::Id<Tag, T>> : std::true_type
    {
    };

    template<typename T> struct IsVariant : std::false_type
    {
    };
    template<typename... T> struct IsVariant<std::variant<T...>> : std::true_type
    {
    };

    template<typename T>
    concept Scalar = std::is_arithmetic_v<T> || std::is_enum_v<T>;

    /// Whether a member of `T` of type `M` may be one kept as -1 for none (kept_as_minus_one.hpp).
    template<typename T, typename M> constexpr bool kMayBeKeptAsMinusOne = std::apply([](auto... field) { return (std::same_as<M, std::remove_cvref_t<decltype(std::declval<const T&>().*field)>> || ... || false); }, kKeptAsMinusOne<T>);

    /// Whether `member`, a member of `owner`, is one kept as -1 for none.
    template<typename T, typename M> bool kept_as_minus_one(const T& owner, const M& member)
    {
        return std::apply(
            [&](auto... field) {
                return (
                    [&] {
                        if constexpr (std::same_as<M, std::remove_cvref_t<decltype(owner.*field)>>)
                            return &(owner.*field) == &member;
                        else
                            return false;
                    }()
                    || ... || false);
            },
            kKeptAsMinusOne<T>);
    }

    // Each member of a struct, in the way kept_as_minus_one picks.
    template<typename T, typename M> void layout_member(std::string* out, const T& owner, const M& member);
    template<typename T, typename M> void put_member(Writer* w, const T& owner, const M& member);
    template<typename T, typename M> void get_member(Reader* r, const T& owner, M& member);

    /// Writes the layout of `T` into `out`, as the hash is made from.
    template<typename T> void layout(std::string* out)
    {
        if constexpr (std::same_as<T, bool>)
            *out += 'b';
        else if constexpr (std::is_enum_v<T>)
            *out += std::format("e{}", sizeof(T));
        else if constexpr (std::is_floating_point_v<T>)
            *out += std::format("f{}", sizeof(T));
        else if constexpr (std::is_integral_v<T>)
            *out += std::format("{}{}", std::is_signed_v<T> ? 'i' : 'u', sizeof(T));
        else if constexpr (std::same_as<T, std::string>)
            *out += 's';
        else if constexpr (IsVector<T>::value)
        {
            *out += "v(";
            layout<typename T::value_type>(out);
            *out += ')';
        }
        else if constexpr (IsOptional<T>::value)
        {
            *out += "o(";
            layout<typename T::value_type>(out);
            *out += ')';
        }
        else if constexpr (IsArray<T>::value)
        {
            *out += std::format("a{}(", std::tuple_size_v<T>);
            layout<typename T::value_type>(out);
            *out += ')';
        }
        else if constexpr (IsGlm<T>::value)
        {
            *out += std::format("a{}(", T::length());
            layout<typename T::value_type>(out);
            *out += ')';
        }
        else if constexpr (IsBitset<T>::value)
            *out += std::format("B{}", T { }.size());
        else if constexpr (IsQuat<T>::value)
        {
            *out += "q(";
            layout<typename T::value_type>(out);
            *out += ')';
        }
        else if constexpr (requires { T::kUnit; } || IsId<T>::value)
            layout<decltype(T::value)>(out); // A unit or an id is written as its bare number, so wrapping one changes nothing
        else if constexpr (std::same_as<T, std::monostate>)
            *out += 'n';
        else if constexpr (IsVariant<T>::value)
        {
            *out += "x(";
            [&]<usize... I>(std::index_sequence<I...>) { ((*out += I > 0 ? "|" : "", layout<std::variant_alternative_t<I, T>>(out)), ...); }(std::make_index_sequence<std::variant_size_v<T>> { });
            *out += ')';
        }
        else
        {
            static_assert(std::is_aggregate_v<T>, "a model value must be a struct of members this file can write");
            *out += '{';
            const T value { };
            const auto& [... members] = value;
            // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage): the analyzer loses track of structured binding packs
            (layout_member(out, value, members), ...);
            *out += '}';
        }
    }

    /// FNV-1a over the layout of `T`.
    template<typename T> u64 layout_hash()
    {
        std::string text;
        layout<T>(&text);
        u64 hash = 0xcbf29ce484222325;
        for (const char c : text)
        {
            hash ^= static_cast<u8>(c);
            hash *= 0x100000001b3;
        }
        return hash;
    }

    template<typename T> void put(Writer* w, const T& value)
    {
        if constexpr (std::same_as<T, bool>)
            w->number(u8 { value });
        else if constexpr (std::is_enum_v<T>)
            w->number(std::to_underlying(value));
        else if constexpr (Scalar<T>)
            w->number(value);
        else if constexpr (std::same_as<T, std::string>)
            w->text(value);
        else if constexpr (IsVector<T>::value)
        {
            w->number(static_cast<u32>(value.size()));
            for (const auto& item : value)
                // A std::vector<bool> element is a proxy class in some standard libraries, not a bool.
                if constexpr (std::same_as<T, std::vector<bool>>)
                    put(w, static_cast<bool>(item));
                else
                    put(w, item);
        }
        else if constexpr (IsOptional<T>::value)
        {
            w->number(u8 { value.has_value() });
            if (value)
                put(w, *value);
        }
        else if constexpr (IsArray<T>::value)
        {
            for (const auto& item : value)
                put(w, item);
        }
        else if constexpr (IsGlm<T>::value)
        {
            for (glm::length_t i = 0; i < T::length(); ++i)
                put(w, value[i]);
        }
        else if constexpr (IsBitset<T>::value)
        {
            for (usize i = 0; i < value.size(); i += 8)
            {
                u8 byte = 0;
                for (usize b = 0; b < 8 && i + b < value.size(); ++b)
                    byte |= static_cast<u8>(value[i + b] ? 1U << b : 0U);
                w->number(byte);
            }
        }
        else if constexpr (IsQuat<T>::value)
        {
            for (glm::length_t i = 0; i < 4; ++i)
                put(w, value[i]);
        }
        else if constexpr (IsId<T>::value)
            put(w, value.value);
        else if constexpr (std::same_as<T, std::monostate>)
            return;
        else if constexpr (IsVariant<T>::value)
        {
            static_assert(std::variant_size_v<T> <= 255);
            w->number(static_cast<u8>(value.index()));
            std::visit([&](const auto& held) { put(w, held); }, value);
        }
        else
        {
            const auto& [... members] = value;
            // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage): the analyzer loses track of structured binding packs
            (put_member(w, value, members), ...);
        }
    }

    /// The fewest bytes a value of `T` can take in a chunk, so a list's count can be held under what the bytes left
    /// could hold. A member kept as -1 for none takes at least what its optional does.
    template<typename T> usize least_size()
    {
        if constexpr (std::same_as<T, bool>)
            return 1;
        else if constexpr (std::is_enum_v<T>)
            return sizeof(std::underlying_type_t<T>);
        else if constexpr (Scalar<T>)
            return sizeof(T);
        else if constexpr (std::same_as<T, std::string> || IsVector<T>::value)
            return 4;
        else if constexpr (IsOptional<T>::value || IsVariant<T>::value)
            return 1;
        else if constexpr (IsArray<T>::value)
            return std::tuple_size_v<T> * least_size<typename T::value_type>();
        else if constexpr (IsGlm<T>::value)
            return static_cast<usize>(T::length()) * least_size<typename T::value_type>();
        else if constexpr (IsBitset<T>::value)
            return (T { }.size() + 7) / 8;
        else if constexpr (IsQuat<T>::value)
            return 4 * least_size<typename T::value_type>();
        else if constexpr (IsId<T>::value)
            return least_size<decltype(T { }.value)>();
        else if constexpr (std::same_as<T, std::monostate>)
            return 0;
        else
        {
            // Worked out from a value, as a struct's members are only reachable through one; once per type.
            static const usize size = [] {
                const T sample { };
                const auto& [... members] = sample;
                return (least_size<std::remove_cvref_t<decltype(members)>>() + ... + 0);
            }();
            return size;
        }
    }

    /// Reads into `value`; a reader that runs out leaves the rest at zero and is no longer ok.
    template<typename T> void get(Reader* r, T& value)
    {
        if constexpr (std::same_as<T, bool>)
            value = r->number<u8>() != 0;
        else if constexpr (std::is_enum_v<T>)
            value = static_cast<T>(r->number<std::underlying_type_t<T>>());
        else if constexpr (Scalar<T>)
            value = r->number<T>();
        else if constexpr (std::same_as<T, std::string>)
            value = r->text();
        else if constexpr (IsVector<T>::value)
        {
            // A count past what the bytes left could hold is not believed, before any memory is taken for it.
            const auto count = r->number<u32>();
            if (count > r->left() / std::max<usize>(least_size<typename T::value_type>(), 1))
            {
                r->fail();
                return;
            }
            value.resize(count);
            if constexpr (std::same_as<T, std::vector<bool>>)
            {
                for (usize i = 0; i < count; ++i)
                    value[i] = r->number<u8>() != 0;
            }
            else
                for (auto& item : value)
                {
                    get(r, item);
                    if (!r->ok())
                        return;
                }
        }
        else if constexpr (IsOptional<T>::value)
        {
            value.reset();
            if (r->number<u8>() != 0)
            {
                // Built by hand, not by emplace(): a struct nested in another may not count as default-constructible.
                typename T::value_type held { };
                get(r, held);
                value = std::move(held);
            }
        }
        else if constexpr (IsArray<T>::value)
        {
            for (auto& item : value)
                get(r, item);
        }
        else if constexpr (IsGlm<T>::value)
        {
            for (glm::length_t i = 0; i < T::length(); ++i)
                get(r, value[i]);
        }
        else if constexpr (IsBitset<T>::value)
        {
            for (usize i = 0; i < value.size(); i += 8)
            {
                const auto byte = r->number<u8>();
                for (usize b = 0; b < 8 && i + b < value.size(); ++b)
                    value[i + b] = (byte >> b & 1U) != 0;
            }
        }
        else if constexpr (IsQuat<T>::value)
        {
            for (glm::length_t i = 0; i < 4; ++i)
                get(r, value[i]);
        }
        else if constexpr (IsId<T>::value)
            get(r, value.value);
        else if constexpr (std::same_as<T, std::monostate>)
            return;
        else if constexpr (IsVariant<T>::value)
        {
            const auto index = r->number<u8>();
            if (index >= std::variant_size_v<T>)
            {
                r->fail();
                return;
            }
            [&]<usize... I>(std::index_sequence<I...>) { ((I == index ? get(r, value.template emplace<I>()) : void()), ...); }(std::make_index_sequence<std::variant_size_v<T>> { });
        }
        else
        {
            auto& [... members] = value;
            // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage): the analyzer loses track of structured binding packs
            (get_member(r, value, members), ...);
        }
    }

    // A member kept as -1 for none: a std::optional, or a std::vector of them.

    template<typename T> void layout_minus_one(std::string* out)
    {
        if constexpr (IsVector<T>::value)
        {
            *out += "v(";
            layout_minus_one<typename T::value_type>(out);
            *out += ')';
        }
        else
            layout<typename T::value_type>(out); // As the number it holds
    }

    template<typename T> void put_minus_one(Writer* w, const T& value)
    {
        if constexpr (IsVector<T>::value)
        {
            w->number(static_cast<u32>(value.size()));
            for (const auto& item : value)
                put_minus_one(w, item);
        }
        else
            put(w, value.value_or(typename T::value_type { -1 }));
    }

    template<typename T> void get_minus_one(Reader* r, T& value)
    {
        if constexpr (IsVector<T>::value)
        {
            // A count past what the bytes left could hold is not believed.
            const auto count = r->number<u32>();
            if (count > r->left() / std::max<usize>(least_size<typename T::value_type>(), 1))
            {
                r->fail();
                return;
            }
            value.resize(count);
            for (auto& item : value)
            {
                get_minus_one(r, item);
                if (!r->ok())
                    return;
            }
        }
        else
        {
            typename T::value_type stored { };
            get(r, stored);
            value = core::none_if_negative(stored);
        }
    }

    template<typename T, typename M> void layout_member(std::string* out, const T& owner, const M& member)
    {
        if constexpr (kMayBeKeptAsMinusOne<T, M>)
            if (kept_as_minus_one(owner, member))
                return layout_minus_one<M>(out);
        layout<M>(out);
    }

    template<typename T, typename M> void put_member(Writer* w, const T& owner, const M& member)
    {
        if constexpr (kMayBeKeptAsMinusOne<T, M>)
            if (kept_as_minus_one(owner, member))
                return put_minus_one(w, member);
        put(w, member);
    }

    template<typename T, typename M> void get_member(Reader* r, const T& owner, M& member)
    {
        if constexpr (kMayBeKeptAsMinusOne<T, M>)
            if (kept_as_minus_one(owner, member))
                return get_minus_one(r, member);
        get(r, member);
    }

    /// Writes `value` as the payload of chunk `tag`, after its layout hash.
    template<typename T> void put_chunk(Writer* w, std::string_view tag, u32 version, const T& value)
    {
        const usize at = begin_chunk(w, tag, version);
        w->number(layout_hash<T>());
        put(w, value);
        end_chunk(w, at);
    }

    /// Reads a chunk put_chunk wrote.
    template<typename T> std::expected<void, std::string> get_chunk(std::string_view tag, Reader* r, T& value)
    {
        if (r->number<u64>() != layout_hash<T>())
            return std::unexpected(std::format("{}: written by a build whose park model differs from this one's", tag));
        get(r, value);
        if (!r->ok())
            return std::unexpected(std::format("{}: ends early", tag));
        if (r->left() != 0)
            return std::unexpected(std::format("{}: {} bytes after its value", tag, r->left()));
        return { };
    }

} // namespace rct3::parkfile::detail
