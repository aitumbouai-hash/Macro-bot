#pragma once

namespace {

class MsgPackReader {
public:
    static constexpr int MAX_DEPTH = 16;
    static constexpr size_t MAX_ELEMENTS = 1'000'000;

    explicit MsgPackReader(std::span<std::uint8_t const> data) : m_data(data) {}

    struct Value {
        enum class Type {
            Nil,
            Bool,
            Uint,
            Int,
            Float,
            Str,
            Array,
            Map,
        };

        Type type = Type::Nil;
        bool b = false;
        uint64_t u = 0;
        int64_t i = 0;
        double f = 0.0;
        std::string str;
        std::vector<Value> arr;
        std::vector<std::pair<std::string, Value>> map;

        bool asBool(bool& out) const {
            if (type != Type::Bool) return false;
            out = b;
            return true;
        }

        bool asInt64(int64_t& out) const {
            if (type == Type::Int) { out = i; return true; }
            if (type == Type::Uint) {
                if (u > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) return false;
                out = static_cast<int64_t>(u);
                return true;
            }
            return false;
        }

        bool asDouble(double& out) const {
            if (type == Type::Float) { out = f; return true; }
            if (type == Type::Int) { out = static_cast<double>(i); return true; }
            if (type == Type::Uint) { out = static_cast<double>(u); return true; }
            return false;
        }

        Value const* find(char const* key) const {
            if (type != Type::Map) return nullptr;
            for (auto const& [k, v] : map) {
                if (k == key) return &v;
            }
            return nullptr;
        }
    };

    bool readValue(Value& out, int depth = 0) {
        if (depth > MAX_DEPTH || m_data.empty()) return false;

        std::uint8_t b = m_data.front();
        m_data = m_data.subspan(1);

        if (b <= 0x7f) {
            out = Value{};
            out.type = Value::Type::Uint;
            out.u = b;
            return true;
        }
        if (b >= 0x80 && b <= 0x8f) {
            return readMap(static_cast<size_t>(b & 0x0f), out, depth);
        }
        if (b >= 0x90 && b <= 0x9f) {
            return readArray(static_cast<size_t>(b & 0x0f), out, depth);
        }
        if (b >= 0xa0 && b <= 0xbf) {
            return readStr(static_cast<size_t>(b & 0x1f), out);
        }
        if (b >= 0xe0) {
            out = Value{};
            out.type = Value::Type::Int;
            out.i = static_cast<int8_t>(b);
            return true;
        }

        switch (b) {
            case 0xc0:
                out = Value{};
                out.type = Value::Type::Nil;
                return true;
            case 0xc2:
                out = Value{};
                out.type = Value::Type::Bool;
                out.b = false;
                return true;
            case 0xc3:
                out = Value{};
                out.type = Value::Type::Bool;
                out.b = true;
                return true;
            case 0xca: {
                uint32_t raw = 0;
                if (!readBE(raw)) return false;
                out = Value{};
                out.type = Value::Type::Float;
                out.f = static_cast<double>(std::bit_cast<float>(raw));
                return true;
            }
            case 0xcb: {
                uint64_t raw = 0;
                if (!readBE(raw)) return false;
                out = Value{};
                out.type = Value::Type::Float;
                out.f = std::bit_cast<double>(raw);
                return true;
            }
            case 0xcc: {
                uint8_t v = 0;
                if (!readBytes(&v, 1)) return false;
                out = Value{}; out.type = Value::Type::Uint; out.u = v;
                return true;
            }
            case 0xcd: {
                uint16_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Uint; out.u = v;
                return true;
            }
            case 0xce: {
                uint32_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Uint; out.u = v;
                return true;
            }
            case 0xcf: {
                uint64_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Uint; out.u = v;
                return true;
            }
            case 0xd0: {
                int8_t v = 0;
                if (!readBytes(&v, 1)) return false;
                out = Value{}; out.type = Value::Type::Int; out.i = v;
                return true;
            }
            case 0xd1: {
                int16_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Int; out.i = v;
                return true;
            }
            case 0xd2: {
                int32_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Int; out.i = v;
                return true;
            }
            case 0xd3: {
                int64_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Int; out.i = v;
                return true;
            }
            case 0xd9: {
                uint8_t len = 0;
                if (!readBytes(&len, 1)) return false;
                return readStr(len, out);
            }
            case 0xda: {
                uint16_t len = 0;
                if (!readBE(len)) return false;
                return readStr(len, out);
            }
            case 0xdb: {
                uint32_t len = 0;
                if (!readBE(len)) return false;
                return readStr(len, out);
            }
            case 0xdc: {
                uint16_t len = 0;
                if (!readBE(len)) return false;
                return readArray(len, out, depth);
            }
            case 0xdd: {
                uint32_t len = 0;
                if (!readBE(len)) return false;
                return readArray(len, out, depth);
            }
            case 0xde: {
                uint16_t len = 0;
                if (!readBE(len)) return false;
                return readMap(len, out, depth);
            }
            case 0xdf: {
                uint32_t len = 0;
                if (!readBE(len)) return false;
                return readMap(len, out, depth);
            }
            default:
                return false;
        }
    }

private:
    std::span<std::uint8_t const> m_data;

    bool readBytes(void* dst, size_t n) {
        if (n > m_data.size()) return false;
        if (n > 0) std::memcpy(dst, m_data.data(), n);
        m_data = m_data.subspan(n);
        return true;
    }

    template <typename T>
    bool readBE(T& out) {
        static_assert(std::is_trivially_copyable_v<T>);
        using UInt = std::conditional_t<sizeof(T) == 2, uint16_t,
                     std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>>;
        UInt bits = 0;
        if (!readBytes(&bits, sizeof(bits))) return false;
        if constexpr (std::endian::native == std::endian::little) {
            bits = std::byteswap(bits);
        }
        out = std::bit_cast<T>(bits);
        return true;
    }

    bool readStr(size_t len, Value& out) {
        if (len > m_data.size()) return false;
        out = Value{};
        out.type = Value::Type::Str;
        out.str.assign(reinterpret_cast<char const*>(m_data.data()), len);
        m_data = m_data.subspan(len);
        return true;
    }

    bool readArray(size_t len, Value& out, int depth) {
        if (len > MAX_ELEMENTS || depth + 1 > MAX_DEPTH) return false;
        out = Value{};
        out.type = Value::Type::Array;
        out.arr.reserve(std::min(len, static_cast<size_t>(4096)));
        for (size_t i = 0; i < len; ++i) {
            Value elem;
            if (!readValue(elem, depth + 1)) return false;
            out.arr.push_back(std::move(elem));
        }
        return true;
    }

    bool readMap(size_t len, Value& out, int depth) {
        if (len > MAX_ELEMENTS || depth + 1 > MAX_DEPTH) return false;
        out = Value{};
        out.type = Value::Type::Map;
        out.map.reserve(std::min(len, static_cast<size_t>(64)));
        for (size_t i = 0; i < len; ++i) {
            Value key;
            if (!readValue(key, depth + 1) || key.type != Value::Type::Str) return false;
            Value val;
            if (!readValue(val, depth + 1)) return false;
            out.map.emplace_back(std::move(key.str), std::move(val));
        }
        return true;
    }
};

} // namespace
