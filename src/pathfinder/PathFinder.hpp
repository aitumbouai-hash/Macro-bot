#pragma once

namespace GatoPathFinder {
    struct State {
        bool running = false;
        bool handlingDeath = false;
        bool previousPlaying = false;
        int bestFrame = 0;
        int currentAttemptBest = 0;
        int backtrackStep = 4;
        int maxShiftPerAction = 6;
        int maxActionsBack = 8;
        int warmupFrames = 12;
        int minActionFrame = 6;
        int minProgressForRecord = 2;
        int minSolveFrame = 30;
        int searchWindowFrames = 120;
        int addAttempts = 0;
        int maxAddedActions = 24;
        int restartSerial = 0;
        int lastHandledDeathSerial = -1;
        bool attemptArmed = false;
        bool spawnCaptured = false;
        CCPoint spawnPoint = CCPointZero;
        std::unordered_map<std::string, int> shiftAttempts;
    };

    inline State& get() {
        static State s;
        return s;
    }

    inline bool isRunning() { return get().running; }

    inline std::string actionKey(Action const& a) {
        return fmt::format("{}:{}:{}:{}", a.frame, a.button, a.p1 ? 1 : 2, a.down ? 1 : 0);
    }

    inline void clearActionFix(Action& a) {
        a.fix = false;
        a.x = 0.f;
        a.y = 0.f;
        a.rot = 0.f;
        a.yv = 0.f;
    }

    inline void insertSorted(std::vector<Action>& list, Action const& act) {
        auto it = std::upper_bound(list.begin(), list.end(), act,
            [](Action const& l, Action const& r) { return l.frame < r.frame; });
        list.insert(it, act);
    }

    inline bool hasExactAction(std::vector<Action> const& list, Action const& act) {
        return std::any_of(list.begin(), list.end(), [&](Action const& e) {
            return e.frame == act.frame && e.button == act.button &&
                   e.p1 == act.p1 && e.down == act.down;
        });
    }

    inline bool shiftCandidate(std::vector<Action>& list, State& st,
                               int frameFloor, int frameLimit, int mode) {
        int considered = 0;
        for (int i = static_cast<int>(list.size()) - 1; i >= 0; --i) {
            Action act = list[i];
            if (act.frame > frameLimit) continue;
            if (act.frame < frameFloor) break;

            bool match = false;
            if (mode == 0) match = (act.button == 1 && act.down);
            else if (mode == 1) match = act.down;
            else match = true;
            if (!match) continue;

            if (++considered > st.maxActionsBack) break;

            std::string key = actionKey(act);
            int tries = st.shiftAttempts[key];
            if (tries >= st.maxShiftPerAction) continue;

            int oldFrame = act.frame;
            int newFrame = std::max(st.minActionFrame, oldFrame - st.backtrackStep * (tries + 1));
            if (i > 0) newFrame = std::max(newFrame, list[i - 1].frame + 1);
            if (newFrame >= oldFrame) continue;

            act.frame = newFrame;
            clearActionFix(act);

            list.erase(list.begin() + i);
            insertSorted(list, act);

            st.shiftAttempts.erase(key);
            st.shiftAttempts[actionKey(act)] = tries + 1;
            return true;
        }
        return false;
    }

    inline void stop(std::string const& msg = "", bool error = false) {
        auto& st = get();
        if (!st.running && msg.empty()) return;
        st.running = false;
        st.handlingDeath = false;
        Bot::playing = st.previousPlaying;
        if (!msg.empty()) {
            Notification::create(msg, error ? NotificationIcon::Error : NotificationIcon::Success)->show();
        }
    }

    inline void start(PlayLayer* pl) {
        if (!pl) return;
        auto& st = get();
        if (st.running) return;

        st.running = true;
        st.handlingDeath = false;
        st.previousPlaying = Bot::playing;
        st.bestFrame = 0;
        st.currentAttemptBest = 0;
        st.addAttempts = 0;
        st.shiftAttempts.clear();
        st.restartSerial = 0;
        st.lastHandledDeathSerial = -1;
        st.attemptArmed = false;
        st.spawnCaptured = false;
        st.spawnPoint = CCPointZero;

        Bot::recording = false;
        Bot::playing = true;
        Bot::idx = 0;
        Bot::lastFrame = -1;
        Bot::fixStarted = false;

        if (pl->m_isPaused) {
            if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0)) {
                pause->onResume(nullptr);
            }
        }
        pl->resetLevel();
        Notification::create("PathFinder started", NotificationIcon::Info)->show();
    }

    inline void onFrame(PlayLayer* pl, int frame) {
        auto& st = get();
        if (!st.running) return;

        if (frame <= 1) {
            st.attemptArmed = false;
            st.spawnCaptured = false;
        }
        if (pl && pl->m_player1) {
            if (!st.spawnCaptured) {
                st.spawnPoint = pl->m_player1->getPosition();
                st.spawnCaptured = true;
            }
            if (!st.attemptArmed) {
                auto pos = pl->m_player1->getPosition();
                if (std::abs(pos.x - st.spawnPoint.x) > 24.f ||
                    std::abs(pos.y - st.spawnPoint.y) > 24.f ||
                    frame >= st.minSolveFrame) {
                    st.attemptArmed = true;
                }
            }
        } else if (frame >= st.minSolveFrame) {
            st.attemptArmed = true;
        }

        if (frame > st.currentAttemptBest) st.currentAttemptBest = frame;
        if (frame > st.warmupFrames) st.lastHandledDeathSerial = -1;
    }

    inline void onLevelComplete(int frame) {
        auto& st = get();
        if (!st.running) return;
        st.currentAttemptBest = std::max(st.currentAttemptBest, frame);
        if (st.currentAttemptBest >= st.minProgressForRecord &&
            st.currentAttemptBest > st.bestFrame) {
            st.bestFrame = st.currentAttemptBest;
        }
        stop(fmt::format("PathFinder completed at frame {}.", st.bestFrame));
    }

    inline void onDeath(int frame) {
        auto& st = get();
        if (!st.running || st.handlingDeath) return;
        if (st.lastHandledDeathSerial == st.restartSerial) return;

        st.handlingDeath = true;
        st.lastHandledDeathSerial = st.restartSerial;
        st.currentAttemptBest = std::max(st.currentAttemptBest, frame);

        if (!st.attemptArmed || st.currentAttemptBest < st.minSolveFrame) {
            st.handlingDeath = false;
            return;
        }

        if (st.currentAttemptBest >= st.minProgressForRecord &&
            st.currentAttemptBest > st.bestFrame) {
            st.bestFrame = st.currentAttemptBest;
            st.shiftAttempts.clear();
            st.addAttempts = 0;
        }

        auto& list = Bot::macro;
        int effectiveFrame = std::max(frame, st.minActionFrame);
        int anchorFrame = st.bestFrame > 0 ? std::max(st.bestFrame, effectiveFrame) : effectiveFrame;
        int frameFloor = std::max(st.minActionFrame, anchorFrame - st.searchWindowFrames);
        int frameLimit = std::max(
            std::max(st.bestFrame, effectiveFrame),
            st.currentAttemptBest <= st.warmupFrames ? st.warmupFrames : effectiveFrame
        );

        bool changed = shiftCandidate(list, st, frameFloor, frameLimit, 0)
                    || shiftCandidate(list, st, frameFloor, frameLimit, 1)
                    || shiftCandidate(list, st, frameFloor, frameLimit, 2);

        if (!changed && st.addAttempts < st.maxAddedActions) {
            int targetFrame = std::clamp(
                frameLimit - st.backtrackStep * (st.addAttempts + 1), frameFloor, frameLimit);
            Action press{targetFrame, 1, true, true};
            Action release{targetFrame + 1, 1, false, true};
            bool inserted = false;
            if (!hasExactAction(list, press))   { insertSorted(list, press);   inserted = true; }
            if (!hasExactAction(list, release)) { insertSorted(list, release); inserted = true; }
            if (!inserted) {
                st.addAttempts++;
                targetFrame = std::clamp(targetFrame - st.backtrackStep, frameFloor, frameLimit);
                press.frame = targetFrame;
                release.frame = targetFrame + 1;
                if (!hasExactAction(list, press))   insertSorted(list, press);
                if (!hasExactAction(list, release)) insertSorted(list, release);
            }
            st.addAttempts++;
            changed = true;
        }

        if (!changed) {
            stop(fmt::format("CRITICAL STUCK at frame {}!", std::max(st.bestFrame, frame)), true);
            return;
        }

        std::sort(list.begin(), list.end(), [](Action const& a, Action const& b) {
            return a.frame < b.frame;
        });

        Loader::get()->queueInMainThread([] {
            auto& s = get();
            if (!s.running) { s.handlingDeath = false; return; }
            if (auto pl = PlayLayer::get()) {
                if (pl->m_isPaused) {
                    if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0)) {
                        pause->onResume(nullptr);
                    }
                }
                pl->resetLevel();
            }
            s.currentAttemptBest = 0;
            s.attemptArmed = false;
            s.spawnCaptured = false;
            Bot::idx = 0;
            Bot::lastFrame = -1;
            Bot::fixStarted = false;
            s.restartSerial++;
            s.handlingDeath = false;
        });
    }
}
