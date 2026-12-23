#pragma once

namespace {

static void setNodeAlpha(CCNode* node, GLubyte alpha) {
    if (!node) return;
    if (auto rgba = dynamic_cast<CCRGBAProtocol*>(node)) {
        rgba->setCascadeOpacityEnabled(true);
        rgba->setOpacity(alpha);
    }
    if (auto arr = node->getChildren()) {
        for (auto child : CCArrayExt<CCNode*>(arr)) {
            setNodeAlpha(child, alpha);
        }
    }
}

static bool hasSpriteFrame(char const* frameName) {
    return frameName && CCSpriteFrameCache::get()->spriteFrameByName(frameName) != nullptr;
}

static CCNode* trySpriteFrame(char const* frameName, float scale) {
    if (!hasSpriteFrame(frameName)) return nullptr;
    auto sprite = CCSprite::createWithSpriteFrameName(frameName);
    if (sprite) sprite->setScale(scale);
    return sprite;
}

static CCScale9Sprite* makeRoundedRect(float w, float h, ccColor3B color, GLubyte opacity) {
    auto spr = CCScale9Sprite::create("square02_001.png", {0.f, 0.f, 80.f, 80.f});
    if (!spr) return nullptr;
    spr->setContentSize({w, h});
    spr->setColor(color);
    spr->setOpacity(opacity);
    return spr;
}

static CCNode* makeRoundedClippedSurface(float w, float h, BackgroundStyle style) {
    auto root = CCNode::create();
    root->setContentSize({w, h});
    root->setAnchorPoint({0.f, 0.f});
    root->setPosition({0.f, 0.f});

    // Subtle outer border frames the rounded surface without occluding its interior.
    if (auto border = makeRoundedRect(w + 6.f, h + 6.f, {235, 240, 255}, 220)) {
        border->setAnchorPoint({0.5f, 0.5f});
        border->setPosition({w * 0.5f, h * 0.5f});
        root->addChild(border, -1);
    }

    auto clip = CCClippingNode::create();
    clip->setContentSize({w, h});
    clip->setAnchorPoint({0.f, 0.f});
    clip->setPosition({0.f, 0.f});
    clip->setAlphaThreshold(0.05f);

    if (auto stencil = makeRoundedRect(w, h, {255, 255, 255}, 255)) {
        stencil->setAnchorPoint({0.5f, 0.5f});
        stencil->setPosition({w * 0.5f, h * 0.5f});
        clip->setStencil(stencil);
    }

    if (style == BackgroundStyle::Cat) {
        if (auto bg = CCSprite::create("cat_menu_bg.png"_spr)) {
            auto cs = bg->getContentSize();
            if (cs.width > 0.f && cs.height > 0.f) {
                bg->setScale(std::max(w / cs.width, h / cs.height));
            }
            bg->setPosition({w * 0.5f, h * 0.5f});
            bg->setOpacity(255);
            clip->addChild(bg, 0);
        } else {
            clip->addChild(CCLayerColor::create({18, 22, 34, 255}, w, h), 0);
        }
    } else if (style == BackgroundStyle::Midnight) {
        clip->addChild(CCLayerColor::create({10, 18, 38, 255}, w, h), 0);
    } else if (style == BackgroundStyle::Dusk) {
        auto grad = CCLayerGradient::create({52, 24, 78, 255}, {14, 24, 58, 255});
        grad->setContentSize({w, h});
        clip->addChild(grad, 0);
    } else {
        clip->addChild(CCLayerColor::create({22, 23, 26, 255}, w, h), 0);
    }

    root->addChild(clip, 0);
    return root;
}

static CCNode* makeGeodeWindowBackground(float w, float h) {
    auto root = CCNode::create();
    root->setContentSize({w, h});
    root->setAnchorPoint({0.f, 0.f});
    root->setPosition({0.f, 0.f});

    // Thin accent-tinted border and dark charcoal body emulate a Geode mod inspector window.
    if (auto frame = makeRoundedRect(w + 4.f, h + 4.f, {72, 148, 214}, 210)) {
        frame->setAnchorPoint({0.5f, 0.5f});
        frame->setPosition({w * 0.5f, h * 0.5f});
        root->addChild(frame, -2);
    }
    if (auto body = makeRoundedRect(w, h, {24, 26, 31}, 252)) {
        body->setAnchorPoint({0.5f, 0.5f});
        body->setPosition({w * 0.5f, h * 0.5f});
        root->addChild(body, -1);
    }

    auto divider = CCLayerColor::create({72, 148, 214, 150}, w - 28.f, 1.f);
    divider->setPosition({14.f, h - 42.f});
    root->addChild(divider, 0);

    return root;
}

} // namespace
