#pragma once

namespace Bot {
    inline bool readNum(std::string const& obj, std::string const& key, long long& out) {
        auto p = obj.find("\"" + key + "\"");
        if (p == std::string::npos) return false;
        p = obj.find(':', p);
        if (p == std::string::npos) return false;
        p++;
        while (p < obj.size() && obj[p] == ' ') p++;
        try { out = std::stoll(obj.substr(p)); } catch (...) { return false; }
        return true;
    }
    inline bool readBool(std::string const& obj, std::string const& key, bool& out) {
        auto p = obj.find("\"" + key + "\"");
        if (p == std::string::npos) return false;
        p = obj.find(':', p);
        if (p == std::string::npos) return false;
        p++;
        while (p < obj.size() && obj[p] == ' ') p++;
        out = obj.compare(p, 4, "true") == 0;
        return true;
    }

    inline bool parseGdr2Binary(fs::path const& path, std::vector<Action>& outMacro, std::string& outName) {
        std::ifstream f(path, std::ios::binary);
        if (!f) {
            importError = "Could not open binary GDR file.";
            return false;
        }
        std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (data.size() < 4 || data[0] != 'G' || data[1] != 'D' || data[2] != 'R') {
            importError = "Unsupported GDR format.";
            return false;
        }

        GDR2Reader reader(data);
        char magic[3]{};
        if (!reader.readBytes(magic, sizeof(magic))) return false;

        uint64_t version = 0;
        if (!reader.readVarint(version) || version != 2) {
            importError = "Unsupported GDR binary version.";
            return false;
        }

        std::string inputTag, author, desc, botName, levelNameStr;
        float duration = 0.f;
        double framerate = 240.0;
        int gameVersion = 0, replaySeed = 0, coins = 0, botVersion = 0, levelId = 0;
        bool ldm = false, platformer = false;

        if (!reader.readString(inputTag) || !reader.readString(author) ||
            !reader.readString(desc) || !reader.readBE(duration) ||
            !reader.readVarint(gameVersion) || !reader.readBE(framerate) ||
            !reader.readVarint(replaySeed) || !reader.readVarint(coins) ||
            !reader.readBool(ldm) || !reader.readBool(platformer) ||
            !reader.readString(botName) || !reader.readVarint(botVersion) ||
            !reader.readVarint(levelId) || !reader.readString(levelNameStr)) {
            importError = "Corrupted GDR2 header.";
            return false;
        }

        size_t extensionSize = 0;
        if (!reader.readVarint(extensionSize) || !reader.skip(extensionSize)) return false;

        size_t deathCount = 0;
        if (!reader.readVarint(deathCount)) return false;
        for (size_t i = 0; i < deathCount; ++i) {
            uint64_t delta = 0;
            if (!reader.readVarint(delta)) return false;
        }

        size_t inputCount = 0, p1InputCount = 0;
        if (!reader.readVarint(inputCount) || !reader.readVarint(p1InputCount) || p1InputCount > inputCount) {
            importError = "Invalid GDR2 input counts.";
            return false;
        }

        double fps = framerate > 0.0 ? framerate : static_cast<double>(BASE_TPS);
        double scale = static_cast<double>(BASE_TPS) / fps;
        bool hasInputExtensions = !inputTag.empty();

        std::vector<Action> m;
        m.reserve(inputCount);
        uint64_t p1Frame = 0, p2Frame = 0;

        for (size_t i = 0; i < inputCount; ++i) {
            uint64_t packed = 0;
            if (!reader.readVarint(packed)) return false;
            bool player2 = i >= p1InputCount;
            uint64_t& frameBase = player2 ? p2Frame : p1Frame;
            uint64_t delta = platformer ? (packed >> 3) : (packed >> 1);
            int button = platformer ? static_cast<int>((packed >> 1) & 0b11) : 1;
            bool down = (packed & 1) != 0;
            frameBase += delta;

            int scaledFrame = static_cast<int>(std::llround(static_cast<double>(frameBase) * scale));
            m.push_back(Action{scaledFrame, button, down, !player2});

            if (hasInputExtensions) {
                size_t inputExtSize = 0;
                if (!reader.readVarint(inputExtSize) || !reader.skip(inputExtSize)) return false;
            }
        }

        if (m.empty()) return false;
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        outName = clean(path.stem().string());
        if (outName.empty()) outName = "imported_gdr2";
        outMacro = std::move(m);
        return true;
    }

    inline bool parseGdrMsgpack(fs::path const& path, std::vector<Action>& outMacro, std::string& outName) {
        importError.clear();
        std::ifstream f(path, std::ios::binary);
        if (!f) {
            importError = "Could not open GDR MessagePack file.";
            return false;
        }
        std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (data.empty()) {
            importError = "Unsupported GDR format.";
            return false;
        }

        MsgPackReader reader(data);
        MsgPackReader::Value root;
        if (!reader.readValue(root, 0) || root.type != MsgPackReader::Value::Type::Map) {
            importError = "Unsupported GDR format.";
            return false;
        }

        double framerate = static_cast<double>(BASE_TPS);
        if (auto const* fpsVal = root.find("framerate")) {
            double tmp = 0.0;
            if (fpsVal->asDouble(tmp) && tmp > 0.0) {
                framerate = tmp;
            }
        }
        double scale = static_cast<double>(BASE_TPS) / framerate;

        auto const* inputsVal = root.find("inputs");
        if (!inputsVal || inputsVal->type != MsgPackReader::Value::Type::Array || inputsVal->arr.empty()) {
            importError = "Unsupported GDR format.";
            return false;
        }

        std::vector<Action> m;
        m.reserve(inputsVal->arr.size());

        for (auto const& item : inputsVal->arr) {
            if (item.type != MsgPackReader::Value::Type::Map) continue;

            int64_t frameRaw = 0;
            int64_t btnRaw = 1;
            bool down = true;
            bool is2P = false;
            double subframe = 0.0;

            if (auto const* v = item.find("frame")) {
                if (!v->asInt64(frameRaw)) continue;
            } else {
                continue;
            }
            if (auto const* v = item.find("btn")) {
                v->asInt64(btnRaw);
            }
            if (auto const* v = item.find("down")) {
                v->asBool(down);
            }
            if (auto const* v = item.find("2p")) {
                v->asBool(is2P);
            }
            if (auto const* v = item.find("subframe")) {
                v->asDouble(subframe);
            }

            int frame = static_cast<int>(std::llround((static_cast<double>(frameRaw) + subframe) * scale));
            Action act{frame, static_cast<int>(btnRaw), down, !is2P};
            act.subframe = subframe;
            m.push_back(act);
        }

        if (m.empty()) {
            importError = "Unsupported GDR format.";
            return false;
        }

        std::sort(m.begin(), m.end(), [](auto& x, auto& y) { return x.frame < y.frame; });
        outName = clean(path.stem().string());
        if (outName.empty()) outName = "imported";
        outMacro = std::move(m);
        return true;
    }
} // namespace Bot
