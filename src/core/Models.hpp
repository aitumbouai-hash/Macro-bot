#pragma once

struct Action {
    int frame; int button; bool down; bool p1;
    double subframe = 0.0;
    float x = 0.f, y = 0.f, rot = 0.f, yv = 0.f;
    bool fix = false;
};

struct MacroEntry {
    std::string displayName;
    fs::path fullPath;
};

enum class ThemeKind {
    Cat,
    GDStyle,
    Geode,
};

enum class BackgroundStyle {
    Cat,
    Midnight,
    Dusk,
    PlainDark,
};

struct ThemeSpec {
    ThemeKind kind = ThemeKind::Cat;
    BackgroundStyle bgStyle = BackgroundStyle::Cat;
    char const* popupTex = "square02_001.png";
};
