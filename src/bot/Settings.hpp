#pragma once

namespace Bot {
    inline double speedValue() {
        return std::clamp(Mod::get()->getSettingValue<double>("speed-value"), 0.05, 2.0);
    }
    inline bool speedActive() {
        return speedOn && std::abs(speedValue() - 1.0) > 0.001;
    }

    inline void applyMusicPitch(float scale) {
        auto engine = FMODAudioEngine::sharedEngine();
        if (!engine || !engine->m_system) return;
        FMOD::ChannelGroup* master = nullptr;
        if (engine->m_system->getMasterChannelGroup(&master) == FMOD_OK && master) {
            master->setPitch(scale);
        }
    }

    inline void applyTimeScale(CCScheduler* sch = nullptr) {
        if (!sch) sch = CCDirector::get()->getScheduler();
        if (!sch) return;
        float target = speedActive() ? static_cast<float>(speedValue()) : 1.f;
        if (std::abs(sch->getTimeScale() - target) > 0.0001f) sch->setTimeScale(target);
        applyMusicPitch(target);
    }
    inline void resetTimeScale(CCScheduler* sch = nullptr) {
        if (!sch) sch = CCDirector::get()->getScheduler();
        if (sch && std::abs(sch->getTimeScale() - 1.f) > 0.0001f) sch->setTimeScale(1.f);
        applyMusicPitch(1.f);
    }

    inline void resetNoclipStats() {
        noclipDeaths = 0;
        noclipDeadFrames = 0;
        noclipDeadLastFrame = false;
        noclipAccuracy = 100.0;
    }

    inline bool botActive() {
        return recording || playing || (noclip && noclipDeaths > 0) || speedActive() || tpsOn;
    }
    inline bool setB(char const* key) {
        if (Mod::get()->hasSetting(key)) return Mod::get()->getSettingValue<bool>(key);
        return false;
    }
    inline bool setBDef(char const* key, bool def) {
        if (Mod::get()->hasSetting(key)) return Mod::get()->getSettingValue<bool>(key);
        return def;
    }
    inline void clickSound() {
        if (setB("click-sounds"))
            FMODAudioEngine::sharedEngine()->playEffect("playSound_01.ogg", 1.f, 0.f, 1.f);
    }
    inline int frameOf(GJBaseGameLayer* l) { return static_cast<int>(l->m_gameState.m_currentProgress); }

    inline std::string endMessage() {
        std::string m = Mod::get()->getSettingValue<std::string>("end-message");
        size_t a = m.find_first_not_of(" \t");
        size_t b = m.find_last_not_of(" \t");
        m = (a == std::string::npos) ? "" : m.substr(a, b - a + 1);
        if (m.empty()) m = "Completed with macro - soggy Bot";
        if (m.size() > 40) m = m.substr(0, 40);
        return m;
    }

    inline BackgroundStyle backgroundStyle() {
        if (!Mod::get()->hasSetting("background-style")) return BackgroundStyle::Cat;
        auto name = Mod::get()->getSettingValue<std::string>("background-style");
        if (name == "Midnight") return BackgroundStyle::Midnight;
        if (name == "Dusk") return BackgroundStyle::Dusk;
        if (name == "Plain Dark") return BackgroundStyle::PlainDark;
        return BackgroundStyle::Cat;
    }

    inline ThemeSpec theme() {
        auto name = Mod::get()->hasSetting("theme")
            ? Mod::get()->getSettingValue<std::string>("theme")
            : std::string("Cat");
        if (name == "GD Style") {
            return {ThemeKind::GDStyle, backgroundStyle(), "GJ_square01.png"};
        }
        if (name == "Geode") {
            return {ThemeKind::Geode, BackgroundStyle::PlainDark, "square02_001.png"};
        }
        return {ThemeKind::Cat, backgroundStyle(), "square02_001.png"};
    }
} // namespace Bot
