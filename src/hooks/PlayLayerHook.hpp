#pragma once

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

    void addObject(GameObject* obj) {
        if (Bot::layoutMode && obj) {
            if (Bot::s_objectFilter.contains(obj->m_objectID)) {
                obj->m_isHide = true;
                return;
            }
            obj->m_hasNoGlow = true;
            obj->m_activeMainColorID = -1;
            obj->m_activeDetailColorID = -1;
            obj->m_detailUsesHSV = false;
            obj->m_baseUsesHSV = false;
            obj->m_isHide = false;
            obj->setOpacity(255);
        }
        PlayLayer::addObject(obj);
    }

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
        bool show = !m_fields->quitting && (Bot::recording || Bot::speedOn);
        menu->setVisible(show);
    }
    void onClock(CCObject*) {
        Bot::speedOn = !Bot::speedOn;
        Bot::applyTimeScale();
        auto msg = Bot::speedOn
            ? fmt::format("Speedhack ON ({:.2f}x)", Bot::speedValue())
            : std::string("Speedhack OFF");
        Notification::create(msg, NotificationIcon::Info, .8f)->show();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        Bot::applyTimeScale();
        GatoPathFinder::onFrame(this, Bot::frameOf(this));
        bool active = Bot::botActive() || GatoPathFinder::isRunning();

        this->ensureClock();

        if (auto oldDot = this->getChildByID("cheat-dot"_spr)) {
            oldDot->removeFromParent();
        }
        auto dot = typeinfo_cast<CCDrawNode*>(this->getChildByID("soggy-cheat-dot"_spr));
        if (!dot) {
            dot = CCDrawNode::create();
            dot->setID("soggy-cheat-dot"_spr);
            this->addChild(dot, 1000);
        }
        dot->clear();
        bool showDot = active && Bot::setB("cheat-indicator");
        dot->setVisible(showDot);
        if (showDot) {
            auto win = CCDirector::get()->getWinSize();
            dot->drawDot({10.f, win.height - 10.f}, 4.5f, {1.f, 0.f, 0.f, 1.f});
        }

        auto wm = this->getChildByID("gato-watermark"_spr);
        if (!wm) {
            auto win = CCDirector::get()->getWinSize();
            auto l = CCLabelBMFont::create("soggyBot", "bigFont.fnt");
            l->setScale(1.f);
            l->setOpacity(60);
            l->setPosition({win.width / 2, win.height / 2});
            l->setID("gato-watermark"_spr);
            this->addChild(l, 1000);
            wm = l;
        }
        wm->setVisible(active && Bot::setB("watermark"));
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (object == m_anticheatSpike) {
            PlayLayer::destroyPlayer(player, object);
            return;
        }
        if (GatoPathFinder::isRunning() && (player == m_player1 || player == m_player2)) {
            GatoPathFinder::onDeath(Bot::frameOf(this));
            return;
        }
        if (Bot::noclip) {
            bool isP1 = player == m_player1;
            bool isP2 = player == m_player2;
            if (isP1 || isP2) {
                if (!Bot::noclipDeadLastFrame) {
                    Bot::noclipDeaths++;
                }
                Bot::noclipDeadLastFrame = true;
                return;
            }
        }
        PlayLayer::destroyPlayer(player, object);
    }
    void levelComplete() {
        GatoPathFinder::onLevelComplete(Bot::frameOf(this));
        bool used = Bot::botActive();
        if (Bot::recording) {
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
        Bot::extraDelta = 0.0;
        Bot::resetNoclipStats();
        PlayLayer::resetLevel();
    }
    void onQuit() {
        m_fields->quitting = true;
        if (m_uiLayer) {
            if (auto m = m_uiLayer->getChildByID("bot-clock-menu"_spr)) m->setVisible(false);
        }
        if (Bot::forcedTest) { m_isTestMode = false; Bot::forcedTest = false; }
        if (Bot::recording && !Bot::macro.empty()) {
            Notification::create("Recording stopped. Your inputs are kept: open soggy Bot in any level to Save or Play.",
                                 NotificationIcon::Info)->show();
        }
        GatoPathFinder::stop();
        Bot::recording = false;
        Bot::lastFrame = -1;
        Bot::fixStarted = false;
        Bot::extraDelta = 0.0;
        Bot::resetNoclipStats();
        Bot::speedOn = false;
        Bot::resetTimeScale();
        PlayLayer::onQuit();
    }
};
