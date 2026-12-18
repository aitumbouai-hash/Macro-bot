#pragma once

#include <Geode/Geode.hpp>
#include <string>
#include <vector>

namespace gato::ui {

enum class XdInputType {
    None,
    Settings,
    Autosave,
    Tps,
    Speedhack,
    AudioSpeedhack,
    Seed,
    Respawn
};

struct XdSettingEntry {
    std::string label;
    std::string settingId;
    XdInputType input = XdInputType::None;
    float labelScale = 0.4f;
    cocos2d::SEL_MenuHandler callback = nullptr;
    bool disabled = false;
};

using XdSettingsPage = std::vector<XdSettingEntry>;

inline const std::vector<XdSettingsPage>& getXdSettingsPages() {
    static const std::vector<XdSettingsPage> pages = {
        // Pagina 0: Fisica / Trayectoria / Salida
        {
            {"TPS Bypass:", "macro_tps_enabled", XdInputType::Tps, 0.4f},
            {"Speedhack:", "macro_speedhack_enabled", XdInputType::Speedhack, 0.4f},
            {"Speed. Audio:", "macro_audio_speedhack_enabled", XdInputType::AudioSpeedhack, 0.4f},
            {"Enable Noclip:", "macro_noclip", XdInputType::Settings, 0.325f},
            {"Show Trajectory:", "macro_show_trajectory", XdInputType::Settings, 0.325f},
            {"Confirm on Exit:", "macro_confirm_on_exit", XdInputType::None},
        },
        // Pagina 1: Respawn / Seed / Sincronia
        {
            {"Instant respawn:", "macro_instant_respawn", XdInputType::None},
            {"No death effect:", "macro_no_death_effect", XdInputType::None},
            {"Seed:", "macro_seed_enabled", XdInputType::Seed, 0.4f},
            {"Speed Music Sync:", "macro_speedhack_audio", XdInputType::None},
            {"Enable Layout Mode:", "macro_layout_mode", XdInputType::None},
            {"Auto Swift Click:", "auto_swift_click_enabled", XdInputType::Settings, 0.3f},
        },
        // Pagina 2: Ventana / HUD / Labels
        {
#ifdef GEODE_IS_WINDOWS
            {"Force cursor on open:", "menu_show_cursor", XdInputType::None},
            {"Button on pause menu:", "menu_show_button", XdInputType::None},
            {"Pause on open:", "menu_pause_on_open", XdInputType::None},
#else
            {"Always show buttons:", "macro_always_show_buttons", XdInputType::None},
            {"Hide speedhack button:", "macro_hide_speedhack", XdInputType::None},
            {"Hide Frame Stepper:", "macro_hide_stepper", XdInputType::None, 0.3f},
#endif
            {"Hide labels on render:", "render_hide_labels", XdInputType::None},
            {"Hide playing label:", "macro_hide_playing_label", XdInputType::None},
            {"Hide recording label:", "macro_hide_recording_label", XdInputType::None},
        },
        // Pagina 3: Clicks / Stepper / Fixes
        {
            {"Enable Clickbot:", "clickbot_enabled", XdInputType::Settings, 0.325f},
            {"Enable Autoclicker:", "autoclicker_enabled", XdInputType::Settings, 0.3f},
            {"Always Practice Fixes:", "macro_always_practice_fixes", XdInputType::None},
            {"Ignore inputs:", "macro_ignore_inputs", XdInputType::None},
            {"Show Frame Label:", "macro_show_frame_label", XdInputType::None},
            {"Enable Frame Stepper:", "macro_frame_stepper", XdInputType::None},
        },
        // Pagina 4: Portales / Mirror / Autosave
        {
            {"Respawn Time:", "respawn_time_enabled", XdInputType::Respawn},
            {"Input Mirror:", "p2_input_mirror", XdInputType::Settings, 0.325f},
            {"Disable Shaders:", "disable_shaders", XdInputType::None},
            {"Instant Mirror Portal:", "instant_mirror_portal", XdInputType::None},
            {"No Mirror Portal:", "no_mirror_portal", XdInputType::None},
            {"Enable Auto Saving:", "macro_auto_save", XdInputType::Autosave},
        },
        // Pagina 5: Ghost / Pathfinder / Blur
        {
            {"Ghost Playback:", "macro_show_ghost", XdInputType::None},
            {"Path Finder:", "macro_pathfinder_enabled", XdInputType::Settings, 0.325f},
            {"Enable Blur:", "menu_enable_blur", XdInputType::None},
        },
    };
    return pages;
}

class GatoXdMenuLayer : public cocos2d::CCLayer {
public:
    static GatoXdMenuLayer* create();
    static GatoXdMenuLayer* open(bool instant = false);
    void close(cocos2d::CCObject* sender = nullptr);

protected:
    bool init() override;
    void onClose(cocos2d::CCObject* sender);

private:
    cocos2d::CCLayerColor* m_backdrop = nullptr;
    cocos2d::extension::CCScale9Sprite* m_bgSprite = nullptr;
    cocos2d::CCMenu* m_rootMenu = nullptr;
    std::vector<cocos2d::CCNode*> m_pageNodes;
    std::vector<cocos2d::CCSprite*> m_pageDots;

    geode::CCMenuItemToggler* m_recordToggle = nullptr;
    geode::CCMenuItemToggler* m_playToggle = nullptr;
    geode::CCMenuItemToggler* m_renderToggle = nullptr;
    cocos2d::CCLabelBMFont* m_actionsLabel = nullptr;

    geode::TextInput* m_widthInput = nullptr;
    geode::TextInput* m_heightInput = nullptr;
    geode::TextInput* m_bitrateInput = nullptr;
    geode::TextInput* m_fpsInput = nullptr;
    geode::TextInput* m_codecInput = nullptr;
    geode::TextInput* m_inlineInput = nullptr;
    cocos2d::extension::CCScale9Sprite* m_inlineBg = nullptr;

    int m_currentPage = 0;
    bool m_cursorWasHidden = false;

    void applyTranslucentStyle();
    void buildPanelFrames();
    void buildMacroSection();
    void buildRenderSection();
    void buildSettingsPager();
    void loadPage(int page);
    void loadSettingRow(const XdSettingEntry& entry, float yPos);
    void updateDots();

    void onPageTurn(cocos2d::CCObject* sender);
    void onToggleSetting(cocos2d::CCObject* sender);
    void onToggleRecord(cocos2d::CCObject* sender);
    void onTogglePlay(cocos2d::CCObject* sender);
    void onToggleRender(cocos2d::CCObject* sender);
    void onOpenSave(cocos2d::CCObject* sender);
    void onOpenLoad(cocos2d::CCObject* sender);
    void onOpenEdit(cocos2d::CCObject* sender);
    void onOpenKeybindsOrButtons(cocos2d::CCObject* sender);
    void onOpenMoreSettings(cocos2d::CCObject* sender);
    void onOpenRenderPresets(cocos2d::CCObject* sender);
    void onOpenRenderSettings(cocos2d::CCObject* sender);
    void onOpenAutosaves(cocos2d::CCObject* sender);
    void onShowCodecHelp(cocos2d::CCObject* sender);
    void onShowMacroInfo(cocos2d::CCObject* sender);
};

} // namespace gato::ui
