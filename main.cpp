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

namespace Bot {
    inline std::vector<Action> macro;
    inline bool recording = false;
    inline bool playing = false;
    inline bool injecting = false;
    inline int lastFrame = -1;
    inline size_t idx = 0;

    inline fs::path dir() {
        auto d = Mod::get()->getSaveDir() / "macros";
        std::error_code ec; fs::create_directories(d, ec);
        return d;
    }
    inline std::string clean(std::string n) {
        std::string o;
        for (char c : n) if (isalnum((unsigned char)c) || c == ' ' || c == '_' || c == '-') o += c;
        return o;
    }
    inline bool save(std::string const& name) {
        auto n = clean(name);
        if (n.empty()) return false;
        std::ofstream f(dir() / (n + ".macro"));
        if (!f) return false;
        for (auto& a : macro) f << a.frame << ' ' << a.button << ' ' << a.down << ' ' << a.p1 << '\n';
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
}

// ---------- Lógica del bot ----------
class $modify(BotGJBGL, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        if (PlayLayer::get()) {
            if (Bot::playing && !Bot::injecting) return; // bloquea clics manuales mientras reproduce
            if (Bot::recording && !Bot::injecting)
                Bot::macro.push_back({m_gameState.m_currentProgress, button, down, p1});
        }
        GJBaseGameLayer::handleButton(down, button, p1);
    }

    void processCommands(float dt) {
        if (PlayLayer::get()) {
            int f = m_gameState.m_currentProgress;
            if (Bot::recording) {
                // si volvió a un frame anterior (checkpoint / reinicio), borra los frames posteriores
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
        GJBaseGameLayer::processCommands(dt);
    }
};

class $modify(BotPlayLayer, PlayLayer) {
    void levelComplete() {
        if (Bot::recording) {
            Bot::recording = false; // la macro se conserva al completar
            Notification::create("Macro grabada (nivel completado)", NotificationIcon::Success)->show();
        }
        PlayLayer::levelComplete();
    }
    void onQuit() {
        Bot::recording = false;
        Bot::lastFrame = -1;
        PlayLayer::onQuit();
    }
};

// ---------- UI ----------
class SavePopup : public geode::Popup<> {
    TextInput* m_input = nullptr;
protected:
    bool setup() override {
        this->setTitle("Guardar macro");
        auto sz = m_mainLayer->getContentSize();
        m_input = TextInput::create(180.f, "Nombre de la macro");
        m_input->setPosition({sz.width / 2, sz.height / 2 + 10});
        m_mainLayer->addChild(m_input);
        auto cancel = CCMenuItemSpriteExtra::create(ButtonSprite::create("Cancelar"), this, menu_selector(SavePopup::onCancel));
        auto ok = CCMenuItemSpriteExtra::create(ButtonSprite::create("Guardar"), this, menu_selector(SavePopup::onSave));
        cancel->setPosition({sz.width / 2 - 55, 30});
        ok->setPosition({sz.width / 2 + 55, 30});
        m_buttonMenu->addChild(cancel);
        m_buttonMenu->addChild(ok);
        return true;
    }
    void onCancel(CCObject*) { this->onClose(nullptr); }
    void onSave(CCObject*) {
        if (Bot::macro.empty()) { FLAlertLayer::create("Macro Bot", "No hay nada grabado.", "OK")->show(); return; }
        if (Bot::save(m_input->getString()))
            Notification::create("Macro guardada", NotificationIcon::Success)->show();
        else
            FLAlertLayer::create("Macro Bot", "Nombre inválido o error al guardar.", "OK")->show();
        this->onClose(nullptr);
    }
public:
    static SavePopup* create() {
        auto r = new SavePopup();
        if (r->initAnchored(260.f, 140.f)) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class LoadPopup : public geode::Popup<> {
protected:
    bool setup() override {
        this->setTitle("Cargar macro");
        auto sz = m_mainLayer->getContentSize();
        auto names = Bot::list();
        if (names.empty()) {
            auto l = CCLabelBMFont::create("No hay macros guardadas", "bigFont.fnt");
            l->setScale(.5f); l->setPosition(sz / 2);
            m_mainLayer->addChild(l);
            return true;
        }
        auto scroll = ScrollLayer::create({sz.width - 40.f, sz.height - 60.f});
        scroll->setPosition({20.f, 15.f});
        float rowH = 34.f, w = sz.width - 40.f;
        float total = std::max(rowH * names.size(), sz.height - 60.f);
        scroll->m_contentLayer->setContentSize({w, total});
        float y = total - rowH / 2;
        for (auto& n : names) {
            auto lbl = CCLabelBMFont::create(n.c_str(), "bigFont.fnt");
            lbl->limitLabelWidth(w - 90.f, .55f, .2f);
            lbl->setAnchorPoint({0, .5f});
            lbl->setPosition({6.f, y});
            scroll->m_contentLayer->addChild(lbl);
            auto menu = CCMenu::create();
            menu->setPosition({0, 0});
            auto btn = CCMenuItemSpriteExtra::create(ButtonSprite::create("Load", 50, true, "goldFont.fnt", "GJ_button_01.png", 25.f, .6f), this, menu_selector(LoadPopup::onLoad));
            btn->setPosition({w - 38.f, y});
            btn->setUserObject("name", CCString::create(n));
            menu->addChild(btn);
            scroll->m_contentLayer->addChild(menu);
            y -= rowH;
        }
        scroll->m_contentLayer->setPositionY(sz.height - 60.f - total);
        m_mainLayer->addChild(scroll);
        return true;
    }
    void onLoad(CCObject* s) {
        auto name = static_cast<CCString*>(static_cast<CCNode*>(s)->getUserObject("name"))->getCString();
        if (Bot::load(name))
            FLAlertLayer::create("Macro Bot", "Macro cargada con éxito. Ahora activa Play.", "OK")->show();
        else
            FLAlertLayer::create("Macro Bot", "No se pudo cargar la macro.", "OK")->show();
    }
public:
    static LoadPopup* create() {
        auto r = new LoadPopup();
        if (r->initAnchored(300.f, 220.f)) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class BotPopup : public geode::Popup<> {
protected:
    bool setup() override {
        this->setTitle("Macro Bot");
        auto sz = m_mainLayer->getContentSize();
        auto mk = [&](char const* t, SEL_MenuHandler h, CCPoint p) {
            auto b = CCMenuItemSpriteExtra::create(ButtonSprite::create(t, 90, true, "goldFont.fnt", "GJ_button_01.png", 30.f, .7f), this, h);
            b->setPosition(p); m_buttonMenu->addChild(b);
        };
        float cx = sz.width / 2;
        mk("Record", menu_selector(BotPopup::onRecord), {cx - 55, sz.height - 70});
        mk("Save",   menu_selector(BotPopup::onSave),   {cx + 55, sz.height - 70});
        mk("Load",   menu_selector(BotPopup::onLoad),   {cx - 55, sz.height - 115});

        auto tog = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(BotPopup::onPlay), .8f);
        tog->toggle(Bot::playing);
        tog->setPosition({cx + 25, sz.height - 115});
        m_buttonMenu->addChild(tog);
        auto l = CCLabelBMFont::create("Play", "bigFont.fnt");
        l->setScale(.6f); l->setAnchorPoint({0, .5f});
        l->setPosition({cx + 48, sz.height - 115});
        m_mainLayer->addChild(l);
        return true;
    }
    void onRecord(CCObject*) {
        auto pl = PlayLayer::get();
        if (!pl) return;
        Bot::macro.clear(); Bot::idx = 0; Bot::lastFrame = -1;
        Bot::playing = false;
        Bot::recording = true;
        if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);
        this->onClose(nullptr);
        if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0))
            pause->onResume(nullptr);
        pl->resetLevel();
        Notification::create("Grabando macro (modo práctica)", NotificationIcon::Info)->show();
    }
    void onSave(CCObject*) { SavePopup::create()->show(); }
    void onLoad(CCObject*) { LoadPopup::create()->show(); }
    void onPlay(CCObject* s) {
        // el toggler cambia su estado después del callback: !isToggled() = nuevo estado
        bool on = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        if (on && Bot::macro.empty()) {
            static_cast<CCMenuItemToggler*>(s)->toggle(false);
            FLAlertLayer::create("Macro Bot", "Primero graba o carga una macro.", "OK")->show();
            return;
        }
        Bot::playing = on;
        if (on) { Bot::recording = false; Bot::idx = 0; Bot::lastFrame = -1; }
    }
public:
    static BotPopup* create() {
        auto r = new BotPopup();
        if (r->initAnchored(260.f, 170.f)) { r->autorelease(); return r; }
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
        if (auto menu = this->getChildByID("left-button-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        } else {
            auto menu = CCMenu::create();
            menu->setPosition({30.f, 30.f});
            menu->addChild(btn);
            this->addChild(menu);
        }
    }
    void onBot(CCObject*) { BotPopup::create()->show(); }
};
