#pragma once

namespace Bot {
    inline std::vector<Action> macro;
    inline std::string macroName;
    inline bool inputOnlyMacro = false;
    inline bool recording = false;
    inline bool playing = false;
    inline bool injecting = false;
    inline bool fixStarted = false;
    inline int lastFrame = -1;
    inline size_t idx = 0;
    inline bool completedWithBot = false;
    inline bool forcedTest = false;
    inline std::string importError;

    inline bool noclip = false;
    inline int noclipDeaths = 0;
    inline size_t noclipDeadFrames = 0;
    inline bool noclipDeadLastFrame = false;
    inline double noclipAccuracy = 100.0;

    inline bool layoutMode = false;

    inline bool speedOn = false;
    inline bool tpsOn = false;
    inline int tpsValue = 240;
    inline double extraDelta = 0.0;
    constexpr int BASE_TPS = 240;
} // namespace Bot
