#pragma once

class BotPopup : public BotBase {
protected:
    struct RowItem { CCNode* node; SEL_MenuHandler cb; };

    static constexpr int PAGE_COUNT = 3;
    std::vector<CCNode*> m_pg[PAGE_COUNT];
    int m_curPage = 0;
    CCLabelBMFont* m_speedLbl = nullptr;
    CCLabelBMFont* m_tpsLbl = nullptr;
    CCDrawNode* m_dots = nullptr;

    template <typename T>
    T* reg(int pg, T* n) {
        if (n && pg >= 0 && pg < PAGE_COUNT) m_pg[pg].push_back(n);
        return n;
    }
    CCMenuItemToggler* addTog(SEL_MenuHandler h, bool on, CCPoint p, float sc = .6f, int pg = -1) {
        auto t = CCMenuItemToggler::createWithStandardSprites(this, h, sc);
        t->toggle(on);
        setNodeAlpha(t, 225);
        t->setPosition(p);
        m_buttonMenu->addChild(t);
        return reg(pg, t);
    }
    CCLabelBMFont* addLabel(char const* text, char const* font, CCPoint p, float scale, bool left = false, int pg = -1) {
        auto l = CCLabelBMFont::create(text, font);
        l->setScale(scale);
        if (left) l->setAnchorPoint({0.f, .5f});
        l->setPosition(p);
        if (m_theme.kind == ThemeKind::Geode && std::string(font) == "goldFont.fnt") {
            l->setColor({148, 206, 255});
        }
        m_mainLayer->addChild(l);
        return reg(pg, l);
    }
    CCMenuItemSpriteExtra* addBtn(CCNode* spr, SEL_MenuHandler h, CCPoint p, int pg = -1, GLubyte alpha = 215) {
        auto b = makeSoftButton(spr, this, h, alpha);
        b->setPosition(p);
        m_buttonMenu->addChild(b);
        return reg(pg, b);
    }
    CCNode* addPanel(float w, float h, CCPoint p, int pg = -1, GLubyte opacity = 78) {
        auto pn = makePanel(w, h, opacity);
        if (!pn) return nullptr;
        pn->setPosition(p);
        m_mainLayer->addChild(pn);
        return reg(pg, pn);
    }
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
            auto b = makeSoftButton(it.node, this, it.cb, 220);
            b->setPosition({x + w / 2.f, y});
            m_buttonMenu->addChild(b);
            reg(pg, b);
            x += w + gap;
        }
    }
    CCNode* arrowSpr(bool flip, float sc = .48f) {
        if (hasSpriteFrame("GJ_arrow_01_001.png")) {
            auto s = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
            s->setFlipX(flip);
            s->setScale(sc);
            return s;
        }
        return mkSpr(flip ? ">" : "<", 24, "GJ_button_04.png", 18.f, .5f, 215);
    }
    void drawDots() {
        m_dots->clear();
        ccColor4F activeCol = (m_theme.kind == ThemeKind::Geode)
            ? ccc4f(0.28f, 0.58f, 0.84f, 1.f)
            : ccc4f(1.f, .86f, .25f, 1.f);
        for (int i = 0; i < PAGE_COUNT; i++) {
            m_dots->drawDot({(i - 1.f) * 14.f, 0.f}, 2.6f,
                i == m_curPage ? activeCol : ccc4f(.55f, .58f, .65f, .85f));
        }
    }
    void showPage() {
        for (int i = 0; i < PAGE_COUNT; i++)
            for (auto n : m_pg[i]) n->setVisible(i == m_curPage);
        drawDots();
    }

    bool init() override {
        const float W = 456.f, H = 284.f;
        if (!initBase(W, H, "soggy Bot")) return false;

        const float LCX = 116.f;
        const float LCW = 204.f;
        const float RCX = 335.f;

        addPanel(LCW, 100.f, {LCX, 198.f}, -1, 78);
        std::string act = "ACTIONS: " + std::to_string(Bot::macro.size());
        auto actLbl = addLabel(act.c_str(), "bigFont.fnt", {26.f, 234.f}, .26f, true);
        fitLabel(actLbl, 64.f, .26f);
        addLabel("MACRO", "goldFont.fnt", {LCX, 234.f}, .54f);

        CCNode* infoSpr = trySpriteFrame("GJ_infoIcon_001.png", .56f);
        if (!infoSpr) infoSpr = mkSpr("?", 22, "GJ_button_04.png", 18.f, .5f, 215);
        addBtn(infoSpr, menu_selector(BotPopup::onInfo), {206.f, 234.f}, -1, 230);

        addTog(menu_selector(BotPopup::onRecordTog), Bot::recording, {LCX - 42.f, 208.f}, .8f);
        addTog(menu_selector(BotPopup::onPlay), Bot::playing, {LCX + 42.f, 208.f}, .8f);
        addLabel("RECORD", "bigFont.fnt", {LCX - 42.f, 187.f}, .27f);
        addLabel("PLAY", "bigFont.fnt", {LCX + 42.f, 187.f}, .27f);

        addRow({
            {mkSpr("Save", 66, "GJ_button_01.png", 20.f, .46f, 220), menu_selector(BotPopup::onSave)},
            {mkSpr("Load", 66, "GJ_button_01.png", 20.f, .46f, 220), menu_selector(BotPopup::onLoad)},
        }, LCX, 164.f, 10.f, LCW - 20.f);

        addPanel(LCW, 96.f, {LCX, 92.f}, -1, 78);
        addLabel("TOOLS", "goldFont.fnt", {LCX, 127.f}, .48f);

        addRow({
            {mkSpr("Auto Macro", 168, "GJ_button_02.png", 20.f, .42f, 225), menu_selector(BotPopup::onAuto)},
        }, LCX, 101.f, 0.f, LCW - 16.f);

        CCNode* folder = makeFolderIcon();
        fitTo(folder, 26.f);
        addBtn(folder, menu_selector(BotPopup::onImport), {LCX - 78.f, 66.f}, -1, 255);

        addRow({
            {mkSpr("Coords", 60, "GJ_button_01.png", 20.f, .42f, 225), menu_selector(BotPopup::onSave)},
            {mkSpr("Inputs", 60, "GJ_button_02.png", 20.f, .42f, 225), menu_selector(BotPopup::onCopyInputs)},
        }, LCX + 18.f, 66.f, 8.f, LCW - 56.f);

        addPanel(214.f, 204.f, {RCX, 146.f}, -1, 78);
        m_dots = CCDrawNode::create();
        m_dots->setPosition({RCX, 213.f});
        m_mainLayer->addChild(m_dots);
        addBtn(arrowSpr(false, .46f), menu_selector(BotPopup::onPagePrev), {250.f, 228.f}, -1, 225);
        addBtn(arrowSpr(true,  .46f), menu_selector(BotPopup::onPageFlip), {420.f, 228.f}, -1, 225);

        addLabel("HACKS", "goldFont.fnt", {RCX, 228.f}, .56f, false, 0);

        addPanel(190.f, 25.f, {RCX, 192.f}, 0, 62);
        addLabel("Speedhack", "bigFont.fnt", {248.f, 192.f}, .29f, true, 0);
        m_speedLbl = addLabel(fmt::format("{:.2f}", Bot::speedValue()).c_str(), "bigFont.fnt", {366.f, 192.f}, .29f, false, 0);
        addBtn(arrowSpr(false, .30f), menu_selector(BotPopup::onSpeedMinus), {342.f, 192.f}, 0, 225);
        addBtn(arrowSpr(true,  .30f), menu_selector(BotPopup::onSpeedPlus),  {390.f, 192.f}, 0, 225);
        addTog(menu_selector(BotPopup::onSpeedTog), Bot::speedOn, {414.f, 192.f}, .50f, 0);

        addPanel(190.f, 25.f, {RCX, 163.f}, 0, 62);
        addLabel("Noclip", "bigFont.fnt", {248.f, 163.f}, .29f, true, 0);
        addTog(menu_selector(BotPopup::onNoclip), Bot::noclip, {414.f, 163.f}, .50f, 0);

        addPanel(190.f, 25.f, {RCX, 134.f}, 0, 62);
        addLabel("Input Fixes", "bigFont.fnt", {248.f, 134.f}, .29f, true, 0);
        auto fixT = addTog(menu_selector(BotPopup::onSetting), Bot::setBDef("input-fixes", true), {414.f, 134.f}, .50f, 0);
        fixT->setUserObject("key", CCString::create("input-fixes"));

        auto tip = addLabel("Clock button (top right) toggles speed in a level", "bigFont.fnt", {RCX, 92.f}, .24f, false, 0);
        fitLabel(tip, 188.f, .24f);
        tip->setOpacity(185);

        addLabel("SETTINGS", "goldFont.fnt", {RCX, 228.f}, .56f, false, 1);
        struct Row { char const* text; char const* key; bool def; };
        Row rows[] = {
            {"Auto Restart", "auto-restart-play", true},
            {"Auto Safe Mode", "auto-safe-mode", false},
            {"Cheat Indicator", "cheat-indicator", false},
            {"Watermark", "watermark", false},
            {"Click Sounds", "click-sounds", false},
        };
        float y = 198.f;
        for (auto& r : rows) {
            addPanel(190.f, 22.f, {RCX, y}, 1, 62);
            auto lbl = addLabel(r.text, "bigFont.fnt", {248.f, y}, .27f, true, 1);
            fitLabel(lbl, 140.f, .27f);
            auto t = addTog(menu_selector(BotPopup::onSetting), Bot::setBDef(r.key, r.def), {414.f, y}, .48f, 1);
            t->setUserObject("key", CCString::create(r.key));
            y -= 24.f;
        }

        addLabel("EXTRAS", "goldFont.fnt", {RCX, 228.f}, .56f, false, 2);

        addPanel(190.f, 25.f, {RCX, 192.f}, 2, 62);
        addLabel("Layout Mode", "bigFont.fnt", {248.f, 192.f}, .29f, true, 2);
        addTog(menu_selector(BotPopup::onLayoutMode), Bot::layoutMode, {414.f, 192.f}, .50f, 2);

        addPanel(190.f, 25.f, {RCX, 163.f}, 2, 62);
        addLabel("TPS Bypass", "bigFont.fnt", {248.f, 163.f}, .29f, true, 2);
        m_tpsLbl = addLabel(std::to_string(Bot::tpsValue).c_str(), "bigFont.fnt", {366.f, 163.f}, .29f, false, 2);
        addBtn(arrowSpr(false, .30f), menu_selector(BotPopup::onTpsMinus), {342.f, 163.f}, 2, 225);
        addBtn(arrowSpr(true,  .30f), menu_selector(BotPopup::onTpsPlus),  {390.f, 163.f}, 2, 225);
        addTog(menu_selector(BotPopup::onTpsTog), Bot::tpsOn, {414.f, 163.f}, .50f, 2);

        addPanel(190.f, 25.f, {RCX, 134.f}, 2, 62);
        addLabel("PathFinder", "bigFont.fnt", {248.f, 134.f}, .29f, true, 2);
        addTog(menu_selector(BotPopup::onPathFinder), GatoPathFinder::isRunning(), {414.f, 134.f}, .50f, 2);

        std::string mode = GatoPathFinder::isRunning() ? "PathFinder" : Bot::recording ? "Recording" : Bot::playing ? "Playing" : "Idle";
        std::string nm = !Bot::macroName.empty() ? Bot::macroName : (Bot::macro.empty() ? "none" : "unsaved");
        std::string st = nm + " | " + mode;
        auto stLbl = addLabel(st.c_str(), "bigFont.fnt", {W / 2, 22.f}, .27f);
        fitLabel(stLbl, 176.f, .27f);

        CCNode* gear = makeGearIcon();
        fitTo(gear, 30.f);
        addBtn(gear, menu_selector(BotPopup::onMoreSettings), {34.f, 22.f}, -1, 255);

        CCNode* trash = makeTrashIcon();
        fitTo(trash, 30.f);
        addBtn(trash, menu_selector(BotPopup::onDelete), {W - 34.f, 22.f}, -1, 255);

        showPage();
        return true;
    }

    void onInfo(CCObject*) {
        FLAlertLayer::create("soggy Bot",
            "<cg>Record</c>: records your inputs with coords.\n"
            "<cg>Play</c>: replays the loaded macro.\n"
            "<cg>Save</c>: saves macro with coordinates.\n"
            "<cg>Inputs</c>: exports a macro as GDR2 and xdBot inputs.\n"
            "<cg>Auto Macro</c>: temporarily disabled.\n"
            "<cg>PathFinder</c>: backtracks deaths to solve the level.",
            "OK")->show();
    }
    void onPageFlip(CCObject*) { m_curPage = (m_curPage + 1) % PAGE_COUNT; showPage(); }
    void onPagePrev(CCObject*) { m_curPage = (m_curPage + PAGE_COUNT - 1) % PAGE_COUNT; showPage(); }
    void onNoclip(CCObject* s) { Bot::noclip = !static_cast<CCMenuItemToggler*>(s)->isToggled(); }
    void onLayoutMode(CCObject* s) {
        Bot::layoutMode = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        Notification::create(
            Bot::layoutMode ? "Layout Mode ON (re-enter level for full effect)" : "Layout Mode OFF",
            NotificationIcon::Info, 1.f
        )->show();
    }
    void onPathFinder(CCObject* s) {
        bool on = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        if (!on) {
            GatoPathFinder::stop("PathFinder stopped.");
            return;
        }
        auto pl = PlayLayer::get();
        if (!pl) return;
        this->onClose(nullptr);
        GatoPathFinder::start(pl);
    }
    void onSpeedTog(CCObject* s) {
        Bot::speedOn = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        Bot::applyTimeScale();
    }
    void changeSpeed(double delta) {
        double v = std::clamp(std::round((Bot::speedValue() + delta) * 100.0) / 100.0, 0.05, 2.0);
        Mod::get()->setSettingValue<double>("speed-value", v);
        m_speedLbl->setString(fmt::format("{:.2f}", v).c_str());
        if (Bot::speedOn) Bot::applyTimeScale();
    }
    void onSpeedMinus(CCObject*) { changeSpeed(-0.05); }
    void onSpeedPlus(CCObject*) { changeSpeed(0.05); }

    void onTpsTog(CCObject* s) { Bot::tpsOn = !static_cast<CCMenuItemToggler*>(s)->isToggled(); }
    void changeTps(int delta) {
        Bot::tpsValue = std::clamp(Bot::tpsValue + delta, 30, 960);
        m_tpsLbl->setString(std::to_string(Bot::tpsValue).c_str());
    }
    void onTpsMinus(CCObject*) { changeTps(-30); }
    void onTpsPlus(CCObject*) { changeTps(30); }

    void onRecordTog(CCObject* s) {
        bool on = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        if (!on) {
            Bot::recording = false;
            Notification::create("Recording stopped", NotificationIcon::Info)->show();
            return;
        }
        auto pl = PlayLayer::get();
        if (!pl) return;
        GatoPathFinder::stop();
        Bot::macro.clear(); Bot::macroName.clear(); Bot::inputOnlyMacro = false;
        Bot::idx = 0; Bot::lastFrame = -1; Bot::fixStarted = false;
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
            FLAlertLayer::create("soggy Bot", "Record or load a macro first.", "OK")->show();
            return;
        }
        Bot::playing = on;
        Bot::fixStarted = false;
        if (on) {
            GatoPathFinder::stop();
            Bot::recording = false;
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
        auto t = dynamic_cast<CCMenuItemToggler*>(s);
        if (!t) return;
        auto keyObj = dynamic_cast<CCString*>(t->getUserObject("key"));
        if (!keyObj) return;
        char const* key = keyObj->getCString();
        if (Mod::get()->hasSetting(key)) {
            Mod::get()->setSettingValue<bool>(key, !t->isToggled());
        }
    }
    void onSave(CCObject*) { SavePopup::create()->show(); }
    void onLoad(CCObject*) { MacroListPopup::create(false)->show(); }
    void onDelete(CCObject*) { MacroListPopup::create(true)->show(); }
    void onImport(CCObject*) { pickMacroFile(); }
    void onCopyInputs(CCObject*) { CopyInputsSelectPopup::create()->show(); }
    void onMoreSettings(CCObject*) { geode::openSettingsPopup(Mod::get()); }
    void onAuto(CCObject*) {
        auto alert = FLAlertLayer::create(
            "AUTO MACRO",
            "AUTO MACRO TEMPORARILY DISABLED BECAUSE IT CAUSED CRASHES AND DID NOT WORK CORRECTLY.",
            "OK"
        );
        if (alert && alert->m_mainLayer) {
            for (auto child : CCArrayExt<CCNode*>(alert->m_mainLayer->getChildren())) {
                if (auto lbl = typeinfo_cast<CCLabelBMFont*>(child)) {
                    std::string txt = lbl->getString();
                    if (txt.find("AUTO MACRO TEMPORARILY DISABLED") != std::string::npos) {
                        fitLabel(lbl, 310.f, 0.72f);
                    }
                }
            }
        }
        alert->show();
    }
public:
    static BotPopup* create() {
        auto r = new BotPopup();
        if (r->init()) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};
