#pragma once

namespace Bot {
    inline fs::path dir() {
        auto d = fs::path(Mod::get()->getSaveDir().string()) / "macros";
        std::error_code ec; fs::create_directories(d, ec);
        return d;
    }
    inline fs::path exportsDir() {
        auto d = fs::path(Mod::get()->getSaveDir().string()) / "exports";
        std::error_code ec; fs::create_directories(d, ec);
        return d;
    }
    inline std::string clean(std::string n) {
        std::string o;
        for (char c : n) {
            auto u = static_cast<unsigned char>(c);
            if (u >= 128 || isalnum(u) || c == ' ' || c == '_' || c == '-') o += c;
        }
        return o;
    }
    inline std::string levelName() {
        if (auto pl = PlayLayer::get()) {
            if (pl->m_level) return clean(std::string(pl->m_level->m_levelName));
        }
        return "";
    }
    inline std::string jsonEscape(std::string const& s) {
        std::string o;
        for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; }
        return o;
    }

    inline bool readMacroStream(std::istream& f, std::vector<Action>& m) {
        std::string line;
        while (std::getline(f, line)) {
            std::istringstream ls(line);
            int fr, b, d, p;
            if (!(ls >> fr >> b >> d >> p)) continue;
            Action a{fr, b, d != 0, p != 0};
            float x, y, rot, yv; int fx;
            if (ls >> x >> y >> rot >> yv >> fx) {
                a.x = x; a.y = y; a.rot = rot; a.yv = yv; a.fix = fx != 0;
            }
            m.push_back(a);
        }
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        return !m.empty();
    }
    inline bool hasCoords(std::vector<Action> const& m) {
        for (auto const& a : m) if (a.fix) return true;
        return false;
    }
    inline void applyLoadedMacro(std::vector<Action> m, std::string const& name, bool forceInputOnly = false) {
        bool coords = hasCoords(m);
        inputOnlyMacro = forceInputOnly || !coords;
        macro = std::move(m);
        idx = 0;
        lastFrame = -1;
        fixStarted = false;
        macroName = name;
    }
    inline bool writeCoordsMacroFile(fs::path const& outPath, std::vector<Action> const& list) {
        std::ofstream f(outPath);
        if (!f) return false;
        f << std::setprecision(9);
        for (auto const& a : list) {
            f << a.frame << ' ' << a.button << ' ' << (a.down ? 1 : 0) << ' ' << (a.p1 ? 1 : 0) << ' '
              << a.x << ' ' << a.y << ' ' << a.rot << ' ' << a.yv << ' ' << (a.fix ? 1 : 0) << '\n';
        }
        return static_cast<bool>(f);
    }
    inline bool writeXdInputsFile(fs::path const& outPath, std::string const& name, std::vector<Action> const& list) {
        std::ofstream f(outPath);
        if (!f) return false;
        int last = list.empty() ? 0 : list.back().frame;
        f << "{\"author\":\"\",\"botInfo\":{\"name\":\"soggy Bot\",\"version\":\"1.5.0\"},"
          << "\"description\":\"\",\"duration\":" << (last / static_cast<double>(BASE_TPS)) << ",\"gameVersion\":2.2091,"
          << "\"framerate\":" << static_cast<double>(BASE_TPS) << ".0,\"inputs\":[";
        for (size_t i = 0; i < list.size(); i++) {
            auto const& a = list[i];
            if (i) f << ',';
            f << "{\"btn\":" << a.button << ",\"down\":" << (a.down ? "true" : "false")
              << ",\"frame\":" << a.frame << ",\"2p\":" << (a.p1 ? "false" : "true") << "}";
        }
        f << "],\"levelInfo\":{\"id\":0,\"name\":\"" << jsonEscape(name) << "\"},"
          << "\"seed\":0,\"coins\":0,\"ldm\":false,\"version\":1}";
        return static_cast<bool>(f);
    }
    inline bool saveWithCoords(std::string const& name) {
        auto n = clean(name);
        if (n.empty()) return false;
        if (!writeCoordsMacroFile(dir() / (n + ".macro"), macro)) return false;
        macroName = n;
        inputOnlyMacro = false;
        return true;
    }
    inline bool removeEntry(fs::path const& p) {
        std::error_code ec;
        return fs::remove(p, ec);
    }
} // namespace Bot
