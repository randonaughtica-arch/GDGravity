#include "editor/Session.hpp"

#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>

#include <memory>

using namespace geode::prelude;

// Rules are saved inside the level itself, so they follow it through renames and copies of the save.
class $modify(GravityLevel, GJGameLevel) {
    struct Fields {
        std::string m_rules;
    };

    void encodeWithCoder(DS_Dictionary* dict) {
        GJGameLevel::encodeWithCoder(dict);
        if (m_levelType != GJLevelType::Editor) return;
        if (m_fields->m_rules.empty()) return;
        // A dictionary because DS_Dictionary::setStringForKey can't be called on iOS.
        auto data = CCDictionary::create();
        data->setObject(CCString::create(m_fields->m_rules), "rules");
        dict->setDictForKey("data"_spr, data);
    }

    void dataLoaded(DS_Dictionary* dict) {
        GJGameLevel::dataLoaded(dict);
        if (dict->stepIntoSubDictWithKey("data"_spr)) {
            m_fields->m_rules = dict->getStringForKey("rules");
            dict->stepOutOfSubDict();
        }
    }
};

std::string storedRules(GJGameLevel* level) {
    return static_cast<GravityLevel*>(level)->m_fields->m_rules;
}

void storeRules(GJGameLevel* level, std::string const& text) {
    static_cast<GravityLevel*>(level)->m_fields->m_rules = text;
}

class $modify(GravityEditorLayer, LevelEditorLayer) {
    struct Fields {
        std::unique_ptr<Session> m_session;
    };

    bool init(GJGameLevel* level, bool noUI) {
        if (!LevelEditorLayer::init(level, noUI)) return false;
        m_fields->m_session = std::make_unique<Session>(this);
        m_fields->m_session->load(storedRules(level));
        return true;
    }

    // Every way of saving goes through here, including auto-saves during a preview.
    std::string getLevelString() {
        auto session = m_fields->m_session.get();
        if (!session) return LevelEditorLayer::getLevelString();
        return session->withoutPreview([&] {
            storeRules(m_level, session->save());
            return LevelEditorLayer::getLevelString();
        });
    }
};

Session* Session::get() {
    auto layer = LevelEditorLayer::get();
    return layer ? static_cast<GravityEditorLayer*>(layer)->m_fields->m_session.get() : nullptr;
}

class $modify(GravityEditorUI, EditorUI) {
    struct Fields {
        Ref<CCMenuItemSpriteExtra> m_rulesButton = nullptr;
        Ref<CCMenuItemSpriteExtra> m_worldButton = nullptr;
    };

    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;

        auto button = [this](char const* sprite, EditorBaseColor color, SEL_MenuHandler callback, char const* id) {
            auto icon = EditorButtonSprite::createWithSprite(sprite, 1.f, color);
            icon->setScale(0.8f);
            auto item = CCMenuItemSpriteExtra::create(icon, this, callback);
            item->setID(id);
            return item;
        };
        m_fields->m_rulesButton = button(
            "rules.png"_spr, EditorBaseColor::Green, menu_selector(GravityEditorUI::onGravityRules), "rules-button"_spr
        );
        m_fields->m_worldButton = button(
            "world.png"_spr, EditorBaseColor::Cyan, menu_selector(GravityEditorUI::onGravityWorld), "world-button"_spr
        );

        auto menu = this->getChildByID("undo-menu");
        if (!menu) {
            log::warn("No undo-menu, giving the gravity buttons a menu of their own");
            auto size = CCDirector::get()->getWinSize();
            menu = CCMenu::create();
            menu->setContentSize({100.f, 40.f});
            menu->setPosition({size.width / 2.f - 100.f, size.height - 25.f});
            menu->setLayout(RowLayout::create());
            this->addChild(menu, 10);
        }
        menu->addChild(m_fields->m_rulesButton);
        menu->addChild(m_fields->m_worldButton);
        menu->updateLayout();

        this->schedule(schedule_selector(GravityEditorUI::refreshGravity), 0.2f);
        return true;
    }

    void showUI(bool show) {
        EditorUI::showUI(show);
        // Called by EditorUI::init too, before the buttons exist.
        if (m_fields->m_rulesButton) {
            m_fields->m_rulesButton->setVisible(show);
            m_fields->m_worldButton->setVisible(show);
        }
    }

    void refreshGravity(float) {
        auto session = Session::get();
        if (!session) return;
        bool playing = m_editorLayer->m_playbackMode != PlaybackMode::Not;
        session->drawOutlines(
            !playing && !session->previewing() && Mod::get()->getSettingValue<bool>("show-outlines")
        );
    }

    bool isGravityReady() {
        return Session::get() && m_editorLayer->m_playbackMode == PlaybackMode::Not;
    }

    void onGravityRules(CCObject*) {
        if (!this->isGravityReady()) return;
        auto selected = this->getSelectedObjects();
        if (!selected || selected->count() == 0) {
            Notification::create("Select some objects first", NotificationIcon::Info)->show();
            return;
        }
        openRules(selected);
    }

    void onGravityWorld(CCObject*) {
        if (this->isGravityReady()) openWorld();
    }
};
