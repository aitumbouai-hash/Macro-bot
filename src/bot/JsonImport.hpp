#pragma once

namespace Bot {
    inline bool parseXdJson(fs::path const& path, std::vector<Action>& outMacro, std::string& outName) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::stringstream ss; ss << f.rdbuf();
        std::string s = ss.str();

        if (s.size() >= 3 &&
            static_cast<unsigned char>(s[0]) == 0xEF &&
            static_cast<unsigned char>(s[1]) == 0xBB &&
            static_cast<unsigned char>(s[2]) == 0xBF) {
            s.erase(0, 3);
        }

        long long fps = BASE_TPS;
        readNum(s, "framerate", fps);
        if (fps <= 0) fps = BASE_TPS;
        double scale = static_cast<double>(BASE_TPS) / static_cast<double>(fps);
        auto p = s.find("\"inputs\"");
        if (p == std::string::npos) return false;
        p = s.find('[', p);
        if (p == std::string::npos) return false;
        std::vector<Action> m;
        while (true) {
            auto a = s.find('{', p);
            auto end = s.find(']', p);
            if (a == std::string::npos || (end != std::string::npos && end < a)) break;
            auto b = s.find('}', a);
            if (b == std::string::npos) break;
            auto obj = s.substr(a, b - a + 1);
            long long fr = 0, btn = 1; bool down = true, p2 = false;
            readNum(obj, "frame", fr); readNum(obj, "btn", btn);
            readBool(obj, "down", down); readBool(obj, "2p", p2);
            double sub = 0.0;
            auto sp = obj.find("\"subframe\"");
            if (sp != std::string::npos) {
                sp = obj.find(':', sp);
                if (sp != std::string::npos) {
                    try { sub = std::stod(obj.substr(sp + 1)); } catch (...) { sub = 0.0; }
                }
            }
            int frame = static_cast<int>(std::llround((static_cast<double>(fr) + sub) * scale));
            Action act{frame, static_cast<int>(btn), down, !p2};
            act.subframe = sub;
            m.push_back(act);
            p = b + 1;
        }
        if (m.empty()) return false;
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        auto fn = path.filename().string();
        std::string lower = toLowerCopy(fn);
        if (endsWith(lower, ".gdr.json")) fn = fn.substr(0, fn.size() - 9);
        else fn = path.stem().string();
        outName = clean(fn);
        if (outName.empty()) outName = "imported";
        outMacro = std::move(m);
        return true;
    }
} // namespace Bot
