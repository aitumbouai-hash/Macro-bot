#pragma once

class BotBase : public Popup {
protected:
    ThemeSpec m_theme{};

    bool initBase(float w, float h, char const* title) {
        m_theme = Bot::theme();
        if (!Popup::init(w, h, m_theme.popupTex)) return false;

        if (m_theme.kind == ThemeKind::Geode) {
            if (m_bgSprite) m_bgSprite->setVisible(false);
            if (m_mainLayer) {
                auto winBg = makeGeodeWindowBackground(w, h);
                winBg->setID("geode-window-bg"_spr);
                m_mainLayer->addChild(winBg, -10);
            }
        } else if (m_theme.kind == ThemeKind::Cat) {
            if (m_bgSprite) m_bgSprite->setVisible(false);
            if (m_mainLayer) {
                auto catBg = makeRoundedClippedSurface(w, h, m_theme.bgStyle);
                catBg->setID("cat-menu-bg"_spr);
                m_mainLayer->addChild(catBg, -10);
            }
        } else if (m_bgSprite) {
            m_bgSprite->setVisible(true);
            m_bgSprite->setColor({255, 255, 255});
            m_bgSprite->setOpacity(225);
        }

        this->setTitle(title);
        if (m_theme.kind == ThemeKind::Geode && m_title) {
            m_title->setColor({148, 206, 255});
        }
        return true;
    }

    CCNode* makePanel(float w, float h, GLubyte opacity = 80) const {
        if (m_theme.kind == ThemeKind::Cat) return nullptr;
        if (m_theme.kind == ThemeKind::Geode) {
            // Card-style panels stay slightly lighter than the window body for hierarchy.
            return makeRoundedRect(w, h, {42, 46, 54}, std::max<GLubyte>(opacity, 175));
        }
        return makeRoundedRect(w, h, {10, 12, 18}, opacity);
    }

    CCScale9Sprite* makeCatButtonBackdrop(float w, float h) const {
        if (m_theme.kind != ThemeKind::Cat) return nullptr;
        return makeRoundedRect(w, h, {0, 0, 0}, 51);
    }

    CCMenuItemSpriteExtra* makeSoftButton(
        CCNode* spr, CCObject* target, SEL_MenuHandler cb, GLubyte alpha = 210
    ) const {
        setNodeAlpha(spr, alpha);
        if (m_theme.kind == ThemeKind::Geode) {
            if (auto rgba = dynamic_cast<CCRGBAProtocol*>(spr)) {
                rgba->setColor(ccColor3B{72, 148, 214});
            }
        }
        return CCMenuItemSpriteExtra::create(spr, target, cb);
    }
};
