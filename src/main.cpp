#include <Geode/Geode.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;
namespace fs = std::filesystem;

struct Action { int frame; int button; bool down; bool p1; };
struct Ev { int off; bool down; };
struct ThemeInfo { char const* tex; bool tinted; ccColor3B color; };

namespace Bot {
    inline std::vector<Action> macro;
    inline std::string macroName;
    inline bool recording = false;
    inline bool playing = false;
    inline bool injecting = false;
    inline int lastFrame = -1;
    inline size_t idx = 0;
    inline bool completedWithBot = false;
    inline bool forcedTest = false;

    // Auto Macro
    inline bool autoOn = false;
    inline bool simulating = false;
    inline bool simDied = false;
    inline bool simDone = false;
    inline bool curDown = false;
    inline std::vector<Ev> plan;
    inline size_t planIdx = 0;
    inline int planStart = -100000;
    constexpr int HORIZON = 150;
    constexpr int REPLAN_EVERY = 75;
    constexpr int BASE_TPS = 240;

    inline bool botActive() { return recording || playing || autoOn; }
    inline bool setB(char const* key) { return Mod::get()->getSettingValue<bool>(key); }
    inline void clickSound() {
        if (setB("click-sounds"))
            FMODAudioEngine::sharedEngine()->playEffect("playSound_01.ogg", 1.f, 0.f, 1.f);
    }
    inline int frameOf(GJBaseGameLayer* l) { return static_cast<int>(l->m_gameState.m_currentProgress); }

    // Mensaje final: se puede cambiar, pero nunca queda vacio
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
        if (name == "Dark")   return {"square02_001.png", true, {35, 35, 40}};
        if (name == "Blue")   return {"square02_001.png", true, {30, 60, 130}};
        if (name == "Purple") return {"square02_001.png", true, {70, 35, 115}};
        if (name == "Red")    return {"square02_001.png", true, {120, 30, 35}};
        if (name == "Green")  return {"square02_001.png", true, {30, 95, 50}};
        if (name == "Custom") return {"square02_001.png", true, Mod::get()->getSettingValue<ccColor3B>("custom-color")};
        return {"GJ_square01.png", false, {255, 255, 255}};
    }

    inline fs::path dir() {
        auto d = fs::path(Mod::get()->getSaveDir().string()) / "macros";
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
        for (char c : n) if (isalnum((unsigned char)c) || c == ' ' || c == '_' || c == '-') o += c;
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
    inline bool saveOwn(std::string const& name) {
        auto n = clean(name);
        if (n.empty()) return false;
        std::ofstream f(dir() / (n + ".macro"));
        if (!f) return false;
        for (auto& a : macro) f << a.frame << ' ' << a.button << ' ' << a.down << ' ' << a.p1 << '\n';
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
        f << "{\"author\":\"\",\"botInfo\":{\"name\":\"Macro Bot\",\"version\":\"1.2.0\"},"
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
        std::vector<Action> m; int fr, b, d, p;
        while (f >> fr >> b >> d >> p) m.push_back({fr, b, (bool)d, (bool)p});
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        macro = std::move(m); idx = 0; lastFrame = -1; macroName = name;
        return true;
    }
    inline std::vector<std::string> list() {
        std::vector<std::string> r; std::error_code ec;
        for (auto& e : fs::directory_iterator(dir(), ec))
            if (e.path().extension() == ".macro") r.push_back(e.path().stem().string());
        std::sort(r.begin(), r.end());
        return r;
    }
    inline std::vector<fs::path> listXd() {
        std::vector<fs::path> r; std::error_code ec;
        if (!xdExists()) return r;
        for (auto& e : fs::directory_iterator(xdDir(), ec)) {
            auto fn = e.path().filename().string();
            if (fn.size() > 9 && fn.substr(fn.size() - 9) == ".gdr.json") r.push_back(e.path());
        }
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
    // Importa .gdr.json de xdBot. TPS automatico: convierte los frames si el framerate no es 240.
    inline bool importXd(fs::path const& path, std::string& outName) {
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
        outName = clean(fn.substr(0, fn.size() - 9));
        if (outName.empty()) outName = "imported";
        macro = std::move(m); idx = 0; lastFrame = -1; macroName = outName;
        return true;
    }

    // ---- Auto Macro ----
    inline int simulate(PlayLayer* pl, std::vector<Ev> const& evs, bool startDown) {
        int start = frameOf(pl);
        auto cp = pl->createCheckpoint();
        if (!cp) return 0;
        cp->retain();
        simulating = true; simDied = false; simDone = false;
        size_t i = 0;
        int survived = HORIZON;
        int iters = 0;
        while (frameOf(pl) < start + HORIZON && iters++ < HORIZON * 4) {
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
        pl->m_gameState.m_currentProgress = start;
        pl->handleButton(startDown, 1, true);
        simulating = false;
        return survived;
    }
    inline void replan(PlayLayer* pl) {
        bool cur = curDown;
        std::vector<std::vector<Ev>> cands;
        cands.push_back({});
        cands.push_back({{0, !cur}});
        for (int t : {10, 25, 50}) cands.push_back({{0, !cur}, {t, cur}});
        for (int d : {12, 30}) cands.push_back({{d, !cur}});
        int bestLen = -1; size_t best = 0;
        for (size_t c = 0; c < cands.size(); c++) {
            int len = simulate(pl, cands[c], cur);
            if (len > bestLen) { bestLen = len; best = c; }
            if (len >= HORIZON) break;
        }
        plan = cands[best];
        planIdx = 0;
        planStart = frameOf(pl);
    }
    inline void stopAuto(char const* msg, bool ok) {
        autoOn = false; recording = false; plan.clear();
        Notification::create(msg, ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
    }
    inline void startAuto() {
        auto pl = PlayLayer::get();
        if (!pl) return;
        macro.clear(); macroName.clear(); idx = 0; lastFrame = -1;
        playing = false; recording = true; autoOn = true;
        curDown = false; plan.clear(); planIdx = 0; planStart = -100000;
        if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);
        if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0))
            pause->onResume(nullptr);
        pl->resetLevel();
        Notification::create("Auto Macro started. Do not touch the screen.", NotificationIcon::Info)->show();
    }
}

// ---------------- Hooks del juego ----------------
class $modify(BotGJBGL, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        if (Bot::simulating) { GJBaseGameLayer::handleButton(down, button, p1); return; }
        if (PlayLayer::get()) {
            if (Bot::playing && !Bot::injecting) return;
            if (Bot::recording && !Bot::injecting) {
                int frame = static_cast<int>(m_gameState.m_currentProgress);
                Bot::macro.push_back({frame, button, down, p1});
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
                    Bot::idx = std::lower_bound(Bot::macro.begin(), Bot::macro.end(), f,
                        [](Action const& a, int v){ return a.frame < v; }) - Bot::macro.begin();
                }
                Bot::lastFrame = f;
                while (Bot::idx < Bot::macro.size() && Bot::macro[Bot::idx].frame <= f) {
                    auto& a = Bot::macro[Bot::idx++];
                    Bot::injecting = true;
                    this->handleButton(a.down, a.button, a.p1);
                    Bot::injecting = false;
                    if (a.down) Bot::clickSound();
                }
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(BotPlayLayer, PlayLayer) {
    // Punto rojo y marca de agua: se crean y actualizan en cada frame
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (Bot::simulating) return;
        bool active = Bot::botActive();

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
            dot->setPosition({10.f, 10.f}); // esquina de abajo a la izquierda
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
        if (Bot::autoOn && !Bot::simulating) {
            int f = Bot::frameOf(this);
            if (f < Bot::planStart || f >= Bot::planStart + Bot::REPLAN_EVERY)
                Bot::replan(this);
            while (Bot::planIdx < Bot::plan.size() && Bot::planStart + Bot::plan[Bot::planIdx].off <= f) {
                Bot::curDown = Bot::plan[Bot::planIdx].down;
                this->handleButton(Bot::curDown, 1, true);
                if (Bot::curDown) Bot::clickSound();
                Bot::planIdx++;
            }
        }
        PlayLayer::update(dt);
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (Bot::simulating) { Bot::simDied = true; return; }
        if (Bot::autoOn) Bot::stopAuto("Auto Macro failed: the player died.", false);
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
            m_isTestMode = true; // en modo de prueba no se guarda nada
            Bot::forcedTest = true;
        }
        PlayLayer::levelComplete();
    }
    void resetLevel() {
        if (Bot::forcedTest) { m_isTestMode = false; Bot::forcedTest = false; }
        Bot::completedWithBot = false;
        PlayLayer::resetLevel();
    }
    void onQuit() {
        if (Bot::forcedTest) { m_isTestMode = false; Bot::forcedTest = false; }
        Bot::recording = false;
        Bot::playing = false;
        Bot::autoOn = false;
        Bot::lastFrame = -1;
        PlayLayer::onQuit();
    }
};

// Auto Safe Mode: no guardar porcentaje mientras el bot esta activo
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

// Mensaje final: reemplaza el texto blanco ("Not bad!") y NO se puede desactivar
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
        if (m_mainLayer) {
            for (auto child : CCArrayExt<CCNode*>(m_mainLayer->getChildren())) {
                if (auto l = typeinfo_cast<CCLabelBMFont*>(child)) {
                    if (std::string(l->getFntFile()) == "bigFont.fnt") { target = l; break; }
                }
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

// ---------------- Interfaz ----------------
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

// Importa un archivo .macro o .gdr.json y lo deja cargado
static bool importAny(fs::path const& path, std::string& outName) {
    auto ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    if (ext == ".macro") {
        std::ifstream f(path);
        if (!f) return false;
        std::vector<Action> m; int fr, b, d, p;
        while (f >> fr >> b >> d >> p) m.push_back({fr, b, (bool)d, (bool)p});
        if (m.empty()) return false;
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        outName = Bot::clean(path.stem().string());
        if (outName.empty()) outName = "imported";
        Bot::macro = std::move(m); Bot::idx = 0; Bot::lastFrame = -1; Bot::macroName = outName;
        return true;
    }
    if (ext == ".json") {
        std::string tmp;
        if (!Bot::importXd(path, tmp)) return false;
        auto base = path.filename().string();
        if (base.size() > 9 && base.substr(base.size() - 9) == ".gdr.json") base = base.substr(0, base.size() - 9);
        else base = path.stem().string();
        outName = Bot::clean(base);
        if (outName.empty()) outName = "imported";
        Bot::macroName = outName;
        return true;
    }
    return false;
}

// Abre el selector de archivos del sistema
static void pickMacroFile() {
    static EventListener<Task<geode::Result<fs::path>>> s_listener;
    s_listener.bind([](Task<geode::Result<fs::path>>::Event* ev) {
        if (ev->isCancelled()) return;
        auto v = ev->getValue();
        if (!v) return;
        if (!v->isOk()) {
            Notification::create("Could not open the file", NotificationIcon::Error)->show();
            return;
        }
        std::string name;
        if (importAny(v->unwrap(), name)) {
            Bot::saveOwn(name);
            FLAlertLayer::create("Macro Bot",
                ("Macro \"" + name + "\" loaded. Now enable Play.").c_str(), "OK")->show();
        } else {
            FLAlertLayer::create("Macro Bot", "That file is not a valid macro.", "OK")->show();
        }
    });
    geode::utils::file::FilePickOptions opts;
    opts.filters.push_back({"Macro files", {"*.macro", "*.json"}});
    s_listener.setFilter(geode::utils::file::pick(geode::utils::file::PickMode::OpenFile, opts));
}

// Base de todos los menus: aplica el tema elegido en los ajustes
class BotBase : public Popup {
protected:
    bool initBase(float w, float h, char const* title) {
        auto th = Bot::theme();
        if (!Popup::init(w, h, th.tex)) return false;
        if (th.tinted) m_bgSprite->setColor(th.color);
        this->setTitle(title);
        return true;
    }
    static CCNode* makePanel(float w, float h) {
        auto p = CCScale9Sprite::create("square02_001.png", {0, 0, 80, 80});
        p->setContentSize({w, h});
        p->setColor({0, 0, 0});
        p->setOpacity(100);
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
        h->setScale(.35f);
        h->setOpacity(190);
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
            auto spr = mkSpr(" ", 160, m_tex, 30.f, .6f);
            float cw = spr->getContentSize().width;
            auto lbl = CCLabelBMFont::create(m_items[k].first.c_str(), "bigFont.fnt");
            fitLabel(lbl, cw - 20.f, .45f);
            lbl->setPosition({cw / 2, spr->getContentSize().height / 2 + 1.f});
            spr->addChild(lbl);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(ListPopup::onRowBtn));
            float x = LW / 2 + (c == 0 ? -1.f : 1.f) * (cw / 2 + 6.f);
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
        auto cancel = CCMenuItemSpriteExtra::create(mkSpr("Cancel", 90, "GJ_button_06.png"), this, menu_selector(SavePopup::onCancel));
        auto ok = CCMenuItemSpriteExtra::create(mkSpr("Save", 90, "GJ_button_01.png"), this, menu_selector(SavePopup::onSave));
        cancel->setPosition({sz.width / 2 - 60, 34});
        ok->setPosition({sz.width / 2 + 60, 34});
        m_buttonMenu->addChild(cancel);
        m_buttonMenu->addChild(ok);
        return true;
    }
    void onCancel(CCObject*) { this->onClose(nullptr); }
    void onSave(CCObject*) {
        if (Bot::macro.empty()) { FLAlertLayer::create("Macro Bot", "Nothing recorded yet.", "OK")->show(); return; }
        std::string name = std::string(m_input->getString());
        if (Bot::saveOwn(name)) {
            // Al guardar, se detiene la grabacion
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

// Menu principal al estilo xdBot
class BotPopup : public BotBase {
protected:
    CCMenuItemToggler* addTog(SEL_MenuHandler h, bool on, CCPoint p, float sc = .6f) {
        auto t = CCMenuItemToggler::createWithStandardSprites(this, h, sc);
        t->toggle(on);
        t->setPosition(p);
        m_buttonMenu->addChild(t);
        return t;
    }
    CCLabelBMFont* addLabel(char const* text, char const* font, CCPoint p, float scale, bool left = false) {
        auto l = CCLabelBMFont::create(text, font);
        l->setScale(scale);
        if (left) l->setAnchorPoint({0.f, .5f});
        l->setPosition(p);
        m_mainLayer->addChild(l);
        return l;
    }
    void addBtn(ButtonSprite* spr, SEL_MenuHandler h, CCPoint p) {
        auto b = CCMenuItemSpriteExtra::create(spr, this, h);
        b->setPosition(p);
        m_buttonMenu->addChild(b);
    }
    void addPanel(float w, float h, CCPoint p) {
        auto pn = makePanel(w, h);
        pn->setPosition(p);
        m_mainLayer->addChild(pn);
    }

    bool init() {
        const float W = 440.f, H = 262.f;
        if (!initBase(W, H, "Macro Bot")) return false;

        // ---- Panel Macro (arriba izquierda) ----
        addPanel(200.f, 128.f, {115.f, 160.f});
        addLabel("Macro", "goldFont.fnt", {115.f, 206.f}, .6f);
        std::string act = "Actions: " + std::to_string(Bot::macro.size());
        addLabel(act.c_str(), "bigFont.fnt", {28.f, 206.f}, .28f, true);

        addTog(menu_selector(BotPopup::onRecordTog), Bot::recording, {72.f, 178.f}, .75f);
        addTog(menu_selector(BotPopup::onPlay), Bot::playing, {158.f, 178.f}, .75f);
        addLabel("Record", "bigFont.fnt", {72.f, 152.f}, .32f);
        addLabel("Play", "bigFont.fnt", {158.f, 152.f}, .32f);

        addBtn(mkSpr("Save",   54, "GJ_button_01.png", 26.f, .55f), menu_selector(BotPopup::onSave),   {45.f, 120.f});
        addBtn(mkSpr("Load",   54, "GJ_button_01.png", 26.f, .55f), menu_selector(BotPopup::onLoad),   {115.f, 120.f});
        addBtn(mkSpr("Delete", 54, "GJ_button_06.png", 26.f, .55f), menu_selector(BotPopup::onDelete), {185.f, 120.f});

        // ---- Panel Tools (abajo izquierda) ----
        addPanel(200.f, 92.f, {115.f, 62.f});
        addLabel("Tools", "goldFont.fnt", {115.f, 96.f}, .55f);
        addBtn(mkSpr(Bot::autoOn ? "Stop Auto" : "Auto Macro", 120, "GJ_button_02.png", 26.f, .6f),
               menu_selector(BotPopup::onAuto), {115.f, 70.f});
        addBtn(mkSpr("Import file", 120, "GJ_button_01.png", 26.f, .6f),
               menu_selector(BotPopup::onImport), {115.f, 36.f});

        // ---- Panel Settings (derecha) ----
        addPanel(195.f, 226.f, {328.f, 131.f});
        addLabel("Settings", "goldFont.fnt", {328.f, 228.f}, .6f);
        struct Row { char const* text; char const* key; };
        Row rows[] = {
            {"Auto Safe Mode", "auto-safe-mode"},
            {"Cheat Indicator", "cheat-indicator"},
            {"Watermark", "watermark"},
            {"Click Sounds", "click-sounds"},
        };
        float y = 198.f;
        for (auto& r : rows) {
            addLabel(r.text, "bigFont.fnt", {244.f, y}, .33f, true);
            auto t = addTog(menu_selector(BotPopup::onSetting), Bot::setB(r.key), {408.f, y}, .55f);
            t->setUserObject("key", CCString::create(r.key));
            y -= 32.f;
        }
        addBtn(mkSpr("More Settings", 130, "GJ_button_04.png", 26.f, .55f),
               menu_selector(BotPopup::onMoreSettings), {328.f, 36.f});

        // Estado actual abajo del panel de settings
        std::string mode = Bot::autoOn ? "Auto Macro" : Bot::recording ? "Recording" : Bot::playing ? "Playing" : "Idle";
        std::string nm = !Bot::macroName.empty() ? Bot::macroName : (Bot::macro.empty() ? "none" : "unsaved");
        std::string st = nm + " | " + mode;
        auto stLbl = addLabel(st.c_str(), "bigFont.fnt", {328.f, 66.f}, .3f);
        fitLabel(stLbl, 175.f, .3f);
        return true;
    }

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
        Bot::macro.clear(); Bot::macroName.clear(); Bot::idx = 0; Bot::lastFrame = -1;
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
            t->toggle(true); // el juego lo voltea despues: queda apagado
            FLAlertLayer::create("Macro Bot", "Record or load a macro first.", "OK")->show();
            return;
        }
        Bot::playing = on;
        if (on) { Bot::recording = false; Bot::autoOn = false; Bot::idx = 0; Bot::lastFrame = -1; }
    }
    void onSetting(CCObject* s) {
        auto t = static_cast<CCMenuItemToggler*>(s);
        auto key = static_cast<CCString*>(t->getUserObject("key"))->getCString();
        Mod::get()->setSettingValue<bool>(key, !t->isToggled());
    }
    void onSave(CCObject*) { SavePopup::create()->show(); }
    void onLoad(CCObject*) { MacroListPopup::create(false)->show(); }
    void onDelete(CCObject*) { MacroListPopup::create(true)->show(); }
    void onImport(CCObject*) { pickMacroFile(); }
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
            "It is <cr>NOT 100% accurate</c>, it can fail, be very slow while generating, or even crash the game. "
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
