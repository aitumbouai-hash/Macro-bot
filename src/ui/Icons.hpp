#pragma once

static ButtonSprite* mkSpr(char const* t, int w, char const* tex, float h = 30.f, float sc = .7f, GLubyte alpha = 215) {
    auto spr = ButtonSprite::create(t, w, true, "goldFont.fnt", tex, h, sc);
    setNodeAlpha(spr, alpha);
    return spr;
}
static void fitTo(CCNode* n, float diameter) {
    float w = n->getContentSize().width;
    if (w > 0.f) n->setScale(diameter / w);
}

static CCNode* makeTrashIcon() {
    const float R = 15.f;
    auto box = CCNode::create();
    box->setContentSize({R * 2, R * 2});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F outline = {0.05f, 0.05f, 0.07f, 1.f};
    ccColor4F redDark = {0.62f, 0.07f, 0.09f, 1.f};
    ccColor4F red = {0.90f, 0.16f, 0.17f, 1.f};
    ccColor4F gloss = {1.f, 0.60f, 0.55f, 0.35f};
    ccColor4F white = {0.98f, 0.98f, 1.f, 1.f};
    ccColor4F edge = {0.40f, 0.04f, 0.06f, 1.f};
    CCPoint c = {R, R};
    d->drawDot(c, R, outline);
    d->drawDot(c, R - 1.6f, redDark);
    d->drawDot({R, R + 1.2f}, R - 3.2f, red);
    d->drawDot({R, R + 5.f}, R - 8.5f, gloss);
    CCPoint lid[4] = {{7.5f, 19.f}, {22.5f, 19.f}, {22.5f, 21.4f}, {7.5f, 21.4f}};
    d->drawPolygon(lid, 4, white, .7f, edge);
    CCPoint handle[4] = {{12.f, 21.4f}, {18.f, 21.4f}, {18.f, 23.4f}, {12.f, 23.4f}};
    d->drawPolygon(handle, 4, white, .7f, edge);
    CCPoint body[4] = {{9.f, 7.f}, {21.f, 7.f}, {19.8f, 18.4f}, {10.2f, 18.4f}};
    d->drawPolygon(body, 4, white, .7f, edge);
    d->drawSegment({12.6f, 9.4f}, {12.6f, 16.2f}, .75f, red);
    d->drawSegment({15.f, 9.4f}, {15.f, 16.2f}, .75f, red);
    d->drawSegment({17.4f, 9.4f}, {17.4f, 16.2f}, .75f, red);
    box->addChild(d);
    return box;
}

static CCNode* makeFolderIcon() {
    if (auto spr = trySpriteFrame("folderIcon_001.png", .52f)) return spr;
    const float R = 15.f;
    auto box = CCNode::create();
    box->setContentSize({R * 2, R * 2});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F outline = {0.06f, 0.06f, 0.08f, 1.f};
    ccColor4F goldDark = {0.68f, 0.46f, 0.05f, 1.f};
    ccColor4F gold = {0.96f, 0.78f, 0.16f, 1.f};
    ccColor4F goldLight = {1.f, 0.90f, 0.35f, 1.f};
    CCPoint c = {R, R};
    d->drawDot(c, R, outline);
    d->drawDot(c, R - 1.6f, goldDark);
    CCPoint tab[4] = {{6.5f, 16.5f}, {14.5f, 16.5f}, {16.2f, 19.5f}, {6.5f, 19.5f}};
    d->drawPolygon(tab, 4, goldLight, .6f, outline);
    CCPoint body[4] = {{5.8f, 7.2f}, {24.2f, 7.2f}, {23.2f, 17.5f}, {6.8f, 17.5f}};
    d->drawPolygon(body, 4, gold, .7f, outline);
    box->addChild(d);
    return box;
}

static CCNode* makeGearIcon() {
    if (auto spr = trySpriteFrame("GJ_optionsBtn_001.png", .52f)) return spr;
    const float S = 28.f;
    auto box = CCNode::create();
    box->setContentSize({S, S});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F outline = {0.06f, 0.06f, 0.08f, 1.f};
    ccColor4F gearCol = {0.72f, 0.86f, 0.24f, 1.f};
    CCPoint c = {S / 2.f, S / 2.f};
    for (int i = 0; i < 8; i++) {
        float ang = i * 3.14159265f / 4.f;
        CCPoint tip = {c.x + std::cos(ang) * 10.5f, c.y + std::sin(ang) * 10.5f};
        d->drawDot(tip, 3.2f, outline);
        d->drawDot(tip, 2.1f, gearCol);
    }
    d->drawDot(c, 7.8f, outline);
    d->drawDot(c, 6.3f, gearCol);
    d->drawDot(c, 3.2f, outline);
    box->addChild(d);
    return box;
}
