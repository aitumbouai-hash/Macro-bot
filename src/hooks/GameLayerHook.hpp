#pragma once

class $modify(BotGJBGL, GJBaseGameLayer) {
    void simulateImportedClick(Action const& a) {
        auto performButton = a.down ? &PlayerObject::pushButton : &PlayerObject::releaseButton;
        bool player2 = !a.p1;
        bool swapControls = GameManager::get()->getGameVariable(GameVar::Flip2PlayerControls);
        player2 = swapControls ? !player2 : player2;
        auto btn = static_cast<PlayerButton>(a.button);

        auto triggerEvent = [this, btn, down = a.down](bool secondPlayer) {
            GJGameEvent event = GJGameEvent::None;
            switch (btn) {
                case PlayerButton::Jump:  event = down ? GJGameEvent::JumpPush  : GJGameEvent::JumpRelease;  break;
                case PlayerButton::Left:  event = down ? GJGameEvent::LeftPush  : GJGameEvent::LeftRelease;  break;
                case PlayerButton::Right: event = down ? GJGameEvent::RightPush : GJGameEvent::RightRelease; break;
                default: return;
            }
            this->gameEventTriggered(event, 0, secondPlayer ? 2 : 1);
        };

        if (m_levelSettings && m_levelSettings->m_twoPlayerMode) {
            PlayerObject* player = player2 ? m_player2 : m_player1;
            if (player && (player->*performButton)(btn)) triggerEvent(player2);
        } else {
            if (m_player1 && (m_player1->*performButton)(btn)) triggerEvent(false);
            if (m_gameState.m_isDualMode && m_player2 && (m_player2->*performButton)(btn)) triggerEvent(true);
        }

        if (m_effectManager) m_effectManager->playerButton(a.down, !player2);
        if (a.down) {
            m_clicks++;
            if (btn == PlayerButton::Jump) m_jumping = true;
        }
    }

    void stepNoclipStats() {
        auto* pl = PlayLayer::get();
        if (!pl) {
            Bot::resetNoclipStats();
            return;
        }
        if (pl->m_hasCompletedLevel || pl->m_levelEndAnimationStarted) return;

        bool wasDead = Bot::noclipDeadLastFrame;
        if (wasDead) {
            Bot::noclipDeadFrames++;
        }
        Bot::noclipDeadLastFrame = false;

        auto frame = m_gameState.m_currentProgress;
        if (frame > 0) {
            double acc = static_cast<double>(frame - static_cast<double>(Bot::noclipDeadFrames)) * 100.0 / static_cast<double>(frame);
            Bot::noclipAccuracy = std::clamp(acc, 0.0, 100.0);
        }
    }

    void addToSection(GameObject* object) {
        if (!object) {
            GJBaseGameLayer::addToSection(object);
            return;
        }
        double x = object->m_positionX;
        double y = object->m_positionY;
        auto sanitize = [](double& value) {
            if (std::isnan(value)) {
                value = 0.0;
            } else if (std::isinf(value)) {
                value = value > 0.0 ? std::numeric_limits<double>::max() : std::numeric_limits<double>::lowest();
            }
        };
        sanitize(object->m_positionX);
        sanitize(object->m_positionY);
        GJBaseGameLayer::addToSection(object);
        object->m_positionX = x;
        object->m_positionY = y;
    }

    void updateColor(
        cocos2d::ccColor3B& color,
        float fadeTime,
        int colorID,
        bool blending,
        float opacity,
        cocos2d::ccHSVValue& copyHSV,
        int colorIDToCopy,
        bool copyOpacity,
        EffectGameObject* callerObject,
        int unk1,
        int unk2
    ) {
        if (Bot::layoutMode && PlayLayer::get() && !m_isEditor) {
            switch (colorID) {
                case 1000: color = {40, 125, 255}; break;
                case 1001:
                case 1009: color = {0, 102, 255}; break;
                case 1002: color = {255, 255, 255}; break;
                case 1013:
                case 1014: color = {40, 125, 255}; break;
                default: break;
            }
        }
        GJBaseGameLayer::updateColor(
            color, fadeTime, colorID, blending, opacity,
            copyHSV, colorIDToCopy, copyOpacity, callerObject, unk1, unk2
        );
    }

    void handleButton(bool down, int button, bool p1) {
        if (PlayLayer::get()) {
            if (Bot::playing && !Bot::injecting) return;
            if (Bot::recording && !Bot::injecting) {
                Action a{static_cast<int>(m_gameState.m_currentProgress), button, down, p1};
                auto pl = p1 ? m_player1 : m_player2;
                if (pl) {
                    a.x = pl->getPositionX();
                    a.y = pl->getPositionY();
                    a.rot = pl->getRotation();
                    a.yv = static_cast<float>(pl->m_yVelocity);
                    a.fix = true;
                }
                Bot::macro.push_back(a);
            }
        }
        GJBaseGameLayer::handleButton(down, button, p1);
    }

    void update(float dt) {
        if (PlayLayer::get() && Bot::tpsOn && Bot::tpsValue > 0) {
            Bot::extraDelta += dt;
            double warp = std::min(static_cast<double>(m_gameState.m_timeWarp), 1.0);
            double effTps = static_cast<double>(Bot::tpsValue) / std::max(0.01, warp);
            double spt = 1.0 / effTps;
            double steps = std::round(Bot::extraDelta / spt);
            double totalDelta = steps * spt;
            Bot::extraDelta -= totalDelta;
            int subTicks = std::clamp(static_cast<int>(steps), 1, 16);
            float subDt = static_cast<float>(totalDelta / static_cast<double>(subTicks));
            for (int i = 0; i < subTicks; i++) {
                GJBaseGameLayer::update(subDt);
            }
            return;
        }
        GJBaseGameLayer::update(dt);
    }

    void applyInputOnlyFixes(Action const& a, int f) {
        if (a.down) Bot::fixStarted = true;
        auto pl = a.p1 ? m_player1 : m_player2;
        if (!pl || !Bot::fixStarted) return;
        if (a.subframe > 0.25 && (f - a.frame) >= 1 && a.down) {
            pl->m_yVelocity = static_cast<float>(pl->m_yVelocity * 0.985);
        }
        if (!std::isfinite(pl->m_yVelocity)) pl->m_yVelocity = 0.f;
        if (!std::isfinite(pl->getRotation())) pl->setRotation(0.f);
    }

    void applyCoordFixes(Action const& a) {
        if (a.down) Bot::fixStarted = true;
        if (!a.fix || !Bot::fixStarted) return;
        auto pl = a.p1 ? m_player1 : m_player2;
        if (!pl) return;
        pl->setPosition({a.x, a.y});
        pl->setRotation(a.rot);
        pl->m_yVelocity = a.yv;
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (PlayLayer::get()) {
            int rawF = static_cast<int>(m_gameState.m_currentProgress);
            int f = rawF;

            if (Bot::recording) {
                if (f < Bot::lastFrame)
                    std::erase_if(Bot::macro, [f](Action const& a){ return a.frame >= f; });
                Bot::lastFrame = f;
            }
            if (Bot::playing && !Bot::macro.empty()) {
                if (f < Bot::lastFrame || Bot::idx > Bot::macro.size() || Bot::lastFrame < 0) {
                    Bot::injecting = true;
                    GJBaseGameLayer::handleButton(false, 1, true);
                    GJBaseGameLayer::handleButton(false, 1, false);
                    Bot::injecting = false;
                    Bot::fixStarted = false;
                    Bot::idx = std::lower_bound(Bot::macro.begin(), Bot::macro.end(), f,
                        [](Action const& a, int v){ return a.frame < v; }) - Bot::macro.begin();
                }
                Bot::lastFrame = f;
                bool fixes = Bot::setBDef("input-fixes", true);
                int prevActionFrame = -1;
                int prevActionBtn = -1;
                bool prevActionP1 = true;
                bool prevActionDown = false;
                while (Bot::idx < Bot::macro.size() && Bot::macro[Bot::idx].frame <= f) {
                    auto& a = Bot::macro[Bot::idx++];
                    if (Bot::inputOnlyMacro) {
                        if (fixes &&
                            a.frame == prevActionFrame && a.button == prevActionBtn &&
                            a.p1 == prevActionP1 && a.down == prevActionDown) {
                            continue;
                        }
                        prevActionFrame = a.frame;
                        prevActionBtn = a.button;
                        prevActionP1 = a.p1;
                        prevActionDown = a.down;

                        if (fixes) this->applyInputOnlyFixes(a, f);
                        Bot::injecting = true;
                        this->simulateImportedClick(a);
                        Bot::injecting = false;
                    } else {
                        if (fixes) this->applyCoordFixes(a);
                        Bot::injecting = true;
                        this->handleButton(a.down, a.button, a.p1);
                        Bot::injecting = false;
                    }
                    if (a.down) Bot::clickSound();
                }
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        if (PlayLayer::get()) this->stepNoclipStats();
    }
};
