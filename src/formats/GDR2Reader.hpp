#pragma once

namespace {

class GDR2Reader {
public:
    explicit GDR2Reader(std::span<std::uint8_t const> data) : m_data(data) {}

    bool readBytes(void* out, size_t size) {
        if (size > m_data.size()) return false;
        std::memcpy(out, m_data.data(), size);
        m_data = m_data.subspan(size);
        return true;
    }

    bool skip(size_t size) {
        if (size > m_data.size()) return false;
        m_data = m_data.subspan(size);
        return true;
    }

    template <typename T>
    bool readVarint(T& out) {
        static_assert(std::is_integral_v<T>);
        uint64_t value = 0;
        int shift = 0;
        while (true) {
            if (m_data.empty() || shift > 63) return false;
            auto byte = m_data.front();
            m_data = m_data.subspan(1);
            value |= static_cast<uint64_t>(byte & 0x7F) << shift;
            if ((byte & 0x80) == 0) break;
            shift += 7;
        }
        out = static_cast<T>(value);
        return true;
    }

    template <typename T>
    bool readBE(T& out) {
        std::array<std::uint8_t, sizeof(T)> bytes{};
        if (!readBytes(bytes.data(), bytes.size())) return false;
        if constexpr (std::endian::native == std::endian::little)
            std::reverse(bytes.begin(), bytes.end());
        std::memcpy(&out, bytes.data(), sizeof(T));
        return true;
    }

    bool readBool(bool& out) {
        uint8_t value = 0;
        if (!readVarint(value)) return false;
        out = value != 0;
        return true;
    }

    bool readString(std::string& out) {
        size_t size = 0;
        if (!readVarint(size) || size > m_data.size()) return false;
        out.assign(reinterpret_cast<char const*>(m_data.data()), size);
        m_data = m_data.subspan(size);
        return true;
    }

private:
    std::span<std::uint8_t const> m_data;
};

} // namespace
