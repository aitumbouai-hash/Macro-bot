#pragma once

class $modify(BotFMODAudio, FMODAudioEngine) {
    void update(float dt) {
        FMODAudioEngine::update(dt);
        float pitch = 1.f;
        if (PlayLayer::get() && Bot::speedActive()) {
            pitch = static_cast<float>(Bot::speedValue());
        }
        Bot::applyMusicPitch(pitch);
    }
};

class $modify(BotScheduler, CCScheduler) {
    void update(float dt) {
        if (PlayLayer::get()) {
            Bot::applyTimeScale(this);
        } else {
            Bot::resetTimeScale(this);
        }
        CCScheduler::update(dt);
    }
};
