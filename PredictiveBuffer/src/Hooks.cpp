#include "Buffer.hpp"

#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

using namespace geode::prelude;

class $modify(BufPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        buffer::onLevelStart(this);
        return true;
    }

    void onQuit() {
        buffer::onLevelEnd();
        PlayLayer::onQuit();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (buffer::isSimulating() && buffer::isSimPlayer(player)) {
            buffer::markSimDeath();
            return;
        }
        buffer::onPlayerDeath();
        PlayLayer::destroyPlayer(player, object);
    }

    void playEndAnimationToPos(CCPoint position) {
        if (!buffer::isSimulating()) PlayLayer::playEndAnimationToPos(position);
    }
};

class $modify(BufBaseGameLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        // Run first so other mods see the input at the moment it is really sent.
        if (!self.setHookPriority("GJBaseGameLayer::handleButton", -1000000)) {
            log::warn("Couldn't set the handleButton hook priority");
        }
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        bool ours = buffer::isInjecting();
        if (
            !ours && !buffer::isSimulating() &&
            button == static_cast<int>(PlayerButton::Jump) &&
            PlayLayer::get() == static_cast<GJBaseGameLayer*>(this) &&
            buffer::onInput(this, down, isPlayer1)
        ) {
            return;
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void collisionCheckObjects(
        PlayerObject* player, std::vector<GameObject*>* objects, int objectCount, float dt
    ) {
        if (!buffer::isSimulating()) {
            return GJBaseGameLayer::collisionCheckObjects(player, objects, objectCount, dt);
        }
        auto filtered = buffer::filterObjects(objects, objectCount);
        GJBaseGameLayer::collisionCheckObjects(
            player, filtered, static_cast<int>(filtered->size()), dt
        );
    }

    bool canBeActivatedByPlayer(PlayerObject* player, EffectGameObject* object) {
        if (buffer::isSimulating()) return false;
        return GJBaseGameLayer::canBeActivatedByPlayer(player, object);
    }

    void playerTouchedRing(PlayerObject* player, RingObject* object) {
        if (!buffer::isSimulating()) GJBaseGameLayer::playerTouchedRing(player, object);
    }
};

class $modify(BufPlayerObject, PlayerObject) {
    void update(float dt) {
        auto layer = buffer::isSimulating() ? nullptr : PlayLayer::get();
        bool tracked = layer && layer->m_player1 == this;

        if (tracked) buffer::beforePlayerUpdate(layer);
        PlayerObject::update(dt);
        if (tracked) buffer::afterPlayerUpdate(layer, dt);
    }

    // The simulated players must not leave anything visible behind.
    void incrementJumps() {
        if (!buffer::isSimulating()) PlayerObject::incrementJumps();
    }

    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (!buffer::isSimulating()) PlayerObject::playSpiderDashEffect(from, to);
    }

    void ringJump(RingObject* object, bool skipCheck) {
        if (!buffer::isSimulating()) PlayerObject::ringJump(object, skipCheck);
    }
};

class $modify(BufHardStreak, HardStreak) {
    void addPoint(CCPoint point) {
        if (!buffer::isSimulating()) HardStreak::addPoint(point);
    }
};

class $modify(BufGameObject, GameObject) {
    void playShineEffect() {
        if (!buffer::isSimulating()) GameObject::playShineEffect();
    }
};

class $modify(BufEffectGameObject, EffectGameObject) {
    void triggerObject(GJBaseGameLayer* layer, int uniqueID, std::vector<int> const* remapKeys) {
        if (!buffer::isSimulating()) EffectGameObject::triggerObject(layer, uniqueID, remapKeys);
    }
};
