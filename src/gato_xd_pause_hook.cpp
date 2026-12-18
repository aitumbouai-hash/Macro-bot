#include "gato_xd_menu.hpp"
#include <Geode/modify/PauseLayer.hpp>

using namespace geode::prelude;

class $modify(GatoXdPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto spr = CCSprite::createWithSpriteFrameName("GJ_playBtn2_001.png");
        if (!spr) return;
        spr->setScale(0.35f);

        auto btn = CCMenuItemSpriteExtra::create(
            spr, this, menu_selector(GatoXdPauseLayer::onOpenGatoXdMenu)
        );
        btn->setID("gato-xd-menu-btn"_spr);

        if (auto menu = this->getChildByID("right-button-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        }
    }

    void onOpenGatoXdMenu(CCObject*) {
        gato::ui::GatoXdMenuLayer::open(false);
    }
};
