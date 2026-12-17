#include <Geode/Geode.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <iomanip>
#include <iterator>

using namespace geode::prelude;
namespace fs = std::filesystem;

// Each input also stores player state (for "Input Fixes")
struct Action {
    int frame; int button; bool down; bool p1;
    float x = 0.f, y = 0.f, rot = 0.f, yv = 0.f;
    bool fix = false;
};
struct Ev { int off; bool down; };
struct ThemeInfo { char const* tex; bool tinted; ccColor3B color; };

// ---- Minimal MessagePack reader (xdBot binary .gdr format) ----
struct MP {
    char t = 'n'; // n nil, b bool, i int, f float, s str, a array, m map
    long long i = 0;
    double f = 0.0;
    std::string s;
    std::vector<MP> a;
    std::vector<std::string> keys;
    std::vector<MP> vals;
    double num() const { return t == 'f' ? f : static_cast<double>(i); }
    bool truthy() const { return (t == 'b' || t == 'i') && i != 0; }
    MP const* get(std::string const& k) const {
        for (size_t n = 0; n < keys.size(); n++) if (keys[n] == k) return &vals[n];
        return nullptr;
    }
};
struct MPReader {
    unsigned char const* d;
    size_t n;
    size_t p = 0;
    bool ok = true;

    unsigned long long rd(int bytes) {
        if (p + static_cast<size_t>(bytes) > n) { ok = false; return 0; }
        unsigned long long v = 0;
        for (int k = 0; k < bytes; k++) v = (v << 8) | d[p++];
        return v;
    }
    void skip(size_t len) {
        if (p + len > n) { ok = false; return; }
        p += len;
    }
    void readStr(size_t len, std::string& out) {
        if (p + len > n) { ok = false; return; }
        out.assign(reinterpret_cast<char const*>(d) + p, len);
        p += len;
    }
    void readArr(MP& v, size_t cnt, int depth) {
        if (cnt > n - p) { ok = false; return; }
        v.t = 'a';
        for (size_t k = 0; k < cnt && ok; k++) v.a.push_back(parse(depth + 1));
    }
    void readMap(MP& v, size_t cnt, int depth) {
        if (cnt > (n - p) / 2) { ok = false; return; }
        v.t = 'm';
        for (size_t k = 0; k < cnt && ok; k++) {
            MP key = parse(depth + 1);
            MP val = parse(depth + 1);
            v.keys.push_back(key.t == 's' ? key.s : std::string());
            v.vals.push_back(std::move(val));
        }
    }
    MP parse(int depth = 0) {
        MP v;
        if (!ok || depth > 24 || p >= n) { ok = false; return v; }
        unsigned char b = d[p++];
        if (b <= 0x7f) { v.t = 'i'; v.i = b; }
        else if (b >= 0xe0) { v.t = 'i'; v.i = static_cast<signed char>(b); }
        else if ((b & 0xf0) == 0x80) readMap(v, b & 0x0f, depth);
        else if ((b & 0xf0) == 0x90) readArr(v, b & 0x0f, depth);
        else if ((b & 0xe0) == 0xa0) { v.t = 's'; readStr(b & 0x1f, v.s); }
        else {
            switch (b) {
                case 0xc0: break;
                case 0xc2: v.t = 'b'; v.i = 0; break;
                case 0xc3: v.t = 'b'; v.i = 1; break;
                case 0xc4: skip(static_cast<size_t>(rd(1))); break;
                case 0xc5: skip(static_cast<size_t>(rd(2))); break;
                case 0xc6: skip(static_cast<size_t>(rd(4))); break;
                case 0xca: {
                    uint32_t u = static_cast<uint32_t>(rd(4));
                    float fl; std::memcpy(&fl, &u, 4);
                    v.t = 'f'; v.f = fl; break;
                }
                case 0xcb: {
                    uint64_t u = rd(8);
                    double dd; std::memcpy(&dd, &u, 8);
                    v.t = 'f'; v.f = dd; break;
                }
                case 0xcc: v.t = 'i'; v.i = static_cast<long long>(rd(1)); break;
                case 0xcd: v.t = 'i'; v.i = static_cast<long long>(rd(2)); break;
                case 0xce: v.t = 'i'; v.i = static_cast<long long>(rd(4)); break;
                case 0xcf: v.t = 'i'; v.i = static_cast<long long>(rd(8)); break;
                case 0xd0: v.t = 'i'; v.i = static_cast<int8_t>(rd(1)); break;
                case 0xd1: v.t = 'i'; v.i = static_cast<int16_t>(rd(2)); break;
                case 0xd2: v.t = 'i'; v.i = static_cast<int32_t>(rd(4)); break;
                case 0xd3: v.t = 'i'; v.i = static_cast<int64_t>(rd(8)); break;
                case 0xd9: { size_t l = static_cast<size_t>(rd(1)); v.t = 's'; readStr(l, v.s); break; }
                case 0xda: { size_t l = static_cast<size_t>(rd(2)); v.t = 's'; readStr(l, v.s); break; }
                case 0xdb: { size_t l = static_cast<size_t>(rd(4)); v.t = 's'; readStr(l, v.s); break; }
                case 0xdc: readArr(v, static_cast<size_t>(rd(2)), depth); break;
                case 0xdd: readArr(v, static_cast<size_t>(rd(4)), depth); break;
                case 0xde: readMap(v, static_cast<size_t>(rd(2)), depth); break;
                case 0xdf: readMap(v, static_cast<size_t>(rd(4)), depth); break;
                default: ok = false; break;
            }
        }
        return v;
    }
};

namespace Bot {
    inline std::vector<Action> macro;
    inline std::string macroName;
    inline bool recording = false;
    inline bool playing = false;
    inline bool injecting = false;
    inline bool fixStarted = false;
    inline int lastFrame = -1;
    inline size_t idx = 0;
    inline bool completedWithBot = false;
    inline bool forcedTest = false;
    inline std::string importError;

    // Hacks
    inline bool noclip = false;
    inline bool speedOn = false;

    // Auto Macro
    inline bool autoOn = false;
    inline bool simulating = false;
    inline bool simDied = false;
    inline bool simDone = false;
    inline bool curDown = false;
    inline std::vector<Ev> plan;
    inline size_t planIdx = 0;
    inline int planStart = -100000;
    inline int autoDeaths = 0;
    inline std::vector<Action> prefix;
    inline size_t prefixIdx = 0;
    inline int replayUntil = 0;
    constexpr int BASE_HORIZON = 150;
    constexpr int MAX_HORIZON = 420;
    constexpr int MAX_AUTO_DEATHS = 8;
    constexpr int PLAN_BUDGET_MS = 45;
    constexpr int BASE_TPS = 240;

    inline double speedValue() {
        return std::clamp(Mod::get()->getSettingValue<double>("speed-value"), 0.05, 2.0);
    }
    inline bool speedActive() { return speedOn && std::abs(speedValue() - 1.0) > 0.001; }
    inline void resetTimeScale() {
        auto sch = CCDirector::get()->getScheduler();
        if (sch && std::abs(sch->getTimeScale() - 1.f) > 0.0001f) sch->setTimeScale(1.f);
    }
    inline bool botActive() { return recording || playing || autoOn || noclip || speedActive(); }
    inline bool setB(char const* key) {
        if (Mod::get()->hasSetting(key)) return Mod::get()->getSettingValue<bool>(key);
        return false;
    }
    inline bool setBDef(char const* key, bool def) {
        if (Mod::get()->hasSetting(key)) return Mod::get()->getSettingValue<bool>(key);
        return def;
    }
    inline void clickSound() {
        if (setB("click-sounds"))
            FMODAudioEngine::sharedEngine()->playEffect("playSound_01.ogg", 1.f, 0.f, 1.f);
    }
    inline int frameOf(GJBaseGameLayer* l) { return static_cast<int>(l->m_gameState.m_currentProgress); }
    inline int horizon() { return std::min(MAX_HORIZON, BASE_HORIZON + autoDeaths * 60); }
    inline int replanEvery() { return std::max(40, horizon() / 2); }

    inline std::string endMessage() {
        std::string m = Mod::get()->getSettingValue<std::string>("end-message");
        size_t a = m.find_first_not_of(" \t");
        size_t b = m.find_last_not_of(" \t");
        m = (a == std::string::npos) ? "" : m.substr(a, b - a + 1);
        if (m.empty()) m = "Completed with macro - GatoBot";
        if (m.size() > 40) m = m.substr(0, 40);
        return m;
    }

    inline ThemeInfo theme() {
        auto name = Mod::get()->getSettingValue<std::string>("theme");
        if (name == "Dark")   return {"square02_001.png", true, {32, 35, 44}};
        if (name == "Blue")   return {"square02_001.png", true, {24, 42, 78}};
        if (name == "Purple") return {"square02_001.png", true, {58, 30, 96}};
        if (name == "Red")    return {"square02_001.png", true, {96, 28, 34}};
        if (name == "Green")  return {"square02_001.png", true, {26, 76, 46}};
        if (name == "Custom") return {"square02_001.png", true, Mod::get()->getSettingValue<ccColor3B>("custom-color")};
        return {"GJ_square01.png", false, {255, 255, 255}};
    }

    inline fs::path dir() {
        auto d = fs::path(Mod::get()->getSaveDir().string()) / "macros";
        std::error_code ec; fs::create_directories(d, ec);
        return d;
    }
    inline fs::path exportDir() {
        auto d = fs::path(Mod::get()->getSaveDir().string()) / "exports";
        std::error_code ec; fs::create_directories(d, ec);
        return d;
    }
    inline fs::path publicExportDir() {
        auto d = fs::path("/storage/emulated/0/Download/MacroBot");
        std::error_code ec; fs::create_directories(d, ec);
        return d;
    }
    inline fs::path xdDir() {
        return fs::path(Mod::get()->getSaveDir().string()).parent_path() / "zilko.xdbot" / "macros";
    }
    inline bool xdExists() {
        std::error_code ec;
        return fs::is_directory(xdDir(), ec);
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

    // Reads a native .macro file (with or without Input Fixes data)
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
        for (auto const& a : m) {
            if (a.fix) return true;
        }
        return false;
    }
    inline void applyLoadedMacro(std::vector<Action> m, std::string const& name) {
        macro = std::move(m);
        idx = 0;
        lastFrame = -1;
        fixStarted = false;
        macroName = name;
    }
    inline bool writeMacroFile(fs::path const& outPath, std::vector<Action> const& list, bool keepCoords) {
        std::ofstream f(outPath);
        if (!f) return false;
        f << std::setprecision(9);
        for (auto const& a : list) {
            if (keepCoords) {
                f << a.frame << ' ' << a.button << ' ' << (a.down ? 1 : 0) << ' ' << (a.p1 ? 1 : 0) << ' '
                  << a.x << ' ' << a.y << ' ' << a.rot << ' ' << a.yv << ' ' << (a.fix ? 1 : 0) << '\n';
            } else {
                f << a.frame << ' ' << a.button << ' ' << (a.down ? 1 : 0) << ' ' << (a.p1 ? 1 : 0) << ' '
                  << 0.f << ' ' << 0.f << ' ' << 0.f << ' ' << 0.f << ' ' << 0 << '\n';
            }
        }
        return static_cast<bool>(f);
    }
    inline bool saveOwn(std::string const& name) {
        auto n = clean(name);
        if (n.empty()) return false;
        if (!writeMacroFile(dir() / (n + ".macro"), macro, true)) return false;
        macroName = n;
        return true;
    }
    inline bool removeOwn(std::string const& name) {
        std::error_code ec;
        return fs::remove(dir() / (name + ".macro"), ec);
    }
    inline bool exportXd(std::string const& name) {
        if (!xdExists()) return false;
        auto n = clean(name);
        if (n.empty()) return false;
        std::ofstream f(xdDir() / (n + ".gdr.json"));
        if (!f) return false;
        int last = macro.empty() ? 0 : macro.back().frame;
        f << "{\"author\":\"\",\"botInfo\":{\"name\":\"Macro Bot\",\"version\":\"1.5.0\"},"
          << "\"description\":\"\",\"duration\":" << (last / 240.0) << ",\"gameVersion\":2.2091,"
          << "\"framerate\":240.0,\"inputs\":[";
        for (size_t i = 0; i < macro.size(); i++) {
            auto& a = macro[i];
            if (i) f << ',';
            f << "{\"btn\":" << a.button << ",\"down\":" << (a.down ? "true" : "false")
              << ",\"frame\":" << a.frame << ",\"2p\":" << (a.p1 ? "false" : "true") << "}";
        }
        f << "],\"levelInfo\":{\"id\":0,\"name\":\"" << jsonEscape(n) << "\"},"
          << "\"seed\":0,\"coins\":0,\"ldm\":false,\"version\":1}";
        return true;
    }
    inline bool load(std::string const& name) {
        std::ifstream f(dir() / (name + ".macro"));
        if (!f) return false;
        std::vector<Action> m;
        readMacroStream(f, m);
        applyLoadedMacro(std::move(m), name);
        return true;
    }
    inline std::vector<std::string> list() {
        std::vector<std::string> r; std::error_code ec;
        for (auto& e : fs::directory_iterator(dir(), ec))
            if (e.path().extension() == ".macro") r.push_back(e.path().stem().string());
        std::sort(r.begin(), r.end());
        return r;
    }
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
    inline bool parseXdJson(fs::path const& path, std::vector<Action>& outMacro, std::string& outName) {
        std::ifstream f(path);
        if (!f) return false;
        std::stringstream ss; ss << f.rdbuf();
        std::string s = ss.str();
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
            int frame = static_cast<int>(std::llround(static_cast<double>(fr) * scale));
            m.push_back({frame, (int)btn, down, !p2});
            p = b + 1;
        }
        if (m.empty()) return false;
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        auto fn = path.filename().string();
        if (fn.size() > 9 && fn.substr(fn.size() - 9) == ".gdr.json") fn = fn.substr(0, fn.size() - 9);
        outName = clean(fn);
        if (outName.empty()) outName = "imported";
        outMacro = std::move(m);
        return true;
    }
    inline bool parseGdrBinary(fs::path const& path, std::vector<Action>& outMacro, std::string& outName) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::vector<unsigned char> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (buf.size() < 4) return false;
        if (buf[0] == 'G' && buf[1] == 'D' && buf[2] == 'R') {
            importError = "This is the newer GDR2 format, which is not supported yet.";
            return false;
        }
        MPReader r{buf.data(), buf.size()};
        MP root = r.parse();
        if (!r.ok || root.t != 'm') return false;
        double fps = BASE_TPS;
        if (auto fr = root.get("framerate")) {
            if (fr->t == 'f' || fr->t == 'i') fps = fr->num();
        }
        if (fps <= 0.0) fps = BASE_TPS;
        double scale = static_cast<double>(BASE_TPS) / fps;
        auto in = root.get("inputs");
        if (!in || in->t != 'a') return false;
        std::vector<Action> m;
        for (auto& e : in->a) {
            if (e.t != 'm') continue;
            auto fr = e.get("frame");
            if (!fr) continue;
            auto bt = e.get("btn");
            auto dn = e.get("down");
            auto p2 = e.get("2p");
            int frame = static_cast<int>(std::llround(fr->num() * scale));
            int btn = bt ? static_cast<int>(bt->num()) : 1;
            bool down = dn ? dn->truthy() : true;
            bool two = p2 ? p2->truthy() : false;
            m.push_back({frame, btn, down, !two});
        }
        if (m.empty()) return false;
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        outName = clean(path.stem().string());
        if (outName.empty()) outName = "imported";
        outMacro = std::move(m);
        return true;
    }

    // ---- Auto Macro ----
    inline void syncHold(PlayLayer* pl, bool wantDown) {
        bool held = false;
        if (pl->m_player1) {
            auto it = pl->m_player1->m_holdingButtons.find(1);
            held = it != pl->m_player1->m_holdingButtons.end() && it->second;
        }
        if (held != wantDown) pl->handleButton(wantDown, 1, true);
    }
    inline int simulate(PlayLayer* pl, std::vector<Ev> const& evs, bool startDown, int hor) {
        int start = frameOf(pl);
        auto cp = pl->createCheckpoint();
        if (!cp) return 0;
        cp->retain();
        double extra = pl->m_extraDelta;
        simulating = true; simDied = false; simDone = false;
        size_t i = 0;
        int survived = hor;
        int iters = 0;
        while (frameOf(pl) < start + hor && iters++ < hor * 4) {
            int rel = frameOf(pl) - start;
            while (i < evs.size() && evs[i].off <= rel) {
                pl->handleButton(evs[i].down, 1, true);
                i++;
            }
            pl->update(1.f / 240.f);
            if (simDied) { survived = std::max(0, frameOf(pl) - start); break; }
            if (simDone) break;
        }
        pl->loadFromCheckpoint(cp);
        cp->release();
        pl->m_extraDelta = extra;
        pl->m_gameState.m_currentProgress = start;
        syncHold(pl, startDown);
        simulating = false;
        return survived;
    }
    inline std::vector<std::vector<Ev>> makeCandidates(bool cur) {
        static const int HOLDS[3][5] = {{3, 6, 10, 18, 35}, {4, 8, 14, 24, 45}, {2, 5, 12, 22, 50}};
        static const int GAPS[6] = {0, 3, 8, 15, 25, 40};
        int variant = autoDeaths % 3;
        std::vector<std::vector<Ev>> c;
        c.push_back({});
        for (int g : GAPS)
            for (int h : HOLDS[variant])
                c.push_back({{g, !cur}, {g + h, cur}});
        for (int g : {0, 5, 15, 30}) c.push_back({{g, !cur}});
        return c;
    }
    inline void replan(PlayLayer* pl) {
        bool cur = curDown;
        int hor = horizon();
        auto cands = makeCandidates(cur);
        auto t0 = std::chrono::steady_clock::now();
        int bestLen = -1; size_t best = 0;
        for (size_t c = 0; c < cands.size(); c++) {
            if (c > 0) {
                auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - t0).count();
                if (ms > PLAN_BUDGET_MS) break;
            }
            int len = simulate(pl, cands[c], cur, hor);
            if (len > bestLen) { bestLen = len; best = c; }
            if (len >= hor) break;
        }
        plan = cands[best];
        planIdx = 0;
        planStart = frameOf(pl);
    }
    inline void stopAuto(char const* msg, bool ok) {
        autoOn = false; recording = false; plan.clear(); prefix.clear(); prefixIdx = 0; replayUntil = 0;
        Notification::create(msg, ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
    }
    inline void startAuto() {
        auto pl = PlayLayer::get();
        if (!pl) return;
        macro.clear(); macroName.clear(); idx = 0; lastFrame = -1; fixStarted = false;
        playing = false; recording = true; autoOn = true;
        curDown = false; plan.clear(); planIdx = 0; planStart = -100000;
        autoDeaths = 0; prefix.clear(); prefixIdx = 0; replayUntil = 0;
        if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);
        if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0))
            pause->onResume(nullptr);
        pl->resetLevel();
        Notification::create("Auto Macro started. Do not touch the screen.", NotificationIcon::Info)->show();
    }
    inline void onAutoReset() {
        curDown = false; plan.clear(); planIdx = 0; planStart = -100000; prefixIdx = 0;
    }
    inline void onAutoDeath(PlayLayer* pl) {
        autoDeaths++;
        if (autoDeaths > MAX_AUTO_DEATHS) {
            stopAuto("Auto Macro failed: too many deaths.", false);
            return;
        }
        int d = frameOf(pl);
        int back = 90 + 45 * autoDeaths;
        replayUntil = std::max(0, d - back);
        prefix.clear();
        for (auto& a : macro) if (a.frame < replayUntil) prefix.push_back(a);
        prefixIdx = 0;
        auto msg = fmt::format("Auto Macro retry {}/{}", autoDeaths, MAX_AUTO_DEATHS);
        Notification::create(msg, NotificationIcon::Info)->show();
    }
    inline void autoStep(PlayLayer* pl) {
        int f = frameOf(pl);
        while (prefixIdx < prefix.size() && prefix[prefixIdx].frame <= f) {
            auto a = prefix[prefixIdx++];
            if (a.button == 1 && a.p1) curDown = a.down;
            pl->handleButton(a.down, a.button, a.p1);
            if (a.down) clickSound();
        }
        if (f < replayUntil) return;
        if (f < planStart || f >= planStart + replanEvery())
            replan(pl);
        while (planIdx < plan.size() && planStart + plan[planIdx].off <= f) {
            curDown = plan[planIdx].down;
            pl->handleButton(curDown, 1, true);
            if (curDown) clickSound();
            planIdx++;
        }
    }
}

// ---------------- Game hooks ----------------
class $modify(BotGJBGL, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        if (Bot::simulating) { GJBaseGameLayer::handleButton(down, button, p1); return; }
        if (PlayLayer::get()) {
            if (Bot::playing && !Bot::injecting) return;
            if (Bot::recording && !Bot::injecting) {
                Action a{static_cast<int>(m_gameState.m_currentProgress), button, down, p1};
                auto pl = p1 ? m_player1 : m_player2;
                if (pl) {
                    a.x = pl->getPositionX();
                    a.y = pl->getPositionY();
                    a.rot = pl->getRotation();
                    a.yv = static_cast<float>(pl->m_yVelocity);
                    a.fix = true;
                }
                Bot::macro.push_back(a);
            }
        }
        GJBaseGameLayer::handleButton(down, button, p1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (Bot::simulating) { GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick); return; }
        if (PlayLayer::get()) {
            int f = static_cast<int>(m_gameState.m_currentProgress);
            if (Bot::recording) {
                if (f < Bot::lastFrame)
                    std::erase_if(Bot::macro, [f](Action const& a){ return a.frame >= f; });
                Bot::lastFrame = f;
            }
            if (Bot::playing && !Bot::macro.empty()) {
                if (f < Bot::lastFrame || Bot::idx > Bot::macro.size() || Bot::lastFrame < 0) {
                    Bot::injecting = true;
                    GJBaseGameLayer::handleButton(false, 1, true);
                    GJBaseGameLayer::handleButton(false, 1, false);
                    Bot::injecting = false;
                    Bot::fixStarted = false;
                    Bot::idx = std::lower_bound(Bot::macro.begin(), Bot::macro.end(), f,
                        [](Action const& a, int v){ return a.frame < v; }) - Bot::macro.begin();
                }
                Bot::lastFrame = f;
                bool fixes = Bot::setBDef("input-fixes", true);
                while (Bot::idx < Bot::macro.size() && Bot::macro[Bot::idx].frame <= f) {
                    auto& a = Bot::macro[Bot::idx++];
                    // Input fixes activate starting from the first macro click to avoid early-level bugs
                    if (a.down) {
                        Bot::fixStarted = true;
                    }
                    if (fixes && a.fix && Bot::fixStarted) {
                        auto pl = a.p1 ? m_player1 : m_player2;
                        if (pl) {
                            pl->setPosition({a.x, a.y});
                            pl->setRotation(a.rot);
                            pl->m_yVelocity = a.yv;
                        }
                    }
                    Bot::injecting = true;
                    this->handleButton(a.down, a.button, a.p1);
                    Bot::injecting = false;
                    if (!Bot::fixStarted) {
                        Bot::fixStarted = true;
                    }
                    if (a.down) Bot::clickSound();
                }
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

static CCNode* makeClockIcon() {
    const float R = 15.f;
    auto box = CCNode::create();
    box->setContentSize({R * 2, R * 2});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F white = {1.f, 1.f, 1.f, 1.f};
    ccColor4F black = {0.f, 0.f, 0.f, 1.f};
    CCPoint c = {R, R};
    d->drawDot(c, R, black);
    d->drawDot(c, R - 1.6f, white);
    for (int i = 0; i < 12; i++) {
        float a = i * 3.14159265f / 6.f;
        bool big = i % 3 == 0;
        float r1 = R - (big ? 6.f : 4.5f), r2 = R - 2.6f;
        d->drawSegment({R + std::sin(a) * r1, R + std::cos(a) * r1},
                       {R + std::sin(a) * r2, R + std::cos(a) * r2}, big ? .8f : .5f, black);
    }
    d->drawSegment(c, {R, R + 8.f}, .8f, black);
    d->drawSegment(c, {R + 5.f, R + 1.f}, .9f, black);
    d->drawDot(c, 1.4f, black);
    box->addChild(d);
    return box;
}

class $modify(BotPlayLayer, PlayLayer) {
    struct Fields { bool quitting = false; };

    void ensureClock() {
        if (!m_uiLayer) return;
        auto menu = m_uiLayer->getChildByID("bot-clock-menu"_spr);
        if (!menu) {
            auto btn = CCMenuItemSpriteExtra::create(makeClockIcon(), this, menu_selector(BotPlayLayer::onClock));
            btn->setID("bot-clock-btn"_spr);
            auto m = CCMenu::create();
            m->setPosition({0.f, 0.f});
            m->setID("bot-clock-menu"_spr);
            m->addChild(btn);
            auto win = CCDirector::get()->getWinSize();
            btn->setPosition({win.width - 64.f, win.height - 28.f});
            m_uiLayer->addChild(m, 100);
            menu = m;
        }
        bool show = !m_fields->quitting && ((Bot::recording && !Bot::autoOn) || Bot::speedOn);
        menu->setVisible(show);
    }
    void onClock(CCObject*) {
        Bot::speedOn = !Bot::speedOn;
        auto msg = Bot::speedOn
            ? fmt::format("Speedhack ON ({:.2f}x)", Bot::speedValue())
            : std::string("Speedhack OFF");
        Notification::create(msg, NotificationIcon::Info, .8f)->show();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (Bot::simulating) return;
        bool active = Bot::botActive();

        this->ensureClock();

        auto dot = this->getChildByID("cheat-dot"_spr);
        if (!dot) {
            if (CCSpriteFrameCache::get()->spriteFrameByName("d_circle_01_001.png")) {
                auto s = CCSprite::createWithSpriteFrameName("d_circle_01_001.png");
                s->setScale(.12f);
                s->setColor({255, 0, 0});
                dot = s;
            } else {
                dot = CCLayerColor::create({255, 0, 0, 255}, 5.f, 5.f);
            }
            dot->setPosition({10.f, 10.f});
            dot->setID("cheat-dot"_spr);
            this->addChild(dot, 1000);
        }
        dot->setVisible(active && Bot::setB("cheat-indicator"));

        auto wm = this->getChildByID("gato-watermark"_spr);
        if (!wm) {
            auto win = CCDirector::get()->getWinSize();
            auto l = CCLabelBMFont::create("GatoBot", "bigFont.fnt");
            l->setScale(1.f);
            l->setOpacity(60);
            l->setPosition({win.width / 2, win.height / 2});
            l->setID("gato-watermark"_spr);
            this->addChild(l, 1000);
            wm = l;
        }
        wm->setVisible(active && Bot::setB("watermark"));
    }
    void update(float dt) {
        if (Bot::autoOn && !Bot::simulating && m_player1 && !m_player1->m_isDead)
            Bot::autoStep(this);
        float d = dt;
        if (!Bot::simulating && Bot::speedActive())
            d = dt * static_cast<float>(Bot::speedValue());
        PlayLayer::update(d);
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (Bot::simulating) { Bot::simDied = true; return; }
        if (Bot::noclip && object != m_anticheatSpike) return;
        if (Bot::autoOn && player && !player->m_isDead) Bot::onAutoDeath(this);
        PlayLayer::destroyPlayer(player, object);
    }
    void levelComplete() {
        if (Bot::simulating) { Bot::simDone = true; return; }
        bool used = Bot::botActive();
        if (Bot::autoOn) Bot::stopAuto("Auto Macro finished the level!", true);
        else if (Bot::recording) {
            Bot::recording = false;
            Notification::create("Macro recorded (level complete)", NotificationIcon::Success)->show();
        }
        Bot::completedWithBot = used;
        if (used && Bot::setB("auto-safe-mode") && !m_isTestMode) {
            m_isTestMode = true;
            Bot::forcedTest = true;
        }
        PlayLayer::levelComplete();
    }
    void resetLevel() {
        if (Bot::forcedTest) { m_isTestMode = false; Bot::forcedTest = false; }
        Bot::completedWithBot = false;
        Bot::fixStarted = false;
        if (Bot::autoOn) Bot::onAutoReset();
        PlayLayer::resetLevel();
    }
    void onQuit() {
        m_fields->quitting = true;
        if (m_uiLayer) {
            if (auto m = m_uiLayer->getChildByID("bot-clock-menu"_spr)) m->setVisible(false);
        }
        if (Bot::forcedTest) { m_isTestMode = false; Bot::forcedTest = false; }
        if (Bot::recording && !Bot::autoOn && !Bot::macro.empty()) {
            Notification::create("Recording stopped. Your inputs are kept: open Macro Bot in any level to Save or Play.",
                                 NotificationIcon::Info)->show();
        }
        Bot::recording = false;
        Bot::autoOn = false;
        Bot::lastFrame = -1;
        Bot::fixStarted = false;
        Bot::speedOn = false;
        Bot::resetTimeScale();
        PlayLayer::onQuit();
    }
};

// Auto Safe Mode: do not save percentage while the bot is active
class $modify(BotLevel, GJGameLevel) {
    void savePercentage(int percent, bool isPracticeMode, int clicks, int attempts, bool isChkValid) {
        if (Bot::setB("auto-safe-mode") && (Bot::botActive() || Bot::completedWithBot)) return;
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, isChkValid);
    }
};

static void fitLabel(CCLabelBMFont* l, float maxW, float maxScale) {
    l->setScale(maxScale);
    float cw = l->getContentSize().width * maxScale;
    if (cw > maxW && l->getContentSize().width > 0.f)
        l->setScale(maxW / l->getContentSize().width);
}

// End message: replaces level completion text and cannot be disabled
class $modify(BotEnd, EndLevelLayer) {
    struct Fields { int n = 0; bool found = false; };

    void customSetup() {
        EndLevelLayer::customSetup();
        if (!Bot::completedWithBot) return;
        this->schedule(schedule_selector(BotEnd::tick), 0.3f, 3, 0.1f);
    }
    void tick(float) {
        if (!Bot::completedWithBot) return;
        m_fields->n++;
        auto msg = Bot::endMessage();
        CCLabelBMFont* target = nullptr;
        float bestY = -1e9f;
        if (m_mainLayer) {
            for (auto child : CCArrayExt<CCNode*>(m_mainLayer->getChildren())) {
                auto l = typeinfo_cast<CCLabelBMFont*>(child);
                if (!l || std::string(l->getFntFile()) != "bigFont.fnt") continue;
                std::string s = l->getString();
                if (s.find(':') != std::string::npos) continue;
                if (std::any_of(s.begin(), s.end(), [](unsigned char c){ return std::isdigit(c) != 0; })) continue;
                if (l->getPositionY() > bestY) { bestY = l->getPositionY(); target = l; }
            }
        }
        if (target) {
            target->setString(msg.c_str());
            fitLabel(target, 340.f, 1.f);
            m_fields->found = true;
            if (auto fb = this->getChildByID("end-fallback"_spr)) fb->removeFromParent();
        } else if (m_fields->n >= 4 && !m_fields->found && !this->getChildByID("end-fallback"_spr)) {
            auto win = CCDirector::get()->getWinSize();
            auto lbl = CCLabelBMFont::create(msg.c_str(), "bigFont.fnt");
            fitLabel(lbl, 340.f, 1.f);
            lbl->setPosition({win.width / 2, 88.f});
            lbl->setID("end-fallback"_spr);
            this->addChild(lbl, 100);
        }
    }
};

// ---------------- UI ----------------
static ButtonSprite* mkSpr(char const* t, int w, char const* tex, float h = 30.f, float sc = .7f) {
    return ButtonSprite::create(t, w, true, "goldFont.fnt", tex, h, sc);
}
static CCNode* frameIcon(char const* frame, float scale) {
    if (CCSpriteFrameCache::get()->spriteFrameByName(frame)) {
        auto s = CCSprite::createWithSpriteFrameName(frame);
        s->setScale(scale);
        return s;
    }
    return nullptr;
}
// Scales a node so its visible width is exactly `diameter` (keeps every icon the same size)
static void fitTo(CCNode* n, float diameter) {
    float w = n->getContentSize().width;
    if (w > 0.f) n->setScale(diameter / w);
}

// GD-style trash button: round red button, dark outline, gloss and a white trash can
static CCNode* makeTrashIcon() {
    const float R = 15.f;
    auto box = CCNode::create();
    box->setContentSize({R * 2, R * 2});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F outline = {0.05f, 0.05f, 0.07f, 1.f};
    ccColor4F redDark = {0.62f, 0.07f, 0.09f, 1.f};
    ccColor4F red = {0.90f, 0.16f, 0.17f, 1.f};
    ccColor4F gloss = {1.f, 0.60f, 0.55f, 0.35f};
    ccColor4F white = {0.98f, 0.98f, 1.f, 1.f};
    ccColor4F edge = {0.40f, 0.04f, 0.06f, 1.f};
    CCPoint c = {R, R};
    d->drawDot(c, R, outline);
    d->drawDot(c, R - 1.6f, redDark);
    d->drawDot({R, R + 1.2f}, R - 3.2f, red);
    d->drawDot({R, R + 5.f}, R - 8.5f, gloss);

    // lid and handle
    CCPoint lid[4] = {{7.5f, 19.f}, {22.5f, 19.f}, {22.5f, 21.4f}, {7.5f, 21.4f}};
    d->drawPolygon(lid, 4, white, .7f, edge);
    CCPoint handle[4] = {{12.f, 21.4f}, {18.f, 21.4f}, {18.f, 23.4f}, {12.f, 23.4f}};
    d->drawPolygon(handle, 4, white, .7f, edge);
    // body with slots
    CCPoint body[4] = {{9.f, 7.f}, {21.f, 7.f}, {19.8f, 18.4f}, {10.2f, 18.4f}};
    d->drawPolygon(body, 4, white, .7f, edge);
    d->drawSegment({12.6f, 9.4f}, {12.6f, 16.2f}, .75f, red);
    d->drawSegment({15.f, 9.4f}, {15.f, 16.2f}, .75f, red);
    d->drawSegment({17.4f, 9.4f}, {17.4f, 16.2f}, .75f, red);
    box->addChild(d);
    return box;
}

// GD-style folder icon (fallback drawn by hand)
static CCNode* makeFolderIcon() {
    if (auto spr = frameIcon("gj_folderBtn_001.png", .68f)) return spr;
    const float S = 30.f;
    auto box = CCNode::create();
    box->setContentSize({S, S});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F outline = {0.06f, 0.06f, 0.08f, 1.f};
    ccColor4F goldBack = {0.82f, 0.58f, 0.14f, 1.f};
    ccColor4F goldFront = {0.98f, 0.78f, 0.24f, 1.f};

    CCPoint tabPts[4] = {{4.f, 18.f}, {13.f, 18.f}, {15.5f, 22.f}, {4.f, 22.f}};
    d->drawPolygon(tabPts, 4, goldBack, 1.2f, outline);
    CCPoint backPts[4] = {{4.f, 6.f}, {26.f, 6.f}, {26.f, 19.f}, {4.f, 19.f}};
    d->drawPolygon(backPts, 4, goldBack, 1.2f, outline);
    CCPoint frontPts[4] = {{3.f, 6.f}, {27.f, 6.f}, {25.5f, 16.5f}, {4.5f, 16.5f}};
    d->drawPolygon(frontPts, 4, goldFront, 1.2f, outline);
    box->addChild(d);
    return box;
}
// Folder as a round green GD button (like xdBot's folder button)
static CCNode* makeFolderBtn() {
    if (CCSpriteFrameCache::get()->spriteFrameByName("folderIcon_001.png")) {
        auto ic = CCSprite::createWithSpriteFrameName("folderIcon_001.png");
        ic->setScale(.7f);
        return CircleButtonSprite::create(ic, CircleBaseColor::Green, CircleBaseSize::Small);
    }
    return makeFolderIcon();
}

// GD-style gear icon (xdBot settings button style)
static CCNode* makeGearIcon() {
    if (auto spr = frameIcon("GJ_optionsBtn_001.png", .52f)) return spr;
    const float S = 28.f;
    auto box = CCNode::create();
    box->setContentSize({S, S});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F outline = {0.06f, 0.06f, 0.08f, 1.f};
    ccColor4F gearCol = {0.72f, 0.86f, 0.24f, 1.f};
    CCPoint c = {S / 2.f, S / 2.f};
    for (int i = 0; i < 8; i++) {
        float ang = i * 3.14159265f / 4.f;
        CCPoint tip = {c.x + std::cos(ang) * 10.5f, c.y + std::sin(ang) * 10.5f};
        d->drawDot(tip, 3.2f, outline);
        d->drawDot(tip, 2.1f, gearCol);
    }
    d->drawDot(c, 7.8f, outline);
    d->drawDot(c, 6.3f, gearCol);
    d->drawDot(c, 3.2f, outline);
    box->addChild(d);
    return box;
}

enum class ParseStatus { Ok, UnsupportedFormat, Invalid };

static ParseStatus parseAnyMacro(fs::path const& path, std::vector<Action>& outMacro, std::string& outName) {
    Bot::importError.clear();
    auto ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    if (ext == ".macro") {
        std::ifstream f(path);
        if (!f) {
            Bot::importError = "Could not open the selected file (check storage access).";
            return ParseStatus::Invalid;
        }
        std::vector<Action> m;
        if (!Bot::readMacroStream(f, m)) return ParseStatus::Invalid;
        outName = Bot::clean(path.stem().string());
        if (outName.empty()) outName = "imported";
        outMacro = std::move(m);
        return ParseStatus::Ok;
    }
    if (ext == ".gdr") {
        return Bot::parseGdrBinary(path, outMacro, outName) ? ParseStatus::Ok : ParseStatus::Invalid;
    }
    if (ext == ".gdr2") {
        Bot::importError = "This is the newer GDR2 format, which is not supported yet.";
        return ParseStatus::UnsupportedFormat;
    }
    if (ext == ".json") {
        return Bot::parseXdJson(path, outMacro, outName) ? ParseStatus::Ok : ParseStatus::Invalid;
    }
    return ParseStatus::Invalid;
}

static void finalizeImportedMacro(std::vector<Action> m, std::string const& name) {
    Bot::applyLoadedMacro(std::move(m), name);
    Bot::saveOwn(name);
    FLAlertLayer::create("Macro Bot",
        ("Macro \"" + name + "\" loaded and saved. Now enable Play.").c_str(), "OK")->show();
}

static void pickMacroFile() {
    geode::utils::file::FilePickOptions opts;
#ifndef GEODE_IS_ANDROID
    opts.filters.push_back(geode::utils::file::FilePickOptions::Filter {
        .description = "Macro files",
        .files = { "*.macro", "*.gdr", "*.json" },
    });
#endif
    geode::async::spawn(
        geode::utils::file::pick(geode::utils::file::PickMode::OpenFile, std::move(opts)),
        [](geode::utils::file::PickResult result) {
            if (!result.isOk()) {
                FLAlertLayer::create("Macro Bot",
                    "Could not read the selected file from the picker.", "OK")->show();
                return;
            }
            auto picked = std::move(result).unwrap();
            if (!picked.has_value()) return;
            fs::path path = fs::path(picked->string());
            std::vector<Action> parsed;
            std::string name;
            ParseStatus st = parseAnyMacro(path, parsed, name);
            if (st == ParseStatus::Ok) {
                if (!Bot::hasCoords(parsed)) {
                    auto sharedMacro = std::make_shared<std::vector<Action>>(std::move(parsed));
                    geode::createQuickPopup(
                        "Macro Bot",
                        "It looks like the file you imported only contains inputs and does not have coordinates that our macro uses. This could mean lower accuracy, which may cause deaths in some parts. Do you want to continue?",
                        "Cancel",
                        "Continue",
                        [sharedMacro, name](auto*, bool btn2) {
                            if (!btn2) return;
                            finalizeImportedMacro(std::move(*sharedMacro), name);
                        }
                    );
                } else {
                    finalizeImportedMacro(std::move(parsed), name);
                }
            } else if (st == ParseStatus::UnsupportedFormat) {
                FLAlertLayer::create("Macro Bot", Bot::importError.c_str(), "OK")->show();
            } else if (!Bot::importError.empty()) {
                FLAlertLayer::create("Macro Bot", Bot::importError.c_str(), "OK")->show();
            } else {
                FLAlertLayer::create("Macro Bot", "That file is not a valid macro.", "OK")->show();
            }
        }
    );
}

// Writes the exported macro file to exports/ and tries copying to Download/MacroBot
static void exportMacroAndOpenPicker(std::string const& macroName, bool keepCoords) {
    std::ifstream in(Bot::dir() / (macroName + ".macro"));
    if (!in) {
        FLAlertLayer::create("Macro Bot", "Could not read the selected macro.", "OK")->show();
        return;
    }
    std::vector<Action> list;
    if (!Bot::readMacroStream(in, list)) {
        FLAlertLayer::create("Macro Bot", "The selected macro is empty or invalid.", "OK")->show();
        return;
    }
    std::string suffix = keepCoords ? "_coords.macro" : "_inputs.macro";
    std::string fileName = Bot::clean(macroName) + suffix;
    fs::path outPath = Bot::exportDir() / fileName;
    if (!Bot::writeMacroFile(outPath, list, keepCoords)) {
        FLAlertLayer::create("Macro Bot", "Could not create the exported file.", "OK")->show();
        return;
    }

    std::error_code ec;
    fs::path dlPath = Bot::publicExportDir() / fileName;
    bool copiedToDownloads = fs::copy_file(outPath, dlPath, fs::copy_options::overwrite_existing, ec);

    std::string msg = "Exported to:\n" + outPath.string();
    if (copiedToDownloads) {
        msg += "\n\nAlso copied to:\n" + dlPath.string();
    }
    FLAlertLayer::create("Macro Bot", msg.c_str(), "OK")->show();
}

class BotBase : public Popup {
protected:
    bool initBase(float w, float h, char const* title) {
        auto th = Bot::theme();
        if (!Popup::init(w, h, th.tex)) return false;
        if (th.tinted) m_bgSprite->setColor(th.color);
        this->setTitle(title);
        return true;
    }
    static CCNode* makePanel(float w, float h, GLubyte opacity = 92) {
        auto p = CCScale9Sprite::create("square02_001.png", {0, 0, 80, 80});
        p->setContentSize({w, h});
        p->setColor({10, 12, 18});
        p->setOpacity(opacity);
        return p;
    }
};

class ListPopup : public BotBase {
protected:
    static constexpr int COLS = 2;
    static constexpr int ROWS_MAX = 6;
    static constexpr int PER_PAGE = COLS * ROWS_MAX;
    static constexpr float LW = 420.f;
    std::vector<std::pair<std::string, std::string>> m_items;
    std::vector<CCNode*> m_dyn;
    CCLabelBMFont* m_pageLbl = nullptr;
    CCMenuItemSpriteExtra* m_prev = nullptr;
    CCMenuItemSpriteExtra* m_next = nullptr;
    int m_page = 0;
    float m_H = 120.f;
    char const* m_tex = "GJ_button_01.png";
    char const* m_emptyText = "Nothing here";

    bool initList(char const* title, char const* hint, char const* emptyText, char const* tex) {
        m_tex = tex; m_emptyText = emptyText;
        int n = static_cast<int>(m_items.size());
        int onFirst = std::min(n, PER_PAGE);
        int rows = std::max(1, (onFirst + COLS - 1) / COLS);
        int pages = std::max(1, (n + PER_PAGE - 1) / PER_PAGE);
        m_H = 66.f + 34.f * (rows - 1) + 29.f + (pages > 1 ? 28.f : 0.f);
        m_H = std::max(m_H, 120.f);
        if (!initBase(LW, m_H, title)) return false;

        auto h = CCLabelBMFont::create(hint, "bigFont.fnt");
        h->setScale(.34f);
        h->setOpacity(195);
        h->setPosition({LW / 2, m_H - 42.f});
        m_mainLayer->addChild(h);

        if (pages > 1) {
            CCNode* pSpr = frameIcon("GJ_arrow_01_001.png", .55f);
            if (!pSpr) pSpr = mkSpr("<", 40, "GJ_button_04.png", 24.f, .6f);
            CCNode* nSpr = nullptr;
            if (CCSpriteFrameCache::get()->spriteFrameByName("GJ_arrow_01_001.png")) {
                auto s = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
                s->setFlipX(true); s->setScale(.55f);
                nSpr = s;
            } else nSpr = mkSpr(">", 40, "GJ_button_04.png", 24.f, .6f);
            m_prev = CCMenuItemSpriteExtra::create(pSpr, this, menu_selector(ListPopup::onPrev));
            m_next = CCMenuItemSpriteExtra::create(nSpr, this, menu_selector(ListPopup::onNext));
            m_prev->setPosition({LW / 2 - 60.f, 18.f});
            m_next->setPosition({LW / 2 + 60.f, 18.f});
            m_buttonMenu->addChild(m_prev);
            m_buttonMenu->addChild(m_next);
            m_pageLbl = CCLabelBMFont::create("1/1", "bigFont.fnt");
            m_pageLbl->setScale(.4f);
            m_pageLbl->setPosition({LW / 2, 18.f});
            m_mainLayer->addChild(m_pageLbl);
        }
        rebuild();
        return true;
    }
    virtual void onItem(std::string const& value) = 0;

    void rebuild() {
        for (auto n : m_dyn) n->removeFromParent();
        m_dyn.clear();
        int pages = std::max(1, (int)((m_items.size() + PER_PAGE - 1) / PER_PAGE));
        m_page = std::clamp(m_page, 0, pages - 1);

        if (m_items.empty()) {
            auto l = CCLabelBMFont::create(m_emptyText, "bigFont.fnt");
            fitLabel(l, LW - 60.f, .55f);
            l->setPosition({LW / 2, m_H / 2 - 8.f});
            m_mainLayer->addChild(l);
            m_dyn.push_back(l);
        }
        for (int i = 0; i < PER_PAGE; i++) {
            size_t k = static_cast<size_t>(m_page) * PER_PAGE + i;
            if (k >= m_items.size()) break;
            int r = i / COLS, c = i % COLS;
            auto spr = mkSpr(" ", 164, m_tex, 30.f, .6f);
            float cw = spr->getContentSize().width;
            auto lbl = CCLabelBMFont::create(m_items[k].first.c_str(), "bigFont.fnt");
            fitLabel(lbl, cw - 22.f, .44f);
            lbl->setPosition({cw / 2, spr->getContentSize().height / 2 + 1.f});
            spr->addChild(lbl);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(ListPopup::onRowBtn));
            float x = LW / 2 + (c == 0 ? -1.f : 1.f) * (cw / 2 + 7.f);
            float y = m_H - 66.f - 34.f * r;
            btn->setPosition({x, y});
            btn->setUserObject("value", CCString::create(m_items[k].second));
            m_buttonMenu->addChild(btn);
            m_dyn.push_back(btn);
        }
        if (m_pageLbl) {
            std::string pg = std::to_string(m_page + 1) + "/" + std::to_string(pages);
            m_pageLbl->setString(pg.c_str());
            m_prev->setVisible(m_page > 0);
            m_next->setVisible(m_page + 1 < pages);
        }
    }
    void onRowBtn(CCObject* s) {
        std::string v = static_cast<CCString*>(static_cast<CCNode*>(s)->getUserObject("value"))->getCString();
        onItem(v);
    }
    void onPrev(CCObject*) { if (m_page > 0) { m_page--; rebuild(); } }
    void onNext(CCObject*) { m_page++; rebuild(); }
};

class ExportSelectPopup : public ListPopup {
    bool m_keepCoords = true;
protected:
    bool init(bool keepCoords) {
        m_keepCoords = keepCoords;
        for (auto& n : Bot::list()) m_items.push_back({n, n});
        return initList(
            keepCoords ? "Export Coords" : "Export Inputs",
            keepCoords ? "Select a macro to export with coordinates" : "Select a macro to export inputs only",
            "No saved macros",
            keepCoords ? "GJ_button_01.png" : "GJ_button_02.png"
        );
    }
    void onItem(std::string const& name) override {
        exportMacroAndOpenPicker(name, m_keepCoords);
    }
public:
    static ExportSelectPopup* create(bool keepCoords) {
        auto r = new ExportSelectPopup();
        if (r->init(keepCoords)) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class SavePopup : public BotBase {
    TextInput* m_input = nullptr;
protected:
    bool init() {
        if (!initBase(320.f, 170.f, "Save macro")) return false;
        auto sz = m_mainLayer->getContentSize();
        m_input = TextInput::create(240.f, "Macro name");
        m_input->setPosition({sz.width / 2, sz.height / 2 + 14});
        m_input->setString(Bot::levelName());
        m_mainLayer->addChild(m_input);
        auto cancel = CCMenuItemSpriteExtra::create(mkSpr("Cancel", 92, "GJ_button_06.png"), this, menu_selector(SavePopup::onCancel));
        auto ok = CCMenuItemSpriteExtra::create(mkSpr("Save", 92, "GJ_button_01.png"), this, menu_selector(SavePopup::onSave));
        cancel->setPosition({sz.width / 2 - 62, 34});
        ok->setPosition({sz.width / 2 + 62, 34});
        m_buttonMenu->addChild(cancel);
        m_buttonMenu->addChild(ok);
        return true;
    }
    void onCancel(CCObject*) { this->onClose(nullptr); }
    void onSave(CCObject*) {
        if (Bot::macro.empty()) { FLAlertLayer::create("Macro Bot", "Nothing recorded yet.", "OK")->show(); return; }
        std::string name = std::string(m_input->getString());
        if (Bot::saveOwn(name)) {
            if (!Bot::autoOn) Bot::recording = false;
            bool xd = Bot::exportXd(name);
            Notification::create(xd ? "Macro saved, recording stopped (also in xdBot)" : "Macro saved, recording stopped",
                                 NotificationIcon::Success)->show();
        } else {
            FLAlertLayer::create("Macro Bot", "Invalid name or save error.", "OK")->show();
        }
        this->onClose(nullptr);
    }
public:
    static SavePopup* create() {
        auto r = new SavePopup();
        if (r->init()) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class MacroListPopup : public ListPopup {
    bool m_delete = false;
protected:
    bool init(bool del) {
        m_delete = del;
        for (auto& n : Bot::list()) m_items.push_back({n, n});
        return initList(del ? "Delete macro" : "Load macro",
                        del ? "Tap a macro to delete it" : "Tap a macro to load it",
                        "No saved macros",
                        del ? "GJ_button_06.png" : "GJ_button_01.png");
    }
    void onItem(std::string const& name) override {
        if (!m_delete) {
            if (Bot::load(name))
                FLAlertLayer::create("Macro Bot", "Macro loaded successfully. Now enable Play.", "OK")->show();
            else
                FLAlertLayer::create("Macro Bot", "Could not load the macro.", "OK")->show();
            return;
        }
        Ref<MacroListPopup> self = this;
        geode::createQuickPopup("Delete macro", "Delete \"" + name + "\"? This cannot be undone.",
            "Cancel", "Delete", [self, name](auto*, bool btn2) {
                if (!btn2) return;
                Bot::removeOwn(name);
                Notification::create("Macro deleted", NotificationIcon::Success)->show();
                self->onClose(nullptr);
                MacroListPopup::create(true)->show();
            });
    }
public:
    static MacroListPopup* create(bool del) {
        auto r = new MacroListPopup();
        if (r->init(del)) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class BotPopup : public BotBase {
protected:
    struct RowItem { CCNode* node; SEL_MenuHandler cb; };

    std::vector<CCNode*> m_pg[2];
    int m_curPage = 0;
    CCLabelBMFont* m_speedLbl = nullptr;
    CCDrawNode* m_dots = nullptr;

    template <typename T>
    T* reg(int pg, T* n) {
        if (pg >= 0) m_pg[pg].push_back(n);
        return n;
    }
    CCMenuItemToggler* addTog(SEL_MenuHandler h, bool on, CCPoint p, float sc = .6f, int pg = -1) {
        auto t = CCMenuItemToggler::createWithStandardSprites(this, h, sc);
        t->toggle(on);
        t->setPosition(p);
        m_buttonMenu->addChild(t);
        return reg(pg, t);
    }
    CCLabelBMFont* addLabel(char const* text, char const* font, CCPoint p, float scale, bool left = false, int pg = -1) {
        auto l = CCLabelBMFont::create(text, font);
        l->setScale(scale);
        if (left) l->setAnchorPoint({0.f, .5f});
        l->setPosition(p);
        m_mainLayer->addChild(l);
        return reg(pg, l);
    }
    CCMenuItemSpriteExtra* addBtn(CCNode* spr, SEL_MenuHandler h, CCPoint p, int pg = -1) {
        auto b = CCMenuItemSpriteExtra::create(spr, this, h);
        b->setPosition(p);
        m_buttonMenu->addChild(b);
        return reg(pg, b);
    }
    CCNode* addPanel(float w, float h, CCPoint p, int pg = -1, GLubyte opacity = 92) {
        auto pn = makePanel(w, h, opacity);
        pn->setPosition(p);
        m_mainLayer->addChild(pn);
        return reg(pg, pn);
    }
    // Places buttons in one row, centered on cx, using each button's REAL width.
    // If the row is wider than maxW, every button is shrunk by the same factor.
    void addRow(std::vector<RowItem> items, float cx, float y, float gap, float maxW, int pg = -1) {
        float sumW = 0.f;
        for (auto& it : items) sumW += it.node->getContentSize().width * it.node->getScale();
        float gaps = gap * static_cast<float>(items.empty() ? 0 : items.size() - 1);
        if (sumW + gaps > maxW && sumW > 0.f) {
            float f = std::max(.5f, (maxW - gaps) / sumW);
            for (auto& it : items) it.node->setScale(it.node->getScale() * f);
            sumW *= f;
        }
        float x = cx - (sumW + gaps) / 2.f;
        for (auto& it : items) {
            float w = it.node->getContentSize().width * it.node->getScale();
            auto b = CCMenuItemSpriteExtra::create(it.node, this, it.cb);
            b->setPosition({x + w / 2.f, y});
            m_buttonMenu->addChild(b);
            reg(pg, b);
            x += w + gap;
        }
    }
    CCNode* arrowSpr(bool flip, float sc = .48f) {
        if (CCSpriteFrameCache::get()->spriteFrameByName("GJ_arrow_01_001.png")) {
            auto s = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
            s->setFlipX(flip);
            s->setScale(sc);
            return s;
        }
        return mkSpr(flip ? ">" : "<", 24, "GJ_button_04.png", 18.f, .5f);
    }
    void drawDots() {
        m_dots->clear();
        for (int i = 0; i < 2; i++) {
            m_dots->drawDot({(i - 0.5f) * 14.f, 0.f}, 2.6f,
                i == m_curPage ? ccc4f(1.f, .86f, .25f, 1.f) : ccc4f(.55f, .58f, .65f, .85f));
        }
    }
    void showPage() {
        for (int i = 0; i < 2; i++)
            for (auto n : m_pg[i]) n->setVisible(i == m_curPage);
        drawDots();
    }

    bool init() {
        const float W = 456.f, H = 284.f;
        if (!initBase(W, H, "Macro Bot")) return false;

        // Layout: left column (Macro + Tools cards), right column (Hacks/Settings card)
        // and a footer strip (y = 22) with gear | status | trash.
        const float LCX = 116.f;     // center of the left cards
        const float LCW = 204.f;     // width of the left cards
        const float RCX = 335.f;     // center of the right card

        // ===== MACRO card (y 148..248) =====
        addPanel(LCW, 100.f, {LCX, 198.f}, -1, 95);
        std::string act = "ACTIONS: " + std::to_string(Bot::macro.size());
        auto actLbl = addLabel(act.c_str(), "bigFont.fnt", {26.f, 234.f}, .26f, true);
        fitLabel(actLbl, 64.f, .26f);
        addLabel("MACRO", "goldFont.fnt", {LCX, 234.f}, .54f);

        CCNode* infoSpr = frameIcon("GJ_infoIcon_001.png", .56f);
        if (!infoSpr) infoSpr = mkSpr("?", 22, "GJ_button_04.png", 18.f, .5f);
        addBtn(infoSpr, menu_selector(BotPopup::onInfo), {206.f, 234.f});

        addTog(menu_selector(BotPopup::onRecordTog), Bot::recording, {LCX - 42.f, 208.f}, .8f);
        addTog(menu_selector(BotPopup::onPlay), Bot::playing, {LCX + 42.f, 208.f}, .8f);
        addLabel("RECORD", "bigFont.fnt", {LCX - 42.f, 187.f}, .27f);
        addLabel("PLAY", "bigFont.fnt", {LCX + 42.f, 187.f}, .27f);

        addRow({
            {mkSpr("Save", 66, "GJ_button_01.png", 20.f, .46f), menu_selector(BotPopup::onSave)},
            {mkSpr("Load", 66, "GJ_button_01.png", 20.f, .46f), menu_selector(BotPopup::onLoad)},
        }, LCX, 164.f, 10.f, LCW - 20.f);

        // ===== TOOLS card (y 44..140) =====
        addPanel(LCW, 96.f, {LCX, 92.f}, -1, 95);
        addLabel("TOOLS", "goldFont.fnt", {LCX, 127.f}, .48f);

        addRow({
            {mkSpr(Bot::autoOn ? "Stop Auto" : "Auto Macro", 84, "GJ_button_02.png", 20.f, .42f), menu_selector(BotPopup::onAuto)},
            {mkSpr("Import File", 84, "GJ_button_01.png", 20.f, .42f), menu_selector(BotPopup::onImport)},
        }, LCX, 101.f, 8.f, LCW - 16.f);

        CCNode* folderBtn = makeFolderBtn();
        fitTo(folderBtn, 28.f);
        addRow({
            {folderBtn, menu_selector(BotPopup::onExportCoords)},
            {mkSpr("Coords", 54, "GJ_button_01.png", 20.f, .4f), menu_selector(BotPopup::onExportCoords)},
            {mkSpr("Inputs", 54, "GJ_button_02.png", 20.f, .4f), menu_selector(BotPopup::onExportInputs)},
        }, LCX, 66.f, 8.f, LCW - 16.f);

        // ===== Right card: Hacks / Settings (y 44..248) =====
        addPanel(214.f, 204.f, {RCX, 146.f}, -1, 95);
        m_dots = CCDrawNode::create();
        m_dots->setPosition({RCX, 213.f});
        m_mainLayer->addChild(m_dots);
        addBtn(arrowSpr(false, .46f), menu_selector(BotPopup::onPageFlip), {250.f, 228.f});
        addBtn(arrowSpr(true,  .46f), menu_selector(BotPopup::onPageFlip), {420.f, 228.f});

        // -- Page 0: Hacks --
        addLabel("HACKS", "goldFont.fnt", {RCX, 228.f}, .56f, false, 0);

        addPanel(190.f, 26.f, {RCX, 190.f}, 0, 65);
        addLabel("Speedhack", "bigFont.fnt", {248.f, 190.f}, .31f, true, 0);
        m_speedLbl = addLabel(fmt::format("{:.2f}", Bot::speedValue()).c_str(), "bigFont.fnt", {366.f, 190.f}, .31f, false, 0);
        addBtn(arrowSpr(false, .32f), menu_selector(BotPopup::onSpeedMinus), {342.f, 190.f}, 0);
        addBtn(arrowSpr(true,  .32f), menu_selector(BotPopup::onSpeedPlus),  {390.f, 190.f}, 0);
        addTog(menu_selector(BotPopup::onSpeedTog), Bot::speedOn, {414.f, 190.f}, .54f, 0);

        addPanel(190.f, 26.f, {RCX, 158.f}, 0, 65);
        addLabel("Noclip", "bigFont.fnt", {248.f, 158.f}, .31f, true, 0);
        addTog(menu_selector(BotPopup::onNoclip), Bot::noclip, {414.f, 158.f}, .54f, 0);

        addPanel(190.f, 26.f, {RCX, 126.f}, 0, 65);
        addLabel("Input Fixes", "bigFont.fnt", {248.f, 126.f}, .31f, true, 0);
        auto fixT = addTog(menu_selector(BotPopup::onSetting), Bot::setBDef("input-fixes", true), {414.f, 126.f}, .54f, 0);
        fixT->setUserObject("key", CCString::create("input-fixes"));

        auto tip = addLabel("Clock button (top right) toggles speed in a level", "bigFont.fnt", {RCX, 88.f}, .25f, false, 0);
        fitLabel(tip, 188.f, .25f);
        tip->setOpacity(175);

        // -- Page 1: Settings --
        addLabel("SETTINGS", "goldFont.fnt", {RCX, 228.f}, .56f, false, 1);
        struct Row { char const* text; char const* key; bool def; };
        Row rows[] = {
            {"Auto Restart", "auto-restart-play", true},
            {"Auto Safe Mode", "auto-safe-mode", false},
            {"Cheat Indicator", "cheat-indicator", false},
            {"Watermark", "watermark", false},
            {"Click Sounds", "click-sounds", false},
        };
        float y = 194.f;
        for (auto& r : rows) {
            addPanel(190.f, 22.f, {RCX, y}, 1, 65);
            auto lbl = addLabel(r.text, "bigFont.fnt", {248.f, y}, .28f, true, 1);
            fitLabel(lbl, 140.f, .28f);
            auto t = addTog(menu_selector(BotPopup::onSetting), Bot::setBDef(r.key, r.def), {414.f, y}, .48f, 1);
            t->setUserObject("key", CCString::create(r.key));
            y -= 24.f;
        }
        addRow({
            {mkSpr("More Settings", 104, "GJ_button_04.png", 20.f, .44f), menu_selector(BotPopup::onMoreSettings)},
        }, RCX, 68.f, 0.f, 190.f, 1);

        // ===== Footer (y = 22): gear | status | trash =====
        std::string mode = Bot::autoOn ? "Auto Macro" : Bot::recording ? "Recording" : Bot::playing ? "Playing" : "Idle";
        std::string nm = !Bot::macroName.empty() ? Bot::macroName : (Bot::macro.empty() ? "none" : "unsaved");
        std::string st = nm + " | " + mode;
        addPanel(190.f, 22.f, {W / 2, 22.f}, -1, 90);
        auto stLbl = addLabel(st.c_str(), "bigFont.fnt", {W / 2, 22.f}, .27f);
        fitLabel(stLbl, 176.f, .27f);

        CCNode* gear = makeGearIcon();
        fitTo(gear, 30.f);
        addBtn(gear, menu_selector(BotPopup::onMoreSettings), {34.f, 22.f});

        CCNode* trash = makeTrashIcon();
        fitTo(trash, 30.f);
        addBtn(trash, menu_selector(BotPopup::onDelete), {W - 34.f, 22.f});

        showPage();
        return true;
    }

    void onInfo(CCObject*) {
        FLAlertLayer::create("Macro Bot",
            "<cg>Record</c>: records your inputs (practice mode).\n"
            "<cg>Play</c>: replays the loaded macro.\n"
            "<cg>Auto Restart</c>: restarts the level when enabling Play.\n"
            "<cg>Save / Load</c>: manage your macros.\n"
            "<cg>Trash icon (bottom-right)</c>: delete saved macros.\n"
            "<cg>Folder icon</c>: export macros.\n"
            "<cg>Gear icon (bottom-left)</c>: open mod settings.\n"
            "<cg>Import File</c>: .macro, .gdr (xdBot) and .gdr.json.",
            "OK")->show();
    }
    void onPageFlip(CCObject*) { m_curPage = 1 - m_curPage; showPage(); }
    void onNoclip(CCObject* s) { Bot::noclip = !static_cast<CCMenuItemToggler*>(s)->isToggled(); }
    void onSpeedTog(CCObject* s) { Bot::speedOn = !static_cast<CCMenuItemToggler*>(s)->isToggled(); }
    void changeSpeed(double delta) {
        double v = std::clamp(std::round((Bot::speedValue() + delta) * 100.0) / 100.0, 0.05, 2.0);
        Mod::get()->setSettingValue<double>("speed-value", v);
        m_speedLbl->setString(fmt::format("{:.2f}", v).c_str());
    }
    void onSpeedMinus(CCObject*) { changeSpeed(-0.05); }
    void onSpeedPlus(CCObject*) { changeSpeed(0.05); }

    void onRecordTog(CCObject* s) {
        bool on = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        if (!on) {
            Bot::recording = false;
            Notification::create("Recording stopped", NotificationIcon::Info)->show();
            return;
        }
        auto pl = PlayLayer::get();
        if (!pl) return;
        Bot::autoOn = false;
        Bot::macro.clear(); Bot::macroName.clear(); Bot::idx = 0; Bot::lastFrame = -1; Bot::fixStarted = false;
        Bot::playing = false;
        Bot::recording = true;
        if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);
        this->onClose(nullptr);
        if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0))
            pause->onResume(nullptr);
        pl->resetLevel();
        Notification::create("Recording macro (practice mode)", NotificationIcon::Info)->show();
    }
    void onPlay(CCObject* s) {
        auto t = static_cast<CCMenuItemToggler*>(s);
        bool on = !t->isToggled();
        if (on && Bot::macro.empty()) {
            t->toggle(true);
            FLAlertLayer::create("Macro Bot", "Record or load a macro first.", "OK")->show();
            return;
        }
        Bot::playing = on;
        Bot::fixStarted = false;
        if (on) {
            Bot::recording = false;
            Bot::autoOn = false;
            Bot::idx = 0;
            Bot::lastFrame = -1;
            if (Bot::setBDef("auto-restart-play", true)) {
                if (auto pl = PlayLayer::get()) {
                    this->onClose(nullptr);
                    if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0))
                        pause->onResume(nullptr);
                    pl->resetLevel();
                }
            }
        }
    }
    void onSetting(CCObject* s) {
        auto t = static_cast<CCMenuItemToggler*>(s);
        auto key = static_cast<CCString*>(t->getUserObject("key"))->getCString();
        if (Mod::get()->hasSetting(key)) {
            Mod::get()->setSettingValue<bool>(key, !t->isToggled());
        }
    }
    void onSave(CCObject*) { SavePopup::create()->show(); }
    void onLoad(CCObject*) { MacroListPopup::create(false)->show(); }
    void onDelete(CCObject*) { MacroListPopup::create(true)->show(); }
    void onImport(CCObject*) { pickMacroFile(); }
    void onExportCoords(CCObject*) { ExportSelectPopup::create(true)->show(); }
    void onExportInputs(CCObject*) { ExportSelectPopup::create(false)->show(); }
    void onMoreSettings(CCObject*) { geode::openSettingsPopup(Mod::get()); }
    void onAuto(CCObject*) {
        if (!PlayLayer::get()) return;
        if (Bot::autoOn) {
            Bot::stopAuto("Auto Macro stopped.", true);
            this->onClose(nullptr);
            return;
        }
        Ref<BotPopup> self = this;
        geode::createQuickPopup("Auto Macro (experimental)",
            "This feature searches for a safe path through the level and clicks automatically. "
            "If it dies it goes back a bit and retries (up to 8 times). "
            "It is <cr>NOT 100% accurate</c>, it can fail, be slow while generating, or even crash the game. "
            "Do you want to continue?",
            "Cancel", "Accept", [self](auto*, bool btn2) {
                if (!btn2) return;
                self->onClose(nullptr);
                Bot::startAuto();
            });
    }
public:
    static BotPopup* create() {
        auto r = new BotPopup();
        if (r->init()) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class $modify(BotPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        Bot::resetTimeScale();
        auto spr = CircleButtonSprite::create(
            CCLabelBMFont::create("B", "bigFont.fnt"), CircleBaseColor::Green, CircleBaseSize::Small);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(BotPause::onBot));
        btn->setID("macro-bot-button"_spr);
        auto leftMenu = this->getChildByID("left-button-menu");
        if (leftMenu) {
            leftMenu->addChild(btn);
            leftMenu->updateLayout();
        } else {
            auto fallbackMenu = CCMenu::create();
            fallbackMenu->setPosition({30.f, 30.f});
            fallbackMenu->addChild(btn);
            this->addChild(fallbackMenu);
        }
    }
    void onBot(CCObject*) { BotPopup::create()->show(); }
};
