#pragma once

namespace Bot {
    inline void writeVarint(std::ostream& out, uint64_t value) {
        while (true) {
            uint8_t byte = static_cast<uint8_t>(value & 0x7F);
            value >>= 7;
            if (value != 0) {
                byte |= 0x80;
                out.put(static_cast<char>(byte));
            } else {
                out.put(static_cast<char>(byte));
                break;
            }
        }
    }

    inline void writeGdrString(std::ostream& out, std::string const& s) {
        writeVarint(out, static_cast<uint64_t>(s.size()));
        if (!s.empty()) {
            out.write(s.data(), static_cast<std::streamsize>(s.size()));
        }
    }

    template <typename T>
    inline void writeBE(std::ostream& out, T value) {
        static_assert(std::is_trivially_copyable_v<T>);
        using UInt = std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>;
        auto bits = std::bit_cast<UInt>(value);
        if constexpr (std::endian::native == std::endian::little) {
            bits = std::byteswap(bits);
        }
        out.write(reinterpret_cast<char const*>(&bits), sizeof(bits));
    }

    inline bool writeGdr2File(fs::path const& outPath, std::string const& name, std::vector<Action> const& list) {
        std::ofstream f(outPath, std::ios::binary | std::ios::trunc);
        if (!f) return false;

        std::vector<Action> p1Inputs;
        std::vector<Action> p2Inputs;
        p1Inputs.reserve(list.size());
        p2Inputs.reserve(list.size());
        int lastFrameVal = 0;

        for (auto const& a : list) {
            int frame = std::max(0, a.frame);
            if (frame > lastFrameVal) lastFrameVal = frame;
            Action copy = a;
            copy.frame = frame;
            if (a.p1) p1Inputs.push_back(copy);
            else p2Inputs.push_back(copy);
        }

        std::stable_sort(p1Inputs.begin(), p1Inputs.end(), [](Action const& a, Action const& b) {
            return a.frame < b.frame;
        });
        std::stable_sort(p2Inputs.begin(), p2Inputs.end(), [](Action const& a, Action const& b) {
            return a.frame < b.frame;
        });

        float duration = static_cast<float>(static_cast<double>(lastFrameVal) / static_cast<double>(BASE_TPS));
        double framerate = static_cast<double>(BASE_TPS);

        f.write("GDR", 3);
        writeVarint(f, 2);

        writeGdrString(f, "");
        writeGdrString(f, "");
        writeGdrString(f, "");

        writeBE(f, duration);
        writeVarint(f, 0);
        writeBE(f, framerate);

        writeVarint(f, 0);
        writeVarint(f, 0);
        f.put(0);
        f.put(0);

        writeGdrString(f, "soggy Bot");
        writeVarint(f, 1);
        writeVarint(f, 0);
        writeGdrString(f, name);

        writeVarint(f, 0);
        writeVarint(f, 0);

        uint64_t totalCount = static_cast<uint64_t>(p1Inputs.size() + p2Inputs.size());
        uint64_t p1Count = static_cast<uint64_t>(p1Inputs.size());
        writeVarint(f, totalCount);
        writeVarint(f, p1Count);

        int prevFrame = 0;
        for (auto const& a : p1Inputs) {
            uint64_t delta = static_cast<uint64_t>(std::max(0, a.frame - prevFrame));
            prevFrame = a.frame;
            uint64_t packed = (delta << 1) | (a.down ? 1ULL : 0ULL);
            writeVarint(f, packed);
        }

        prevFrame = 0;
        for (auto const& a : p2Inputs) {
            uint64_t delta = static_cast<uint64_t>(std::max(0, a.frame - prevFrame));
            prevFrame = a.frame;
            uint64_t packed = (delta << 1) | (a.down ? 1ULL : 0ULL);
            writeVarint(f, packed);
        }

        f.flush();
        if (!f) return false;
        f.close();

        std::vector<Action> verified;
        std::string verifiedName;
        std::string prevError = importError;
        bool ok = parseGdr2Binary(outPath, verified, verifiedName);
        importError = prevError;

        if (!ok || verified.size() != list.size()) {
            removeEntry(outPath);
            return false;
        }

        std::vector<int> expectedFrames;
        std::vector<int> actualFrames;
        expectedFrames.reserve(list.size());
        actualFrames.reserve(verified.size());
        for (auto const& a : list) expectedFrames.push_back(std::max(0, a.frame));
        for (auto const& a : verified) actualFrames.push_back(a.frame);
        std::sort(expectedFrames.begin(), expectedFrames.end());
        std::sort(actualFrames.begin(), actualFrames.end());

        if (expectedFrames != actualFrames) {
            removeEntry(outPath);
            return false;
        }

        return true;
    }
} // namespace Bot
