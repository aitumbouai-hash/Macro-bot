#pragma once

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
