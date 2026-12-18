#include "gato_xd_menu.hpp"
#include <algorithm>

using namespace geode::prelude;

namespace gato::ui {

namespace {
    constexpr float kRowY[6] = { 76.f, 47.f, 18.f, -11.f, -40.f, -69.f };
    constexpr float kRowDividerY[7] = { 97.f, 68.f, 39.f, 10.f, -19.f, -48.f, -77.f };
}

GatoXdMenuLayer* GatoXdMenuLayer::create() {
    auto ret = new GatoXdMenuLayer();
    if (ret && ret->init()) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

GatoXdMenuLayer* GatoXdMenuLayer::open(bool instant) {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene) return nullptr;

    auto layer = create();
    if (!layer) return nullptr;

    layer->setZOrder(999);
    scene->addChild(layer);

    if (!instant && layer->m_bgSprite) {
        layer->m_bgSprite->setScale(0.85f);
        layer->m_bgSprite->runAction(
            CCEaseBackOut::create(CCScaleTo::create(0.2f, 1.f))
        );
    }
    return layer;
}

void GatoXdMenuLayer::applyTranslucentStyle() {
    if (m_bgSprite) {
        m_bgSprite->setOpacity(175);
    }
}

void GatoXdMenuLayer::buildPanelFrames() {
    auto makeCard = [&](cocos2d::CCPoint pos, cocos2d::CCPoint anchor, cocos2d::CCSize size, float scale) {
        auto card = cocos2d::extension::CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
        card->setScale(scale);
        card->setColor({0, 0, 0});
        card->setOpacity(65);
        card->setAnchorPoint(anchor);
        card->setPosition(pos);
        card->setContentSize(size);
        m_rootMenu->addChild(card);
        return card;
    };

    makeCard(ccp(-212.f, 121.f), {0.f, 1.f}, {275.f, 151.f}, 0.7f);
    makeCard(ccp(-212.f, 0.f),   {0.f, 1.f}, {275.f, 169.f}, 0.7f);
    makeCard(ccp(103.f, 2.f),    {0.5f, 0.5f}, {313.f, 339.f}, 0.7f);
}

void GatoXdMenuLayer::buildMacroSection() {
    auto title = CCLabelBMFont::create("Macro", "goldFont.fnt");
    title->setPosition(ccp(-116.5f, 112.f));
    title->setScale(0.575f);
    m_rootMenu->addChild(title);

    m_actionsLabel = CCLabelBMFont::create("Actions: 0", "chatFont.fnt");
    m_actionsLabel->limitLabelWidth(57.f, 0.6f, 0.01f);
    m_actionsLabel->setAnchorPoint({0.f, 0.5f});
    m_actionsLabel->setOpacity(110);
    m_actionsLabel->setPosition(ccp(-201.f, 110.f));
    m_rootMenu->addChild(m_actionsLabel);

    auto sprOn = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
    auto sprOff = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
    m_recordToggle = CCMenuItemToggler::create(sprOff, sprOn, this, menu_selector(GatoXdMenuLayer::onToggleRecord));
    m_recordToggle->setPosition(ccp(-161.5f, 78.f));
    m_recordToggle->setScale(0.775f);
    m_rootMenu->addChild(m_recordToggle);

    auto sprOn2 = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
    auto sprOff2 = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
    m_playToggle = CCMenuItemToggler::create(sprOff2, sprOn2, this, menu_selector(GatoXdMenuLayer::onTogglePlay));
    m_playToggle->setPosition(ccp(-74.5f, 78.f));
    m_playToggle->setScale(0.775f);
    m_rootMenu->addChild(m_playToggle);

    auto recLbl = CCLabelBMFont::create("Record", "bigFont.fnt");
    recLbl->setPosition(ccp(-161.5f, 60.f));
    recLbl->setScale(0.325f);
    m_rootMenu->addChild(recLbl);

    auto playLbl = CCLabelBMFont::create("Play", "bigFont.fnt");
    playLbl->setPosition(ccp(-74.f, 60.f));
    playLbl->setScale(0.325f);
    m_rootMenu->addChild(playLbl);

    auto addActionBtn = [&](const char* text, float x, SEL_MenuHandler cb) {
        auto spr = ButtonSprite::create(text);
        spr->setScale(0.54f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
        btn->setPosition(ccp(x, 34.f));
        m_rootMenu->addChild(btn);
    };

    addActionBtn("Save", -176.f, menu_selector(GatoXdMenuLayer::onOpenSave));
    addActionBtn("Load", -115.f, menu_selector(GatoXdMenuLayer::onOpenLoad));
    addActionBtn("Edit", -56.f,  menu_selector(GatoXdMenuLayer::onOpenEdit));

    auto infoSpr = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
    infoSpr->setScale(0.65f);
    auto infoBtn = CCMenuItemSpriteExtra::create(infoSpr, this, menu_selector(GatoXdMenuLayer::onShowMacroInfo));
    infoBtn->setPosition(ccp(-36.f, 107.f));
    m_rootMenu->addChild(infoBtn);
}

void GatoXdMenuLayer::buildRenderSection() {
    auto title = CCLabelBMFont::create("Render", "goldFont.fnt");
    title->setPosition(ccp(-116.5f, -9.f));
    title->setScale(0.6f);
    m_rootMenu->addChild(title);

    auto makeBox = [&](float x, float y, float w, float h) {
        auto bg = cocos2d::extension::CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
        bg->setScale(0.375f);
        bg->setColor({0, 0, 0});
        bg->setOpacity(65);
        bg->setAnchorPoint({0.f, 1.f});
        bg->setPosition(ccp(x, y));
        bg->setContentSize({w, h});
        bg->setZOrder(29);
        m_rootMenu->addChild(bg);
    };

    makeBox(-188.f, -21.f, 162.f, 55.f);
    makeBox(-103.5f, -21.f, 162.f, 55.f);
    makeBox(-201.5f, -49.f, 82.f, 55.f);
    makeBox(-148.5f, -49.f, 82.f, 55.f);
    makeBox(-92.f, -49.f, 167.f, 55.f);

    auto makeInput = [&](const char* ph, float x, float y, float w, const char* key, const char* defVal, TextInput*& out) {
        out = TextInput::create(w, ph, "chatFont.fnt");
        out->setPosition(ccp(x, y));
        out->setScale(0.75f);
        out->setString(Mod::get()->getSavedValue<std::string>(key, defVal));
        out->setCallback([key](const std::string& val) {
            Mod::get()->setSavedValue(key, val);
        });
        m_rootMenu->addChild(out);
    };

    makeInput("Width",  -157.f, -31.f, 76.f, "render_width2",  "1920",    m_widthInput);
    makeInput("Height", -72.5f, -31.f, 76.f, "render_height",  "1080",    m_heightInput);
    makeInput("br",     -185.5f, -59.f, 44.f, "render_bitrate", "30M",     m_bitrateInput);
    makeInput("FPS",    -133.f, -59.f, 44.f, "render_fps",     "60",      m_fpsInput);
    makeInput("Codec",  -70.5f, -62.f, 96.f, "render_codec",   "libx264", m_codecInput);

    auto xLbl = CCLabelBMFont::create("X", "chatFont.fnt");
    xLbl->setPosition(ccp(-114.5f, -31.f));
    xLbl->setScale(0.7f);
    m_rootMenu->addChild(xLbl);

    auto folderBtnSpr = CCSprite::createWithSpriteFrameName("GJ_plainBtn_001.png");
    folderBtnSpr->setScale(0.67f);
    auto folderIcon = CCSprite::createWithSpriteFrameName("folderIcon_001.png");
    folderIcon->setPosition(folderBtnSpr->getContentSize() / 2.f);
    folderIcon->setScale(0.7f);
    folderBtnSpr->addChild(folderIcon);
    auto presetsBtn = CCMenuItemSpriteExtra::create(folderBtnSpr, this, menu_selector(GatoXdMenuLayer::onOpenRenderPresets));
    presetsBtn->setPosition(ccp(-177.5f, -97.f));
    m_rootMenu->addChild(presetsBtn);

    auto optSpr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
    optSpr->setScale(0.65f);
    auto optBtn = CCMenuItemSpriteExtra::create(optSpr, this, menu_selector(GatoXdMenuLayer::onOpenRenderSettings));
    optBtn->setPosition(ccp(-129.5f, -97.f));
    m_rootMenu->addChild(optBtn);

    auto startSpr = ButtonSprite::create("Start");
    startSpr->setScale(0.74f);
    auto stopSpr = ButtonSprite::create("Stop");
    stopSpr->setScale(0.74f);
    m_renderToggle = CCMenuItemToggler::create(startSpr, stopSpr, this, menu_selector(GatoXdMenuLayer::onToggleRender));
    m_renderToggle->setPosition(ccp(-65.5f, -100.f));
    m_rootMenu->addChild(m_renderToggle);

#ifdef GEODE_IS_WINDOWS
    auto qLbl = CCLabelBMFont::create("?", "chatFont.fnt");
    qLbl->setScale(0.65f);
    qLbl->setOpacity(160);
    auto qBtn = CCMenuItemSpriteExtra::create(qLbl, this, menu_selector(GatoXdMenuLayer::onShowCodecHelp));
    qBtn->setPosition(ccp(-26.f, -49.f));
    m_rootMenu->addChild(qBtn);
#endif
}

void GatoXdMenuLayer::buildSettingsPager() {
    auto title = CCLabelBMFont::create("Settings", "goldFont.fnt");
    title->setPosition(ccp(103.f, 111.f));
    title->setScale(0.7f);
    m_rootMenu->addChild(title);

    for (float y : kRowDividerY) {
        auto line = CCLabelBMFont::create("_______________________", "chatFont.fnt");
        line->setPosition(ccp(103.f, y));
        line->setColor({0, 0, 0});
        line->setOpacity(75);
        m_rootMenu->addChild(line);
    }

    auto leftSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
    leftSpr->setScale(0.58f);
    auto leftBtn = CCMenuItemSpriteExtra::create(leftSpr, this, menu_selector(GatoXdMenuLayer::onPageTurn));
    leftBtn->setID("page-left");
    leftBtn->setPosition(ccp(-5.f, 0.f));
    m_rootMenu->addChild(leftBtn);

    auto rightSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
    rightSpr->setScale(0.58f);
    rightSpr->setScaleX(-0.58f);
    auto rightBtn = CCMenuItemSpriteExtra::create(rightSpr, this, menu_selector(GatoXdMenuLayer::onPageTurn));
    rightBtn->setID("page-right");
    rightBtn->setPosition(ccp(209.f, 4.3f));
    rightBtn->setContentSize({26.f, 32.4f});
    m_rootMenu->addChild(rightBtn);

    const auto& pages = getXdSettingsPages();
    float spacing = 10.f;
    float center = 103.f - ((pages.size() - 1) * spacing) / 2.f;

    for (size_t i = 0; i < pages.size(); ++i) {
        auto dot = CCSprite::create("smallDot.png");
        dot->setPosition({center + i * spacing, 96.5f});
        m_rootMenu->addChild(dot);
        m_pageDots.push_back(dot);
    }

#ifdef GEODE_IS_WINDOWS
    auto kbSpr = ButtonSprite::create("Keybinds");
#else
    auto kbSpr = ButtonSprite::create("Buttons");
#endif
    kbSpr->setScale(0.54f);
    auto kbBtn = CCMenuItemSpriteExtra::create(kbSpr, this, menu_selector(GatoXdMenuLayer::onOpenKeybindsOrButtons));
    kbBtn->setPosition(ccp(40.f, -100.f));
    m_rootMenu->addChild(kbBtn);

    auto moreSpr = ButtonSprite::create("More Settings");
    moreSpr->setScale(0.54f);
    auto moreBtn = CCMenuItemSpriteExtra::create(moreSpr, this, menu_selector(GatoXdMenuLayer::onOpenMoreSettings));
    moreBtn->setPosition(ccp(148.f, -100.f));
    m_rootMenu->addChild(moreBtn);
}

void GatoXdMenuLayer::loadSettingRow(const XdSettingEntry& entry, float yPos) {
    auto lbl = CCLabelBMFont::create(entry.label.c_str(), "bigFont.fnt");
    lbl->setPosition(ccp(19.f, yPos));
    lbl->setAnchorPoint({0.f, 0.5f});
    lbl->setOpacity(205);
    lbl->setScale(entry.labelScale);
    m_rootMenu->addChild(lbl);
    m_pageNodes.push_back(lbl);

    auto sprOn = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
    auto sprOff = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
    auto toggle = CCMenuItemToggler::create(sprOff, sprOn, this, menu_selector(GatoXdMenuLayer::onToggleSetting));
    toggle->setPosition(ccp(175.f, yPos));
    toggle->setScale(0.555f);
    toggle->setID(entry.settingId);
    toggle->toggle(Mod::get()->getSavedValue<bool>(entry.settingId, false));
    m_rootMenu->addChild(toggle);
    m_pageNodes.push_back(toggle);

    if (entry.input == XdInputType::Settings) {
        auto spr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
        spr->setScale(0.41f);
        spr->setOpacity(215);
        auto cb = entry.callback ? entry.callback : menu_selector(GatoXdMenuLayer::onOpenMoreSettings);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
        btn->setPosition(ccp(138.f, yPos));
        m_rootMenu->addChild(btn);
        m_pageNodes.push_back(btn);
    } else if (entry.input == XdInputType::Autosave) {
        auto spr = CCSprite::createWithSpriteFrameName("GJ_plainBtn_001.png");
        spr->setScale(0.469f);
        auto icon = CCSprite::createWithSpriteFrameName("folderIcon_001.png");
        icon->setPosition(spr->getContentSize() / 2.f);
        icon->setScale(0.7f);
        spr->addChild(icon);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(GatoXdMenuLayer::onOpenAutosaves));
        btn->setPosition(ccp(147.f, yPos));
        m_rootMenu->addChild(btn);
        m_pageNodes.push_back(btn);
    } else if (entry.input != XdInputType::None) {
        const char* key = "macro_tps";
        const char* ph = "tps";
        const char* defVal = "240";
        if (entry.input == XdInputType::Speedhack) { key = "macro_speedhack"; ph = "SH"; defVal = "1.0"; }
        else if (entry.input == XdInputType::AudioSpeedhack) { key = "macro_audio_speedhack"; ph = "SH"; defVal = "1.0"; }
        else if (entry.input == XdInputType::Seed) { key = "macro_seed"; ph = "Seed"; defVal = "0"; }
        else if (entry.input == XdInputType::Respawn) { key = "respawn_time"; ph = "sec"; defVal = "0.5"; }

        m_inlineBg = cocos2d::extension::CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
        m_inlineBg->setPosition(ccp(116.f, yPos + 10.f));
        m_inlineBg->setScale(0.355f);
        m_inlineBg->setColor({0, 0, 0});
        m_inlineBg->setOpacity(65);
        m_inlineBg->setAnchorPoint({0.f, 1.f});
        m_inlineBg->setContentSize({100.f, 55.f});
        m_inlineBg->setZOrder(29);
        m_rootMenu->addChild(m_inlineBg);
        m_pageNodes.push_back(m_inlineBg);

        m_inlineInput = TextInput::create(56.f, ph, "chatFont.fnt");
        m_inlineInput->setPosition(ccp(133.5f, yPos));
        m_inlineInput->setScale(0.7f);
        m_inlineInput->setString(Mod::get()->getSavedValue<std::string>(key, defVal));
        m_inlineInput->setCallback([key](const std::string& val) {
            Mod::get()->setSavedValue(key, val);
        });
        m_rootMenu->addChild(m_inlineInput);
        m_pageNodes.push_back(m_inlineInput);
    }
}

void GatoXdMenuLayer::loadPage(int page) {
    const auto& pages = getXdSettingsPages();
    if (pages.empty()) return;

    int total = static_cast<int>(pages.size());
    m_currentPage = ((page % total) + total) % total;

    for (auto node : m_pageNodes) {
        if (node) node->removeFromParentAndCleanup(true);
    }
    m_pageNodes.clear();
    m_inlineInput = nullptr;
    m_inlineBg = nullptr;

    const auto& rows = pages[m_currentPage];
    size_t count = std::min<size_t>(rows.size(), 6);
    for (size_t i = 0; i < count; ++i) {
        loadSettingRow(rows[i], kRowY[i]);
    }
    updateDots();
}

void GatoXdMenuLayer::updateDots() {
    for (size_t i = 0; i < m_pageDots.size(); ++i) {
        bool active = static_cast<int>(i) == m_currentPage;
        m_pageDots[i]->setScale(active ? 0.4f : 0.3f);
        m_pageDots[i]->setOpacity(active ? 255 : 70);
    }
}

bool GatoXdMenuLayer::init() {
    if (!CCLayer::init()) return false;

    auto winSize = CCDirector::sharedDirector()->getWinSize();
    setContentSize(winSize);
    setTouchEnabled(true);
    setKeypadEnabled(true);

    m_backdrop = CCLayerColor::create({0, 0, 0, 140});
    if (m_backdrop) {
        addChild(m_backdrop);
    }

    m_bgSprite = cocos2d::extension::CCScale9Sprite::create("GJ_square01.png");
    if (m_bgSprite) {
        m_bgSprite->setContentSize({440.f, 290.f});
        m_bgSprite->setPosition(winSize / 2.f);
        addChild(m_bgSprite);
    }

    m_rootMenu = CCMenu::create();
    if (m_rootMenu) {
        m_rootMenu->setPosition(winSize / 2.f);
        addChild(m_rootMenu);

        auto closeSpr = CCSprite::createWithSpriteFrameName("GJ_closeBtn_001.png");
        if (closeSpr) {
            closeSpr->setScale(0.575f);
            auto closeBtn = CCMenuItemSpriteExtra::create(
                closeSpr,
                this,
                menu_selector(GatoXdMenuLayer::onClose)
            );
            closeBtn->setPosition({213.25f, 151.75f});
            m_rootMenu->addChild(closeBtn);
        }
    }

    applyTranslucentStyle();
    buildPanelFrames();
    buildMacroSection();
    buildRenderSection();
    buildSettingsPager();
    loadPage(Mod::get()->getSavedValue<int>("gato_xd_page", 0));

    auto ver = CCLabelBMFont::create("GatoBot // xd-ui", "chatFont.fnt");
    ver->setAnchorPoint({0.f, 0.5f});
    ver->setPosition(ccp(-217.f, -125.f));
    ver->setScale(0.4f);
    ver->setOpacity(95);
    m_rootMenu->addChild(ver);

    return true;
}

void GatoXdMenuLayer::close(cocos2d::CCObject*) {
    Mod::get()->setSavedValue("gato_xd_page", m_currentPage);
    if (m_cursorWasHidden && PlayLayer::get()) {
        PlatformToolbox::hideCursor();
    }
    removeFromParentAndCleanup(true);
}

void GatoXdMenuLayer::onClose(cocos2d::CCObject* sender) {
    close(sender);
}

void GatoXdMenuLayer::onPageTurn(cocos2d::CCObject* sender) {
    auto node = static_cast<CCNode*>(sender);
    int delta = (node && node->getID() == "page-left") ? -1 : 1;
    loadPage(m_currentPage + delta);
}

void GatoXdMenuLayer::onToggleSetting(cocos2d::CCObject* sender) {
    auto toggle = static_cast<CCMenuItemToggler*>(sender);
    bool nextVal = !toggle->isToggled();
    Mod::get()->setSavedValue(toggle->getID(), nextVal);
}

void GatoXdMenuLayer::onToggleRecord(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onTogglePlay(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onToggleRender(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onOpenSave(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onOpenLoad(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onOpenEdit(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onOpenKeybindsOrButtons(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onOpenMoreSettings(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onOpenRenderPresets(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onOpenRenderSettings(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onOpenAutosaves(cocos2d::CCObject*) {}
void GatoXdMenuLayer::onShowCodecHelp(cocos2d::CCObject*) {
    FLAlertLayer::create("Codec", "AMD: h264_amf\nNVIDIA: h264_nvenc\nINTEL: h264_qsv\nDefault: libx264", "Ok")->show();
}
void GatoXdMenuLayer::onShowMacroInfo(cocos2d::CCObject*) {
    FLAlertLayer::create("GatoBot UI", "Esqueleto UI basado en xdBot (6 paginas).", "Ok")->show();
}

} // namespace gato::ui
