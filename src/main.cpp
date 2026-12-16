#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>

using namespace geode::prelude;
namespace fs = std::filesystem;

struct Action { int frame; int button; bool down; bool p1; };
struct Ev { int off; bool down; };

namespace Bot {
    inline std::vector<Action> macro;
    inline bool recording = false;
    inline bool playing = false;
    inline bool injecting = false;
    inline int lastFrame = -1;
    inline size_t idx = 0;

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

    inline int frameOf(GJBaseGameLayer* l) { return static_cast<int>(l->m_gameState.m_currentProgress); }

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
        f << "{\"author\":\"\",\"botInfo\":{\"name\":\"Macro Bot\",\"version\":\"1.0.0\"},"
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
        macro = std::move(m); idx = 0; lastFrame = -1;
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
    inline bool importXd(fs::path const& path, std::string& outName) {
        std::ifstream f(path);
        if (!f) return false;
        std::stringstream ss; ss << f.rdbuf();
        std::string s = ss.str();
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
            m.push_back({(int)fr, (int)btn, down, !p2});
            p = b + 1;
        }
        if (m.empty()) return false;
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        auto fn = path.filename().string();
        outName = clean(fn.substr(0, fn.size() - 9));
        if (outName.empty()) outName = "imported";
        macro = std::move(m); idx = 0; lastFrame = -1;
        return true;
    }

    // ---- Auto Macro: simula hacia adelante y devuelve cuantos frames sobrevive ----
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
        pl->handleButton(startDown, 1, true); // restaura el estado del boton
        simulating = false;
        return survived;
    }
    inline void replan(PlayLayer* pl) {
        bool cur = curDown;
        std::vector<std::vector<Ev>> cands;
        cands.push_back({});                                   // no cambiar nada
        cands.push_back({{0, !cur}});                          // cambiar ahora y mantener
        for (int t : {10, 25, 50}) cands.push_back({{0, !cur}, {t, cur}}); // clic corto
        for (int d : {12, 30}) cands.push_back({{d, !cur}});   // esperar y cambiar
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
        macro.clear(); idx = 0; lastFrame = -1;
        playing = false; recording = true; autoOn = true;
        curDown = false; plan.clear(); planIdx = 0; planStart = -100000;
        if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);
        if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0))
            pause->onResume(nullptr);
        pl->resetLevel();
        Notification::create("Auto Macro started. Do not touch the screen.", NotificationIcon::Info)->show();
    }
}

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
                }
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(BotPlayLayer, PlayLayer) {
    void update(float dt) {
        if (Bot::autoOn && !Bot::simulating) {
            int f = Bot::frameOf(this);
            if (f < Bot::planStart || f >= Bot::planStart + Bot::REPLAN_EVERY)
                Bot::replan(this);
            while (Bot::planIdx < Bot::plan.size() && Bot::planStart + Bot::plan[Bot::planIdx].off <= f) {
                Bot::curDown = Bot::plan[Bot::planIdx].down;
                this->handleButton(Bot::curDown, 1, true);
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
        if (Bot::autoOn) Bot::stopAuto("Auto Macro finished the level!", true);
        else if (Bot::recording) {
            Bot::recording = false;
            Notification::create("Macro recorded (level complete)", NotificationIcon::Success)->show();
        }
        PlayLayer::levelComplete();
    }
    void onQuit() {
        Bot::recording = false;
        Bot::autoOn = false;
        Bot::lastFrame = -1;
        PlayLayer::onQuit();
    }
};

static ButtonSprite* mkSpr(char const* t, int w, char const* tex, float h = 30.f, float sc = .7f) {
    return ButtonSprite::create(t, w, true, "goldFont.fnt", tex, h, sc);
}

class SavePopup : public Popup {
    TextInput* m_input = nullptr;
protected:
    bool init() {
        if (!Popup::init(320.f, 180.f)) return false;
        this->setTitle("Save macro");
        auto sz = m_mainLayer->getContentSize();
        m_input = TextInput::create(240.f, "Macro name");
        m_input->setPosition({sz.width / 2, sz.height / 2 + 15});
        m_input->setString(Bot::levelName());
        m_mainLayer->addChild(m_input);
        auto cancel = CCMenuItemSpriteExtra::create(mkSpr("Cancel", 100, "GJ_button_06.png"), this, menu_selector(SavePopup::onCancel));
        auto ok = CCMenuItemSpriteExtra::create(mkSpr("Save", 100, "GJ_button_01.png"), this, menu_selector(SavePopup::onSave));
        cancel->setPosition({sz.width / 2 - 65, 35});
        ok->setPosition({sz.width / 2 + 65, 35});
        m_buttonMenu->addChild(cancel);
        m_buttonMenu->addChild(ok);
        return true;
    }
    void onCancel(CCObject*) { this->onClose(nullptr); }
    void onSave(CCObject*) {
        if (Bot::macro.empty()) { FLAlertLayer::create("Macro Bot", "Nothing recorded yet.", "OK")->show(); return; }
        std::string name = std::string(m_input->getString());
        if (Bot::saveOwn(name)) {
            bool xd = Bot::exportXd(name);
            Notification::create(xd ? "Macro saved (also in xdBot)" : "Macro saved", NotificationIcon::Success)->show();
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

// Lista de macros: modo Load o modo Delete
class MacroListPopup : public Popup {
    bool m_delete = false;
protected:
    bool init(bool del) {
        m_delete = del;
        if (!Popup::init(460.f, 280.f)) return false;
        this->setTitle(del ? "Delete macro" : "Load macro");
        auto sz = m_mainLayer->getContentSize();
        auto names = Bot::list();
        if (names.empty()) {
            auto l = CCLabelBMFont::create("No saved macros", "bigFont.fnt");
            l->setScale(.6f); l->setPosition(sz / 2);
            m_mainLayer->addChild(l);
            return true;
        }
        float w = sz.width - 50.f, h = sz.height - 70.f, rowH = 44.f;
        auto scroll = ScrollLayer::create({w, h});
        scroll->setPosition({25.f, 18.f});
        float total = std::max(rowH * names.size(), h);
        scroll->m_contentLayer->setContentSize({w, total});
        float y = total - rowH / 2;
        for (auto& n : names) {
            auto lbl = CCLabelBMFont::create(n.c_str(), "bigFont.fnt");
            lbl->limitLabelWidth(w - 150.f, .6f, .2f);
            lbl->setAnchorPoint({0, .5f});
            lbl->setPosition({10.f, y});
            scroll->m_contentLayer->addChild(lbl);
            auto rowMenu = CCMenu::create();
            rowMenu->setPosition({0, 0});
            auto spr = del ? mkSpr("Delete", 90, "GJ_button_06.png", 30.f, .6f)
                           : mkSpr("Load", 90, "GJ_button_01.png", 30.f, .6f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(MacroListPopup::onPick));
            btn->setPosition({w - 60.f, y});
            btn->setUserObject("name", CCString::create(n));
            rowMenu->addChild(btn);
            scroll->m_contentLayer->addChild(rowMenu);
            y -= rowH;
        }
        scroll->m_contentLayer->setPositionY(h - total);
        m_mainLayer->addChild(scroll);
        return true;
    }
    void onPick(CCObject* s) {
        std::string name = static_cast<CCString*>(static_cast<CCNode*>(s)->getUserObject("name"))->getCString();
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

// Carpeta de xdBot
class FolderPopup : public Popup {
protected:
    bool init() {
        if (!Popup::init(460.f, 280.f)) return false;
        this->setTitle("xdBot folder");
        auto sz = m_mainLayer->getContentSize();
        auto files = Bot::listXd();
        if (files.empty()) {
            auto l = CCLabelBMFont::create(Bot::xdExists() ? "No .gdr.json macros in xdBot" : "xdBot folder not found", "bigFont.fnt");
            l->limitLabelWidth(sz.width - 40.f, .6f, .2f);
            l->setPosition(sz / 2);
            m_mainLayer->addChild(l);
            return true;
        }
        float w = sz.width - 50.f, h = sz.height - 70.f, rowH = 44.f;
        auto scroll = ScrollLayer::create({w, h});
        scroll->setPosition({25.f, 18.f});
        float total = std::max(rowH * files.size(), h);
        scroll->m_contentLayer->setContentSize({w, total});
        float y = total - rowH / 2;
        for (auto& p : files) {
            auto fn = p.filename().string();
            auto shown = fn.substr(0, fn.size() - 9);
            auto lbl = CCLabelBMFont::create(shown.c_str(), "bigFont.fnt");
            lbl->limitLabelWidth(w - 160.f, .6f, .2f);
            lbl->setAnchorPoint({0, .5f});
            lbl->setPosition({10.f, y});
            scroll->m_contentLayer->addChild(lbl);
            auto rowMenu = CCMenu::create();
            rowMenu->setPosition({0, 0});
            auto btn = CCMenuItemSpriteExtra::create(mkSpr("Import", 100, "GJ_button_01.png", 30.f, .6f), this, menu_selector(FolderPopup::onPick));
            btn->setPosition({w - 65.f, y});
            btn->setUserObject("path", CCString::create(p.string()));
            rowMenu->addChild(btn);
            scroll->m_contentLayer->addChild(rowMenu);
            y -= rowH;
        }
        scroll->m_contentLayer->setPositionY(h - total);
        m_mainLayer->addChild(scroll);
        return true;
    }
    void onPick(CCObject* s) {
        auto path = static_cast<CCString*>(static_cast<CCNode*>(s)->getUserObject("path"))->getCString();
        std::string name;
        if (Bot::importXd(fs::path(path), name)) {
            Bot::saveOwn(name);
            FLAlertLayer::create("Macro Bot", "Macro imported and loaded. Now enable Play.", "OK")->show();
        } else {
            FLAlertLayer::create("Macro Bot", "Could not read that macro.", "OK")->show();
        }
    }
public:
    static FolderPopup* create() {
        auto r = new FolderPopup();
        if (r->init()) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class BotPopup : public Popup {
protected:
    bool init() {
        if (!Popup::init(400.f, 250.f)) return false;
        this->setTitle("Macro Bot");
        auto sz = m_mainLayer->getContentSize();
        float cx = sz.width / 2, h = sz.height;
        auto mk = [&](ButtonSprite* spr, SEL_MenuHandler hnd, CCPoint p) {
            auto b = CCMenuItemSpriteExtra::create(spr, this, hnd);
            b->setPosition(p); m_buttonMenu->addChild(b);
        };
        mk(mkSpr("Record", 120, "GJ_button_01.png"), menu_selector(BotPopup::onRecord), {cx - 75, h - 80});
        mk(mkSpr("Save",   120, "GJ_button_01.png"), menu_selector(BotPopup::onSave),   {cx + 75, h - 80});
        mk(mkSpr("Load",   120, "GJ_button_01.png"), menu_selector(BotPopup::onLoad),   {cx - 75, h - 130});
        mk(mkSpr(Bot::autoOn ? "Stop Auto" : "Auto Macro", 120, "GJ_button_02.png"),
            menu_selector(BotPopup::onAuto), {cx + 75, h - 130});

        // carpeta: arriba a la izquierda
        CCNode* folderSpr = nullptr;
        if (CCSpriteFrameCache::get()->spriteFrameByName("folderIcon_001.png")) {
            auto icon = CCSprite::createWithSpriteFrameName("folderIcon_001.png");
            folderSpr = CircleButtonSprite::create(icon, CircleBaseColor::Green, CircleBaseSize::Medium);
        } else {
            folderSpr = ButtonSprite::create("Folder");
        }
        auto folderBtn = CCMenuItemSpriteExtra::create(folderSpr, this, menu_selector(BotPopup::onFolder));
        folderBtn->setPosition({35.f, h - 35.f});
        m_buttonMenu->addChild(folderBtn);

        // borrar: abajo a la derecha
        CCNode* trashSpr = nullptr;
        if (CCSpriteFrameCache::get()->spriteFrameByName("GJ_trashBtn_001.png"))
            trashSpr = CCSprite::createWithSpriteFrameName("GJ_trashBtn_001.png");
        else
            trashSpr = mkSpr("Delete", 80, "GJ_button_06.png", 30.f, .6f);
        auto trashBtn = CCMenuItemSpriteExtra::create(trashSpr, this, menu_selector(BotPopup::onDelete));
        trashBtn->setPosition({sz.width - 35.f, 35.f});
        m_buttonMenu->addChild(trashBtn);

        auto tog = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(BotPopup::onPlay), .8f);
        tog->toggle(Bot::playing);
        tog->setPosition({cx - 25, h - 185});
        m_buttonMenu->addChild(tog);
        auto l = CCLabelBMFont::create("Play", "bigFont.fnt");
        l->setScale(.6f); l->setAnchorPoint({0, .5f});
        l->setPosition({cx, h - 185});
        m_mainLayer->addChild(l);
        return true;
    }
    void onRecord(CCObject*) {
        auto pl = PlayLayer::get();
        if (!pl) return;
        Bot::autoOn = false;
        Bot::macro.clear(); Bot::idx = 0; Bot::lastFrame = -1;
        Bot::playing = false;
        Bot::recording = true;
        if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);
        this->onClose(nullptr);
        if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0))
            pause->onResume(nullptr);
        pl->resetLevel();
        Notification::create("Recording macro (practice mode)", NotificationIcon::Info)->show();
    }
    void onSave(CCObject*) { SavePopup::create()->show(); }
    void onLoad(CCObject*) { MacroListPopup::create(false)->show(); }
    void onDelete(CCObject*) { MacroListPopup::create(true)->show(); }
    void onFolder(CCObject*) { FolderPopup::create()->show(); }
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
    void onPlay(CCObject* s) {
        bool on = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        if (on && Bot::macro.empty()) {
            static_cast<CCMenuItemToggler*>(s)->toggle(false);
            FLAlertLayer::create("Macro Bot", "Record or load a macro first.", "OK")->show();
            return;
        }
        Bot::playing = on;
        if (on) { Bot::recording = false; Bot::autoOn = false; Bot::idx = 0; Bot::lastFrame = -1; }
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
