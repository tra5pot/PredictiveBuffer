#pragma once

#include <Geode/Geode.hpp>
#include <Geode/binding/GJBaseGameLayer.hpp>
#include <Geode/binding/PlayLayer.hpp>
#include <Geode/binding/PlayerObject.hpp>
#include <array>

namespace buffer {
    // Limits are physics ticks: 4 ticks = 1 frame at 60 FPS.
    struct Stage {
        int all;   // every gamemode except wave
        int wave;  // wave only
    };

    // {0, 0} means raw input.
    inline constexpr std::array<Stage, 10> STAGES {{
        {2, 2}, {4, 4}, {8, 8}, {16, 8}, {24, 24},
        {32, 32}, {48, 48}, {54, 54}, {60, 60}, {0, 0},
    }};

    // ---- settings ----
    void loadSettings();
    bool isEnabled();          // the master switch
    void setEnabled(bool on);
    int getStage();            // 0-9
    void setStage(int index);
    bool isActive();           // switch is on AND the stage isn't raw input

    // ---- simulation state, read by the hooks ----
    bool isSimulating();
    bool isInjecting();        // a handleButton call that we made ourselves
    bool isSimPlayer(PlayerObject* player);
    void markSimDeath();
    std::vector<GameObject*>* filterObjects(std::vector<GameObject*> const* objects, int count);

    // ---- level lifecycle ----
    void onLevelStart(PlayLayer* layer);
    void onLevelEnd();
    void onPlayerDeath();

    // ---- input ----
    // Returns true if the input was taken and must not reach the game yet.
    bool onInput(GJBaseGameLayer* layer, bool down, bool isPlayer1);
    void beforePlayerUpdate(PlayLayer* layer);
    void afterPlayerUpdate(PlayLayer* layer, float dt);

    // The size of the last save in ticks, 0 if there hasn't been one.
    int getLastSave();
}
