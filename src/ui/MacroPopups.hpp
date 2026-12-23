#pragma once

class CopyInputsSelectPopup : public ListPopup {
protected:
    bool init() {
        for (auto& e : Bot::listEntries(true)) m_items.push_back({e.displayName, e.fullPath.string()});
        return initList(
            "Copy as Inputs",
            "Select a macro to export as GDR2 and xdBot inputs",
            "No coordinate macros found",
            "GJ_button_02.png"
        );
    }
    void onItem(std::string const& pathStr) override {
        if (Bot::copyMacroAsInputs(fs::path(pathStr))) {
            Notification::create("Exported inputs to the exports folder", NotificationIcon::Success)->show();
            this->onClose(nullptr);
        } else {
            auto err = Bot::importError.empty() ? "Could not copy that macro." : Bot::importError;
            FLAlertLayer::create("soggy Bot", err.c_str(), "OK")->show();
        }
    }
public:
    static CopyInputsSelectPopup* create() {
        auto r = new CopyInputsSelectPopup();
        if (r->init()) { r->autorelease(); return r; }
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

        if (auto backdrop = makeCatButtonBackdrop(236.f, 46.f)) {
            backdrop->setPosition({sz.width / 2.f, 34.f});
            m_mainLayer->addChild(backdrop, -1);
        }

        auto cancel = makeSoftButton(mkSpr("Cancel", 92, "GJ_button_06.png"), this, menu_selector(SavePopup::onCancel), 215);
        auto ok = makeSoftButton(mkSpr("Save", 92, "GJ_button_01.png"), this, menu_selector(SavePopup::onSave), 215);
        cancel->setPosition({sz.width / 2 - 62, 34});
        ok->setPosition({sz.width / 2 + 62, 34});
        m_buttonMenu->addChild(cancel);
        m_buttonMenu->addChild(ok);
        return true;
    }
    void onCancel(CCObject*) { this->onClose(nullptr); }
    void onSave(CCObject*) {
        if (Bot::macro.empty()) { FLAlertLayer::create("soggy Bot", "Nothing recorded yet.", "OK")->show(); return; }
        std::string name = std::string(m_input->getString());
        if (Bot::saveWithCoords(name)) {
            Bot::recording = false;
            Notification::create("Macro saved, recording stopped", NotificationIcon::Success)->show();
        } else {
            FLAlertLayer::create("soggy Bot", "Invalid name or save error.", "OK")->show();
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
        for (auto& e : Bot::listEntries(false)) m_items.push_back({e.displayName, e.fullPath.string()});
        return initList(del ? "Delete macro" : "Load macro",
                        del ? "Tap a macro to delete it" : "Tap a macro to load it",
                        "No saved macros",
                        del ? "GJ_button_06.png" : "GJ_button_01.png");
    }
    void onItem(std::string const& pathStr) override {
        fs::path p(pathStr);
        std::string label = p.stem().string();
        if (!m_delete) {
            std::vector<Action> loaded;
            std::string name;
            bool isXdJson = false;
            if (Bot::loadFromPath(p, loaded, name, &isXdJson)) {
                applyOrWarnNoCoords(std::move(loaded), name, false, isXdJson);
            } else {
                auto err = Bot::importError.empty() ? "Could not load the macro." : Bot::importError;
                FLAlertLayer::create("soggy Bot", err.c_str(), "OK")->show();
            }
            return;
        }
        Ref<MacroListPopup> self = this;
        geode::createQuickPopup("Delete macro", "Delete \"" + label + "\"? This cannot be undone.",
            "Cancel", "Delete", [self, p](auto*, bool btn2) {
                if (!btn2) return;
                Bot::removeEntry(p);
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
