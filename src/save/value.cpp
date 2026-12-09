// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/value.hpp"

#include "core/types.hpp"
#include "strings/unicode.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <optional>
#include <utility>

namespace rct3::save
{

    namespace detail
    {
        struct ValueExtra
        {
            std::string text;
            std::vector<f32> floats;
            std::vector<Value> items;
            std::vector<std::string_view> names;
        };
    } // namespace detail

    namespace
    {
        /// The log recording on this thread, if any (see FieldReads).
        thread_local FieldReads* recording = nullptr;
    } // namespace

    const char* to_string(ValueKind k) noexcept
    {
        switch (k)
        {
            case ValueKind::Raw:
                return "raw";
            case ValueKind::Bool:
                return "bool";
            case ValueKind::Integer:
                return "integer";
            case ValueKind::Float:
                return "float";
            case ValueKind::String:
                return "string";
            case ValueKind::Vector3:
                return "vector3";
            case ValueKind::Orientation:
                return "orientation";
            case ValueKind::Matrix44:
                return "matrix44";
            case ValueKind::FloatArray:
                return "float-array";
            case ValueKind::Reference:
                return "reference";
            case ValueKind::List:
                return "list";
            case ValueKind::Struct:
                return "struct";
        }
        return "unknown";
    }

    // ---- Value ------------------------------------------------------------------------------------------------

    Value::Value() noexcept = default;
    Value::~Value() = default;
    Value::Value(Value&&) noexcept = default;
    Value& Value::operator=(Value&&) noexcept = default;

    f32 Value::as_float() const noexcept
    {
        const auto bits = static_cast<u32>(bits_);
        f32 f;
        std::memcpy(&f, &bits, sizeof f);
        return f;
    }

    std::string_view Value::text() const noexcept
    {
        return extra_ ? std::string_view(extra_->text) : std::string_view();
    }

    std::span<const f32> Value::floats() const noexcept
    {
        return extra_ ? std::span<const f32>(extra_->floats) : std::span<const f32>();
    }

    std::span<const Value> Value::items() const noexcept
    {
        return extra_ ? std::span<const Value>(extra_->items) : std::span<const Value>();
    }

    std::span<const std::string_view> Value::names() const noexcept
    {
        return extra_ ? std::span<const std::string_view>(extra_->names) : std::span<const std::string_view>();
    }

    std::optional<const Value&> Value::field(std::string_view name) const noexcept
    {
        if (kind_ != ValueKind::Struct || !extra_)
            return std::nullopt;
        for (usize i = 0; i < extra_->names.size(); ++i)
        {
            if (extra_->names[i] == name)
            {
                if (recording != nullptr)
                    recording->mark(extra_->names[i]);
                return extra_->items[i];
            }
        }
        return std::nullopt;
    }

    // ---- FieldReads -------------------------------------------------------------------------------------------

    FieldReads::FieldReads(std::span<const std::byte> data)
        : data_(data)
        , read_(data.size())
        , outer_(std::exchange(recording, this))
    {
    }

    FieldReads::~FieldReads()
    {
        recording = outer_;
    }

    std::optional<usize> FieldReads::offset(std::string_view name) const noexcept
    {
        // Compared as addresses: the name may point anywhere.
        const auto at = reinterpret_cast<std::uintptr_t>(name.data());
        const auto begin = reinterpret_cast<std::uintptr_t>(data_.data());
        if (name.empty() || at < begin || at - begin >= data_.size())
            return std::nullopt;
        return static_cast<usize>(at - begin);
    }

    bool FieldReads::was_read(std::string_view name) const noexcept
    {
        const auto at = offset(name);
        return at && read_[*at];
    }

    void FieldReads::mark(std::string_view name) noexcept
    {
        if (const auto at = offset(name))
            read_[*at] = true;
    }

    Value Value::make_bool(bool v)
    {
        Value r;
        r.kind_ = ValueKind::Bool;
        r.bits_ = v ? 1 : 0;
        return r;
    }

    Value Value::make_integer(i64 v)
    {
        Value r;
        r.kind_ = ValueKind::Integer;
        r.bits_ = static_cast<u64>(v);
        return r;
    }

    Value Value::make_float(f32 v)
    {
        Value r;
        r.kind_ = ValueKind::Float;
        u32 bits;
        std::memcpy(&bits, &v, sizeof bits);
        r.bits_ = bits;
        return r;
    }

    Value Value::make_reference(u64 id)
    {
        Value r;
        r.kind_ = ValueKind::Reference;
        r.bits_ = id;
        return r;
    }

    Value Value::make_raw(std::span<const std::byte> bytes)
    {
        Value r;
        r.kind_ = ValueKind::Raw;
        r.raw_ = bytes;
        return r;
    }

    Value Value::make_string(std::string text)
    {
        Value r;
        r.kind_ = ValueKind::String;
        r.extra_ = std::make_unique<detail::ValueExtra>();
        r.extra_->text = std::move(text);
        return r;
    }

    Value Value::make_floats(ValueKind kind, std::vector<f32> values)
    {
        Value r;
        r.kind_ = kind;
        r.extra_ = std::make_unique<detail::ValueExtra>();
        r.extra_->floats = std::move(values);
        return r;
    }

    Value Value::make_list(std::vector<Value> items)
    {
        Value r;
        r.kind_ = ValueKind::List;
        r.extra_ = std::make_unique<detail::ValueExtra>();
        r.extra_->items = std::move(items);
        return r;
    }

    Value Value::make_struct(std::vector<std::string_view> names, std::vector<Value> items)
    {
        Value r;
        r.kind_ = ValueKind::Struct;
        r.extra_ = std::make_unique<detail::ValueExtra>();
        r.extra_->names = std::move(names);
        r.extra_->items = std::move(items);
        return r;
    }

    // ---- Decoder ----------------------------------------------------------------------------------------------

    namespace
    {

        // Nesting the decoder is willing to follow. The class table reader already caps schema depth; this guards
        // callers that build a SaveFile by hand.
        constexpr usize kMaxDepth = 32;
        // Smallest encoding of a variable child inside an element: its u32 length.
        constexpr usize kVariableChildBytes = 4;

        // The fixed-size types the decoder understands. A fixed attribute is only decoded as one of these when its
        // declared size also matches, mirroring a reader that skips by size when the layout is not what it expects.
        // Matching is case-insensitive.
        enum class Scalar : u8
        {
            Bool,
            I8,
            U8,
            U16,
            I32,
            U32,
            F32,
            Vec3,
            Orient,
            Mat44,
            Ref
        };

        struct ScalarType
        {
            std::string_view name;
            u32 size;
            Scalar scalar;
        };

        constexpr std::array kScalarTypes = {
            ScalarType { "bool", 1, Scalar::Bool },           ScalarType { "int8", 1, Scalar::I8 },         ScalarType { "uint8", 1, Scalar::U8 },      ScalarType { "uint16", 2, Scalar::U16 },           ScalarType { "int32", 4, Scalar::I32 }, ScalarType { "uint32", 4, Scalar::U32 }, ScalarType { "float32", 4, Scalar::F32 }, ScalarType { "vector3", 12, Scalar::Vec3 },
            ScalarType { "orientation", 12, Scalar::Orient }, ScalarType { "matrix44", 64, Scalar::Mat44 }, ScalarType { "reference", 8, Scalar::Ref }, ScalarType { "managedobjectptr", 8, Scalar::Ref },
        };

        // Compound type names with variable size. Everything else with size 0 is opaque.
        constexpr std::string_view kStringType = "string";
        constexpr std::string_view kSymbolType = "resourcesymbol";
        constexpr std::string_view kListType = "list";
        constexpr std::string_view kArrayType = "array";
        constexpr std::string_view kStructType = "struct";
        constexpr std::string_view kCurveType = "graphedValue";
        constexpr std::string_view kPathType = "waypointlist";

        bool iequals(std::string_view a, std::string_view b) noexcept
        {
            if (a.size() != b.size())
                return false;
            for (usize i = 0; i < a.size(); ++i)
            {
                if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                    return false;
            }
            return true;
        }

        class Cursor
        {
        public:
            explicit Cursor(std::span<const std::byte> data)
                : data_(data)
            {
            }
            [[nodiscard]] usize remaining() const noexcept
            {
                return data_.size() - pos_;
            }
            [[nodiscard]] bool done() const noexcept
            {
                return pos_ == data_.size();
            }

            std::optional<std::span<const std::byte>> take(usize n)
            {
                if (n > remaining())
                    return std::nullopt;
                auto s = data_.subspan(pos_, n);
                pos_ += n;
                return s;
            }
            std::optional<u32> read_u32()
            {
                auto s = take(4);
                if (!s)
                    return std::nullopt;
                return load<u32>(*s, 0);
            }

            template<class T> static T load(std::span<const std::byte> s, usize at) noexcept
            {
                T v;
                std::memcpy(&v, s.data() + at, sizeof v);
                return v;
            }

        private:
            std::span<const std::byte> data_;
            usize pos_ = 0;
        };

        // UTF-16LE to UTF-8; unpaired surrogates become U+FFFD.
        std::string utf16le_to_utf8(std::span<const std::byte> bytes)
        {
            std::string out;
            out.reserve(bytes.size() / 2);
            const usize n = bytes.size() / 2;
            for (usize i = 0; i < n; ++i)
            {
                char32_t u = Cursor::load<u16>(bytes, i * 2);
                if (strings::is_high_surrogate(u) && i + 1 < n)
                {
                    const char32_t lo = Cursor::load<u16>(bytes, (i + 1) * 2);
                    if (strings::is_low_surrogate(lo))
                    {
                        u = strings::from_surrogates(u, lo);
                        ++i;
                    }
                    else
                    {
                        u = strings::kReplacement;
                    }
                }
                else if (strings::is_high_surrogate(u) || strings::is_low_surrogate(u))
                {
                    u = strings::kReplacement;
                }
                strings::append_utf8(&out, u);
            }
            return out;
        }

        class Decoder
        {
        public:
            DecodeStats stats;

            // Reads one attribute, fixed or length-prefixed, from the cursor. Fails only when the framing runs past the
            // end of the cursor's data.
            std::optional<Value> attribute(const Attribute* a, Cursor* c, usize depth)
            {
                if (a->size > 0)
                {
                    auto bytes = c->take(a->size);
                    if (!bytes)
                        return std::nullopt;
                    return fixed(a, *bytes, depth);
                }
                auto length = c->read_u32();
                if (!length)
                    return std::nullopt;
                auto bytes = c->take(*length);
                if (!bytes)
                    return std::nullopt;
                return variable(a, *bytes, depth);
            }

        private:
            Value produce(Value v)
            {
                ++stats.values;
                return v;
            }

            Value fallback(std::span<const std::byte> bytes, const DecodeStats* before)
            {
                stats = *before;
                ++stats.fallbacks;
                return produce(Value::make_raw(bytes));
            }

            Value opaque(std::span<const std::byte> bytes)
            {
                ++stats.opaque;
                return produce(Value::make_raw(bytes));
            }

            // Children of a compound type, decoded one after another from `c`. nullopt when the data is too short.
            std::optional<std::vector<Value>> sequence(const std::vector<Attribute>* children, Cursor* c, usize depth)
            {
                std::vector<Value> out;
                out.reserve(children->size());
                for (const auto& child : *children)
                {
                    auto v = attribute(&child, c, depth + 1);
                    if (!v)
                        return std::nullopt;
                    out.push_back(std::move(*v));
                }
                return out;
            }

            // One element of a list or array: the lone child, or a struct of several children.
            std::optional<Value> element(const std::vector<Attribute>* children, Cursor* c, usize depth)
            {
                if (children->size() == 1)
                    return attribute(&(*children)[0], c, depth + 1);
                auto fields = sequence(children, c, depth);
                if (!fields)
                    return std::nullopt;
                std::vector<std::string_view> names;
                names.reserve(children->size());
                for (const auto& child : *children)
                    names.push_back(child.name);
                ++stats.values;
                return Value::make_struct(std::move(names), std::move(*fields));
            }

            Value structure(const Attribute* a, std::span<const std::byte> bytes, usize depth)
            {
                const DecodeStats before = stats;
                Cursor c(bytes);
                auto fields = sequence(&a->children, &c, depth);
                if (!fields || !c.done())
                    return fallback(bytes, &before);
                std::vector<std::string_view> names;
                names.reserve(a->children.size());
                for (const auto& child : a->children)
                    names.push_back(child.name);
                return produce(Value::make_struct(std::move(names), std::move(*fields)));
            }

            Value fixed(const Attribute* a, std::span<const std::byte> bytes, usize depth)
            {
                if (depth > kMaxDepth)
                    return fallback(bytes, &stats);
                for (const auto& t : kScalarTypes)
                {
                    if (t.size != a->size || !iequals(a->type, t.name))
                        continue;
                    return produce(scalar(t.scalar, bytes));
                }
                if (iequals(a->type, kStructType) && !a->children.empty())
                    return structure(a, bytes, depth);
                return opaque(bytes);
            }

            static Value scalar(Scalar s, std::span<const std::byte> b)
            {
                switch (s)
                {
                    case Scalar::Bool:
                        return Value::make_bool(b[0] != std::byte { 0 });
                    case Scalar::I8:
                        return Value::make_integer(static_cast<i8>(b[0]));
                    case Scalar::U8:
                        return Value::make_integer(static_cast<u8>(b[0]));
                    case Scalar::U16:
                        return Value::make_integer(Cursor::load<u16>(b, 0));
                    case Scalar::I32:
                        return Value::make_integer(Cursor::load<i32>(b, 0));
                    case Scalar::U32:
                        return Value::make_integer(Cursor::load<u32>(b, 0));
                    case Scalar::F32:
                        return Value::make_float(Cursor::load<f32>(b, 0));
                    case Scalar::Ref:
                        return Value::make_reference(Cursor::load<u64>(b, 0));
                    case Scalar::Vec3:
                    case Scalar::Orient:
                    case Scalar::Mat44:
                    {
                        std::vector<f32> f(b.size() / 4);
                        std::memcpy(f.data(), b.data(), f.size() * 4);
                        const auto kind = s == Scalar::Vec3 ? ValueKind::Vector3 : s == Scalar::Orient ? ValueKind::Orientation : ValueKind::Matrix44;
                        return Value::make_floats(kind, std::move(f));
                    }
                }
                return Value::make_raw(b);
            }

            Value variable(const Attribute* a, std::span<const std::byte> bytes, usize depth)
            {
                if (depth > kMaxDepth)
                    return fallback(bytes, &stats);
                if (iequals(a->type, kStringType))
                    return string(bytes);
                if (iequals(a->type, kSymbolType))
                    return symbol(bytes);
                if (iequals(a->type, kListType) || iequals(a->type, kArrayType))
                    return container(a, bytes, depth);
                if (iequals(a->type, kStructType) && !a->children.empty())
                    return structure(a, bytes, depth);
                if (iequals(a->type, kCurveType))
                    return curve(bytes);
                if (iequals(a->type, kPathType))
                    return path(bytes);
                return opaque(bytes);
            }

            Value string(std::span<const std::byte> bytes)
            {
                // Marked payloads hold UTF-16LE after a four byte marker. Without the marker the bytes are one 8-bit
                // character each.
                constexpr u32 kMarker = 0xEFEFEFEFu;
                if (bytes.size() >= 4 && Cursor::load<u32>(bytes, 0) == kMarker)
                {
                    const auto body = bytes.subspan(4);
                    if (body.size() % 2 != 0)
                        return fallback(bytes, &stats);
                    return produce(Value::make_string(utf16le_to_utf8(body)));
                }
                std::string s;
                for (const std::byte b : bytes)
                    strings::append_utf8(&s, static_cast<u8>(b));
                return produce(Value::make_string(std::move(s)));
            }

            Value symbol(std::span<const std::byte> bytes)
            {
                std::string s;
                s.reserve(bytes.size());
                for (const std::byte b : bytes)
                {
                    const auto ch = static_cast<u8>(b);
                    if (ch < 0x20 || ch > 0x7E)
                        return fallback(bytes, &stats);
                    s += static_cast<char>(ch);
                }
                return produce(Value::make_string(std::move(s)));
            }

            Value container(const Attribute* a, std::span<const std::byte> bytes, usize depth)
            {
                const DecodeStats before = stats;
                Cursor c(bytes);
                const auto count = c.read_u32();
                if (!count)
                    return fallback(bytes, &before);

                usize min_element = 0;
                for (const auto& child : a->children)
                    min_element += child.size > 0 ? child.size : kVariableChildBytes;
                // Every element consumes at least min_element bytes, so the count is bounded by the data. Elements that
                // could be empty give no such bound and are only accepted for a count of zero.
                if (min_element == 0 ? *count != 0 : *count > c.remaining() / min_element)
                    return fallback(bytes, &before);

                std::vector<Value> items;
                items.reserve(*count);
                for (u32 i = 0; i < *count; ++i)
                {
                    auto v = element(&a->children, &c, depth);
                    if (!v)
                        return fallback(bytes, &before);
                    items.push_back(std::move(*v));
                }
                if (!c.done())
                    return fallback(bytes, &before);
                return produce(Value::make_list(std::move(items)));
            }

            // Curve: i32 first, u32 capacity, u32 count, then `count` float32.
            Value curve(std::span<const std::byte> bytes)
            {
                if (bytes.size() >= 12)
                {
                    const auto count = Cursor::load<u32>(bytes, 8);
                    if (count <= (bytes.size() - 12) / 4 && 12 + usize { count } * 4 == bytes.size())
                    {
                        std::vector<f32> f(count);
                        std::memcpy(f.data(), bytes.data() + 12, usize { count } * 4);
                        std::vector<Value> v;
                        v.push_back(Value::make_integer(Cursor::load<i32>(bytes, 0)));
                        v.push_back(Value::make_integer(Cursor::load<u32>(bytes, 4)));
                        v.push_back(Value::make_floats(ValueKind::FloatArray, std::move(f)));
                        stats.values += 3;
                        return produce(Value::make_struct({ "first", "capacity", "values" }, std::move(v)));
                    }
                }
                return fallback(bytes, &stats);
            }

            // Path: four u16 (count and three more), then `count` vector3.
            Value path(std::span<const std::byte> bytes)
            {
                if (bytes.size() >= 8)
                {
                    const auto count = Cursor::load<u16>(bytes, 0);
                    if (8 + usize { count } * 12 == bytes.size())
                    {
                        std::vector<Value> head;
                        for (usize i = 0; i < 4; ++i)
                            head.push_back(Value::make_integer(Cursor::load<u16>(bytes, i * 2)));
                        std::vector<Value> points;
                        points.reserve(count);
                        for (usize i = 0; i < count; ++i)
                        {
                            std::vector<f32> f(3);
                            std::memcpy(f.data(), bytes.data() + 8 + i * 12, 12);
                            points.push_back(Value::make_floats(ValueKind::Vector3, std::move(f)));
                        }
                        stats.values += 4 + count + 1;
                        head.push_back(Value::make_list(std::move(points)));
                        return produce(Value::make_struct({ "count", "word1", "word2", "word3", "points" }, std::move(head)));
                    }
                }
                return fallback(bytes, &stats);
            }
        };

        // Writes values in the layouts the Decoder reads. Every function returns false on a value that does not fit.
        class Encoder
        {
        public:
            std::vector<std::byte> out;

            bool attribute(const Attribute* a, const Value* v, usize depth)
            {
                if (depth > kMaxDepth)
                    return false;
                if (a->size > 0)
                {
                    const usize start = out.size();
                    return fixed(a, v, depth) && out.size() - start == a->size;
                }
                // Its length goes in front once its bytes are known.
                const usize at = out.size();
                put(u32 { 0 });
                if (!variable(a, v, depth))
                    return false;
                const auto length = static_cast<u32>(out.size() - at - 4);
                std::memcpy(out.data() + at, &length, sizeof length);
                return true;
            }

            // A Struct's items as `children`, one each in order, under the same names.
            bool sequence(const std::vector<Attribute>* children, const Value* v, usize depth)
            {
                if (v->kind() != ValueKind::Struct || v->items().size() != children->size())
                    return false;
                for (usize i = 0; i < children->size(); ++i)
                    if (v->names()[i] != (*children)[i].name || !attribute(&(*children)[i], &v->items()[i], depth + 1))
                        return false;
                return true;
            }

        private:
            template<class T> void put(T v)
            {
                const usize at = out.size();
                out.resize(at + sizeof v);
                std::memcpy(out.data() + at, &v, sizeof v);
            }
            void put_floats(std::span<const f32> f)
            {
                for (const f32 x : f)
                    put(x);
            }

            bool fixed(const Attribute* a, const Value* v, usize depth)
            {
                if (v->kind() == ValueKind::Raw)
                {
                    out.insert(out.end(), v->raw().begin(), v->raw().end());
                    return true;
                }
                for (const auto& t : kScalarTypes)
                {
                    if (t.size != a->size || !iequals(a->type, t.name))
                        continue;
                    switch (t.scalar)
                    {
                        case Scalar::Bool:
                            put(static_cast<u8>(v->as_bool()));
                            return v->kind() == ValueKind::Bool;
                        case Scalar::I8:
                        case Scalar::U8:
                            put(static_cast<u8>(v->as_integer()));
                            return v->kind() == ValueKind::Integer;
                        case Scalar::U16:
                            put(static_cast<u16>(v->as_integer()));
                            return v->kind() == ValueKind::Integer;
                        case Scalar::I32:
                        case Scalar::U32:
                            put(static_cast<u32>(v->as_integer()));
                            return v->kind() == ValueKind::Integer;
                        case Scalar::F32:
                            put(v->as_float());
                            return v->kind() == ValueKind::Float;
                        case Scalar::Ref:
                            put(v->as_reference());
                            return v->kind() == ValueKind::Reference;
                        case Scalar::Vec3:
                        case Scalar::Orient:
                        case Scalar::Mat44:
                            put_floats(v->floats());
                            return v->kind() == (t.scalar == Scalar::Vec3 ? ValueKind::Vector3 : t.scalar == Scalar::Orient ? ValueKind::Orientation : ValueKind::Matrix44);
                    }
                }
                return iequals(a->type, kStructType) && !a->children.empty() && sequence(&a->children, v, depth);
            }

            bool variable(const Attribute* a, const Value* v, usize depth)
            {
                if (v->kind() == ValueKind::Raw)
                {
                    out.insert(out.end(), v->raw().begin(), v->raw().end());
                    return true;
                }
                if (iequals(a->type, kStringType) && v->kind() == ValueKind::String)
                {
                    put(0xEFEFEFEFu);
                    for (const char16_t u : strings::to_utf16(v->text()))
                        put(static_cast<u16>(u));
                    return true;
                }
                if (iequals(a->type, kSymbolType) && v->kind() == ValueKind::String)
                {
                    out.insert(out.end(), reinterpret_cast<const std::byte*>(v->text().data()), reinterpret_cast<const std::byte*>(v->text().data() + v->text().size()));
                    return true;
                }
                if ((iequals(a->type, kListType) || iequals(a->type, kArrayType)) && v->kind() == ValueKind::List && !a->children.empty())
                {
                    put(static_cast<u32>(v->items().size()));
                    for (const Value& item : v->items())
                        if (a->children.size() == 1 ? !attribute(&a->children[0], &item, depth + 1) : !sequence(&a->children, &item, depth))
                            return false;
                    return true;
                }
                if (iequals(a->type, kStructType) && !a->children.empty())
                    return sequence(&a->children, v, depth);
                // The two small layouts, as the Decoder names their parts.
                if (iequals(a->type, kCurveType) && v->kind() == ValueKind::Struct && v->items().size() == 3)
                {
                    const std::span<const f32> values = v->items()[2].floats();
                    put(static_cast<i32>(v->items()[0].as_integer()));
                    put(static_cast<u32>(v->items()[1].as_integer()));
                    put(static_cast<u32>(values.size()));
                    put_floats(values);
                    return true;
                }
                if (iequals(a->type, kPathType) && v->kind() == ValueKind::Struct && v->items().size() == 5)
                {
                    for (usize i = 0; i < 4; ++i)
                        put(static_cast<u16>(v->items()[i].as_integer()));
                    const std::span<const Value> points = v->items()[4].items();
                    if (points.size() != static_cast<usize>(v->items()[0].as_integer()) || !std::ranges::all_of(points, [](const Value& p) { return p.floats().size() == 3; }))
                        return false;
                    for (const Value& point : points)
                        put_floats(point.floats());
                    return true;
                }
                return false;
            }
        };

    } // namespace

    std::expected<std::vector<std::byte>, Error> encode_object(const Class* cls, const Value* fields)
    {
        Encoder e;
        if (fields->kind() != ValueKind::Struct || fields->items().size() != cls->attributes.size())
            return std::unexpected(Error::ValueMismatch);
        for (usize i = 0; i < cls->attributes.size(); ++i)
            if (fields->names()[i] != cls->attributes[i].name || !e.attribute(&cls->attributes[i], &fields->items()[i], 0))
                return std::unexpected(Error::ValueMismatch);
        return std::move(e.out);
    }

    std::expected<DecodedObject, Error> decode_object(const SaveFile* file, const Object* object)
    {
        if (object->class_index >= file->classes.size())
            return std::unexpected(Error::BadClassIndex);
        if (object->bytes.size() < 12)
            return std::unexpected(Error::BadObjectTable);
        const Class& cls = file->classes[object->class_index];

        Decoder d;
        Cursor c(object->payload());
        std::vector<std::string_view> names;
        std::vector<Value> values;
        names.reserve(cls.attributes.size());
        values.reserve(cls.attributes.size());
        for (const auto& a : cls.attributes)
        {
            auto v = d.attribute(&a, &c, 0);
            if (!v)
                return std::unexpected(Error::BadObjectTable);
            names.push_back(a.name);
            values.push_back(std::move(*v));
        }
        if (!c.done())
            return std::unexpected(Error::BadObjectTable);

        DecodedObject out;
        out.class_index = object->class_index;
        out.id = object->id;
        out.class_name = cls.name;
        out.fields = Value::make_struct(std::move(names), std::move(values));
        out.stats = d.stats;
        return out;
    }

    ObjectIndex::ObjectIndex(const SaveFile* file)
        : file_(file)
    {
        by_id_.reserve(file->objects.size());
        for (usize i = 0; i < file->objects.size(); ++i)
        {
            by_id_.try_emplace(file->objects[i].id, static_cast<u32>(i));
        }
    }

    std::optional<const Object&> ObjectIndex::find(u64 id) const noexcept
    {
        const auto it = by_id_.find(id);
        if (it == by_id_.end())
            return std::nullopt;
        return file_->objects[it->second];
    }

} // namespace rct3::save
