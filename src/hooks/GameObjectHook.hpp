#pragma once

class $modify(BotGameObject, GameObject) {
    void addGlow(std::string p0) {
        GameObject::addGlow(std::move(p0));
        if (!Bot::layoutMode || !PlayLayer::get()) return;
        if ((m_objectType == GameObjectType::Decoration &&
             m_objectID != 44 && m_objectID != 38 && m_objectID != 749 && m_objectID != 747) ||
            m_isNoTouch || Bot::s_decoIDs.contains(m_objectID)) {
            m_isHide = true;
        } else {
            m_isHide = false;
        }
    }
};
