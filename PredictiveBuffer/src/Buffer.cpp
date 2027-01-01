#include "Buffer.hpp"

#include <algorithm>

using namespace geode::prelude;

namespace {
    // Values of `pending` that aren't a tick countdown.
    constexpr int PENDING_NONE = -1;
    constexpr int PENDING_OPPOSITE = -2;  // send the opposite input on the next tick

    bool g_enabled = true;
    int g_stage = 0;

    // Invisible copies of the players, used to try out trajectories.
    PlayerObject* g_sim1 = nullptr;
    PlayerObject* g_sim2 = nullptr;
    bool g_simulating = false;
    bool g_simDied = false;
    std::vector<GameObject*> g_filtered;

    bool g_injecting = false;     // we are the ones calling handleButton
    bool g_wanted = false;        // what the real button is doing
    bool g_sent = false;          // what the game was last told
    bool g_lastIsPlayer1 = true;
    int g_pending = PENDING_NONE;
    bool g_pendingDown = false;   // the input being held back
    bool g_queuedOpposite = false;
    bool g_resync = false;        // turned off while holding an input back

    int g_ticksSinceInput = 999;
    int g_spamCount = 0;
    float g_tickDelta = .25f;
    int g_lastSave = 0;

    void cancelPending() {
        g_pending = PENDING_NONE;
        g_queuedOpposite = false;
    }

    // For settings changes: the input we were holding back still has to arrive.
    void cancelPendingAndResync() {
        if (g_pending != PENDING_NONE) g_resync = true;
        cancelPending();
    }

    void inject(GJBaseGameLayer* layer, bool down) {
        g_injecting = true;
        g_sent = down;
        layer->handleButton(down, static_cast<int>(PlayerButton::Jump), g_lastIsPlayer1);
        g_injecting = false;
    }

    PlayerObject* createSimPlayer(PlayLayer* layer) {
        auto player = PlayerObject::create(1, 1, layer, layer, true);
        if (!player) return nullptr;
        player->retain();
        player->setPosition(CCPoint { 0.f, 105.f });
        player->setVisible(false);
        layer->m_objectLayer->addChild(player);
        return player;
    }

    void releaseSimPlayers() {
        CC_SAFE_RELEASE_NULL(g_sim1);
        CC_SAFE_RELEASE_NULL(g_sim2);
        g_simulating = false;
    }

    void copyState(PlayerObject* sim, PlayerObject* real) {
        sim->setVisible(false);
        sim->copyAttributes(real);
        sim->setScale(real->getScale());
        sim->setContentSize(real->getContentSize());
        sim->m_width = real->m_width;
        sim->m_height = real->m_height;
        sim->m_gravityMod = real->m_gravityMod;
        sim->m_isOnGround = real->m_isOnGround;
        sim->m_isUpsideDown = real->m_isUpsideDown;
        sim->m_vehicleSize = real->m_vehicleSize;
        sim->m_playerSpeed = real->m_playerSpeed;
    }

    void setJump(PlayerObject* sim, bool down) {
        if (down) sim->pushButton(PlayerButton::Jump);
        else sim->releaseButton(PlayerButton::Jump);
    }

    void moveSim(PlayerObject* sim, float dt) {
        sim->update(dt);
        sim->updateRotation(dt);
    }

    void collideSim(GJBaseGameLayer* layer, PlayerObject* sim, float dt) {
        sim->m_collisionLogTop->removeAllObjects();
        sim->m_collisionLogBottom->removeAllObjects();
        sim->m_collisionLogLeft->removeAllObjects();
        sim->m_collisionLogRight->removeAllObjects();
        layer->checkCollisions(sim, dt, false);
    }

    bool isFreeFlying(PlayerObject* player) {
        return player->m_isDart || player->m_isBird || player->m_isSwing;
    }

    struct SimResult {
        int survived = 0;              // ticks survived after the input
        bool diedBeforeInput = false;
    };

    // Plays out what happens if the input lands `delay` ticks from now.
    SimResult simulate(
        GJBaseGameLayer* layer, PlayerObject* p1, PlayerObject* p2,
        int delay, bool down, int horizon
    ) {
        if (!g_sim1) return { horizon, false };

        bool dual = p2 && g_sim2;
        g_simulating = true;
        g_simDied = false;

        copyState(g_sim1, p1);
        if (dual) copyState(g_sim2, p2);

        // Until the input lands, the button is in the opposite state.
        if (delay > 0) {
            setJump(g_sim1, !down);
            if (dual) setJump(g_sim2, !down);
        }

        bool flying = isFreeFlying(p1) || (dual && isFreeFlying(p2));
        float dt = (g_tickDelta > .001f && g_tickDelta < 2.f) ? g_tickDelta : .25f;

        SimResult result;
        int airTicks = 0;
        int groundTicks = 0;

        for (int tick = 0; tick < horizon + delay; tick++) {
            if (tick == delay) {
                setJump(g_sim1, down);
                if (dual) setJump(g_sim2, down);
            }

            moveSim(g_sim1, dt);
            if (dual) moveSim(g_sim2, dt);

            if (!g_simDied) collideSim(layer, g_sim1, dt);
            if (!g_simDied && dual) collideSim(layer, g_sim2, dt);

            if (g_simDied) {
                result.diedBeforeInput = tick < delay;
                break;
            }
            if (tick < delay) continue;

            result.survived++;
            if (flying) continue;

            // Jumping and landing safely counts as surviving the whole way.
            bool grounded = g_sim1->m_isOnGround && (!dual || g_sim2->m_isOnGround);
            if (!grounded) {
                airTicks++;
                groundTicks = 0;
            }
            else if (airTicks >= 6 && ++groundTicks > 3) {
                result.survived = horizon;
                break;
            }
        }

        g_simulating = false;
        return result;
    }

    // Returns how many ticks to hold the input back for, or 0 to send it now.
    int findBestDelay(
        GJBaseGameLayer* layer, PlayerObject* p1, PlayerObject* p2,
        bool down, bool wave, bool miniWave
    ) {
        auto stage = buffer::STAGES[g_stage];
        int limit = wave ? stage.wave : stage.all;
        int horizon = miniWave ? 28 : (wave ? 38 : 48);
        // Look further ahead when the delay can be long.
        if (limit > 16) horizon += limit - 16;

        int base = simulate(layer, p1, p2, 0, down, horizon).survived;
        if (base >= horizon) return 0;

        for (int delay = 1; delay <= limit; delay++) {
            auto [survived, diedBeforeInput] = simulate(layer, p1, p2, delay, down, horizon);
            if (diedBeforeInput) return 0;

            if (wave) {
                // Longer delays have to earn a bigger improvement.
                int extra = 2 * (delay - 1);
                if (survived >= base + 10 + extra) return delay;
                if (survived >= horizon && survived - base >= 6 + extra) return delay;
            }
            else if (survived >= std::min(base + 12, horizon)) {
                return delay;
            }
        }
        return 0;
    }
}

namespace buffer {
    void loadSettings() {
        g_enabled = Mod::get()->getSavedValue<bool>("enabled", true);
        g_stage = std::clamp(
            Mod::get()->getSavedValue<int>("stage", 0), 0, static_cast<int>(STAGES.size()) - 1
        );
    }

    bool isEnabled() { return g_enabled; }
    int getStage() { return g_stage; }
    int getLastSave() { return g_lastSave; }

    bool isActive() {
        return g_enabled && STAGES[g_stage].all > 0;
    }

    void setEnabled(bool on) {
        g_enabled = on;
        cancelPendingAndResync();
        Mod::get()->setSavedValue("enabled", on);
    }

    void setStage(int index) {
        g_stage = std::clamp(index, 0, static_cast<int>(STAGES.size()) - 1);
        cancelPendingAndResync();
        Mod::get()->setSavedValue("stage", g_stage);
    }

    bool isSimulating() { return g_simulating; }
    bool isInjecting() { return g_injecting; }

    bool isSimPlayer(PlayerObject* player) {
        return player && (player == g_sim1 || player == g_sim2);
    }

    void markSimDeath() { g_simDied = true; }

    std::vector<GameObject*>* filterObjects(std::vector<GameObject*> const* objects, int count) {
        // Only things that can block or kill. Portals, orbs, pads and triggers
        // would change the real level if a simulated player touched them.
        g_filtered.clear();
        int total = std::min(count, static_cast<int>(objects->size()));
        for (int i = 0; i < total; i++) {
            auto object = (*objects)[i];
            if (!object) continue;
            switch (object->m_objectType) {
                case GameObjectType::Solid:
                case GameObjectType::Hazard:
                case GameObjectType::Slope:
                case GameObjectType::CollisionObject:
                case GameObjectType::AnimatedHazard:
                    g_filtered.push_back(object);
                    break;
                default:
                    break;
            }
        }
        return &g_filtered;
    }

    void onLevelStart(PlayLayer* layer) {
        releaseSimPlayers();
        g_sim1 = createSimPlayer(layer);
        g_sim2 = createSimPlayer(layer);

        cancelPending();
        g_resync = false;
        g_wanted = false;
        g_sent = false;
        g_lastIsPlayer1 = true;
        g_injecting = false;
        g_ticksSinceInput = 999;
        g_spamCount = 0;
        g_lastSave = 0;
    }

    void onLevelEnd() {
        releaseSimPlayers();
        cancelPending();
        g_injecting = false;
        g_spamCount = 0;
    }

    void onPlayerDeath() {
        cancelPending();
        g_resync = false;
        g_sent = false;
        g_spamCount = 0;
    }

    bool onInput(GJBaseGameLayer* layer, bool down, bool isPlayer1) {
        bool dual = layer->m_gameState.m_isDualMode && layer->m_player2;

        // In two-player levels only player 1 is buffered.
        if (!isPlayer1 && layer->m_levelSettings && layer->m_levelSettings->m_twoPlayerMode) {
            return false;
        }

        g_lastIsPlayer1 = isPlayer1;
        g_wanted = down;

        auto p1 = layer->m_player1;
        auto p2 = dual ? layer->m_player2 : nullptr;

        // The ship is never buffered.
        if (!isActive() || !p1 || p1->m_isDead || p1->m_isShip || (p2 && p2->m_isShip)) {
            cancelPending();
            g_sent = down;
            return false;
        }

        // Already holding an input back: remember what the button did meanwhile.
        if (g_pending >= 0) {
            g_queuedOpposite = g_pendingDown != down;
            g_ticksSinceInput = 0;
            return true;
        }
        if (g_pending == PENDING_OPPOSITE) {
            cancelPending();
            if (g_sent != !g_pendingDown) inject(layer, !g_pendingDown);
        }

        bool wave = p1->m_isDart || (p2 && p2->m_isDart);
        bool miniWave =
            (p1->m_isDart && p1->m_vehicleSize < 1.f) ||
            (p2 && p2->m_isDart && p2->m_vehicleSize < 1.f);

        // Spamming in wave is deliberate, so leave it alone.
        bool spamming = false;
        if (g_ticksSinceInput < 8) {
            spamming = g_spamCount >= 2;
            g_spamCount++;
        }
        else {
            g_spamCount = 0;
        }
        g_ticksSinceInput = 0;
        if (wave && spamming) {
            g_sent = down;
            return false;
        }

        // Releasing only matters for the wave and the robot.
        bool robot = p1->m_isRobot || (p2 && p2->m_isRobot);
        if (!down && !wave && !robot) {
            g_sent = false;
            return false;
        }

        g_queuedOpposite = false;
        int delay = findBestDelay(layer, p1, p2, down, wave, miniWave);
        if (delay <= 0) {
            g_sent = down;
            return false;
        }

        g_pendingDown = down;
        g_pending = delay;
        g_lastSave = delay;
        log::debug("Held {} back by {} ticks", down ? "press" : "release", delay);
        return true;
    }

    void beforePlayerUpdate(PlayLayer* layer) {
        if (g_ticksSinceInput < 999) g_ticksSinceInput++;

        bool dual = layer->m_gameState.m_isDualMode && layer->m_player2;
        bool ship = layer->m_player1->m_isShip || (dual && layer->m_player2->m_isShip);

        // While off, only finish off an input that was being held back.
        if (!isActive()) {
            if (g_resync && g_sent != g_wanted) inject(layer, g_wanted);
            g_resync = false;
            return;
        }
        g_resync = false;
        if (ship) cancelPending();

        if (g_pending > 0) {
            g_pending--;
        }
        else if (g_pending == 0) {
            inject(layer, g_pendingDown);
            g_pending = g_queuedOpposite ? PENDING_OPPOSITE : PENDING_NONE;
            g_queuedOpposite = false;
        }
        else if (g_pending == PENDING_OPPOSITE) {
            inject(layer, !g_pendingDown);
            cancelPending();
        }
        else if (g_sent != g_wanted) {
            inject(layer, g_wanted);
        }
    }

    void afterPlayerUpdate(PlayLayer* layer, float dt) {
        float warp = layer->m_gameState.m_timeWarp;
        g_tickDelta = warp > 0.f ? dt / warp : dt;
    }
}
