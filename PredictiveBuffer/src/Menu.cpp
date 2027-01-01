#include "Buffer.hpp"

#include <Geode/loader/SettingV3.hpp>
#include <Geode/ui/Button.hpp>
#include <Geode/ui/ButtonBackgroundSprite.hpp>
#include <Geode/ui/Label.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/Toggler.hpp>

using namespace geode::prelude;

namespace {
    std::string describeStage(int index) {
        auto stage = buffer::STAGES[index];
        if (stage.all == 0) return "Raw input";
        if (stage.all == stage.wave) return fmt::format("{} ticks", stage.all);
        return fmt::format("{} ticks, {} wave", stage.all, stage.wave);
    }

    class BufferMenu final : public Popup {
        static inline BufferMenu* s_open = nullptr;

        std::array<ButtonBackgroundSprite*, buffer::STAGES.size()> m_stageSprites {};
        Label* m_status = nullptr;

        ~BufferMenu() override {
            if (s_open == this) s_open = nullptr;
        }

        bool init() {
            if (!Popup::init(340.f, 240.f)) return false;
            this->setID("buffer-menu"_spr);
            this->setTitle("Input Buffer");

            auto toggle = Toggler::createWithStandardSprites(.7f, [this](Toggler*, bool on) {
                buffer::setEnabled(on);
                this->refresh();
            });
            if (buffer::isEnabled()) toggle->toggle();
            m_mainLayer->addChildAtPosition(toggle, Anchor::Top, { -45.f, -50.f });

            auto toggleLabel = Label::create("Buffer on", "bigFont.fnt");
            toggleLabel->setScale(.5f);
            toggleLabel->setAnchorPoint({ 0.f, .5f });
            m_mainLayer->addChildAtPosition(toggleLabel, Anchor::Top, { -25.f, -50.f });

            // Two columns of five.
            for (int i = 0; i < static_cast<int>(buffer::STAGES.size()); i++) {
                auto text = fmt::format("{}. {}", i + 1, describeStage(i));
                auto sprite = ButtonBackgroundSprite::create(text, "bigFont.fnt");
                sprite->setLabelScale(.4f);
                sprite->setWidth(148.f);
                sprite->setHeight(23.f);
                m_stageSprites[i] = sprite;

                auto button = Button::createWithNode(sprite, [this, i](Button*) {
                    buffer::setStage(i);
                    this->refresh();
                });
                float x = i < 5 ? -79.f : 79.f;
                float y = -82.f - 26.f * (i % 5);
                m_mainLayer->addChildAtPosition(button, Anchor::Top, { x, y });
            }

            m_status = Label::create("", "chatFont.fnt");
            m_status->setScale(.65f);
            m_mainLayer->addChildAtPosition(m_status, Anchor::Bottom, { 0.f, 18.f });

            this->refresh();
            return true;
        }

        void refresh() {
            for (int i = 0; i < static_cast<int>(m_stageSprites.size()); i++) {
                bool selected = i == buffer::getStage();
                // Green marks the selected stage, grey the others.
                m_stageSprites[i]->setBG(selected ? "GJ_button_01.png" : "GJ_button_04.png", false);
                m_stageSprites[i]->setOpacity(buffer::isEnabled() ? 255 : 120);
            }

            if (!buffer::isActive()) {
                m_status->setString("Off: your inputs are untouched");
            }
            else if (int ticks = buffer::getLastSave()) {
                m_status->setString(
                    fmt::format("Last save: {} ticks ({:.2f} frames at 60 FPS)", ticks, ticks / 4.f).c_str()
                );
            }
            else {
                m_status->setString("On: no saves yet in this level");
            }
        }

    public:
        static BufferMenu* create() {
            auto menu = new BufferMenu();
            if (menu->init()) {
                menu->autorelease();
                return menu;
            }
            delete menu;
            return nullptr;
        }

        static void toggleOpen(PlayLayer* layer) {
            if (s_open) {
                s_open->onClose(nullptr);
                return;
            }
            // Pause first, so the level doesn't keep running behind the menu.
            if (!layer->m_isPaused && !layer->m_hasCompletedLevel) layer->pauseGame(false);

            if (auto menu = BufferMenu::create()) {
                s_open = menu;
                menu->show();
            }
        }

        static void refreshIfOpen() {
            if (s_open) s_open->refresh();
        }

        void onClose(CCObject* sender) override {
            s_open = nullptr;
            Popup::onClose(sender);
        }
    };

    // The level that is on screen, or nullptr in menus and the editor.
    PlayLayer* currentLevel() {
        auto layer = PlayLayer::get();
        if (!layer || layer->getParent() != CCDirector::get()->getRunningScene()) return nullptr;
        return layer;
    }
}

$on_mod(Loaded) {
    buffer::loadSettings();

    listenForKeybindSettingPresses("open-menu", [](Keybind const&, bool down, bool repeat, double) {
        auto layer = currentLevel();
        if (!layer) return false;
        if (down && !repeat) BufferMenu::toggleOpen(layer);
        return true;
    });

    listenForKeybindSettingPresses("cycle-stage", [](Keybind const&, bool down, bool repeat, double) {
        if (!currentLevel()) return false;
        if (down && !repeat) {
            int next = (buffer::getStage() + 1) % static_cast<int>(buffer::STAGES.size());
            buffer::setStage(next);
            BufferMenu::refreshIfOpen();
            auto text = fmt::format(
                "Stage {}: {}{}", next + 1, describeStage(next), buffer::isEnabled() ? "" : " (buffer is off)"
            );
            Notification::create(text, NotificationIcon::None, .7f)->show();
        }
        return true;
    });
}
