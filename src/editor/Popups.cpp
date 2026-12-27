#include "Session.hpp"

#include <Geode/ui/Popup.hpp>
#include <Geode/ui/SliderNode.hpp>
#include <Geode/ui/TextInput.hpp>

#include <algorithm>
#include <cmath>

using namespace geode::prelude;
using namespace gravity;

namespace {
    std::string plural(int count, std::string const& noun) {
        return fmt::format("{} {}{}", count, noun, count == 1 ? "" : "s");
    }

    CCMenuItemSpriteExtra* makeButton(
        std::string const& text, float scale, std::function<void()> callback, char const* texture = "GJ_button_01.png"
    ) {
        auto sprite = ButtonSprite::create(text.c_str(), "bigFont.fnt", texture);
        sprite->setScale(scale);
        return CCMenuItemExt::createSpriteExtra(sprite, [callback = std::move(callback)](CCMenuItemSpriteExtra*) {
            callback();
        });
    }

    CCMenu* makeRow(CCNode* parent, CCPoint position, float width, float gap = 6.f) {
        auto menu = CCMenu::create();
        menu->setContentSize({width, 30.f});
        menu->setLayout(RowLayout::create()->setGap(gap));
        menu->setAnchorPoint({0.5f, 0.5f});
        menu->ignoreAnchorPointForPosition(false);
        menu->setPosition(position);
        parent->addChild(menu);
        return menu;
    }

    // A labelled number box that writes straight into value.
    CCNode* makeNumber(std::string const& name, float value, float min, float max, std::function<void(float)> onChange) {
        auto node = CCNode::create();
        node->setContentSize({68.f, 40.f});
        node->setAnchorPoint({0.5f, 0.5f});

        auto label = CCLabelBMFont::create(name.c_str(), "goldFont.fnt");
        label->limitLabelWidth(66.f, 0.45f, 0.2f);
        label->setPosition({34.f, 34.f});
        node->addChild(label);

        auto input = TextInput::create(66.f, "0");
        input->setCommonFilter(CommonFilter::Float);
        input->setNumericMode(true);
        input->setMaxCharCount(7);
        input->setScale(0.8f);
        input->setString(fmt::format("{:g}", std::round(value * 1000.f) / 1000.f));
        input->setPosition({34.f, 14.f});
        input->setCallback([=](std::string const& text) {
            // An empty or half-typed box ("-", "1.") keeps the last sensible value.
            if (auto number = numFromString<float>(text)) onChange(std::clamp(number.unwrap(), min, max));
        });
        node->addChild(input);
        return node;
    }

    CCNode* makeToggle(std::string const& name, bool on, std::function<void(bool)> onChange) {
        auto menu = CCMenu::create();
        menu->setContentSize({96.f, 24.f});
        menu->setAnchorPoint({0.5f, 0.5f});
        menu->ignoreAnchorPointForPosition(false);

        auto toggle = CCMenuItemExt::createTogglerWithStandardSprites(0.55f, [=](CCMenuItemToggler* sender) {
            // Togglers report the state from before the click.
            onChange(!sender->isToggled());
        });
        toggle->toggle(on);
        toggle->setPosition({12.f, 12.f});
        menu->addChild(toggle);

        auto label = CCLabelBMFont::create(name.c_str(), "bigFont.fnt");
        label->setAnchorPoint({0.f, 0.5f});
        label->limitLabelWidth(70.f, 0.35f, 0.15f);
        label->setPosition({25.f, 12.f});
        menu->addChild(label);
        return menu;
    }

    struct Preset {
        char const* name;
        float friction, bounce, weight, drag;
    };
    constexpr Preset kPresets[] = {
        {"Normal", 0.5f, 0.2f, 1.f, 0.f},
        {"Ice", 0.02f, 0.05f, 1.f, 0.f},
        {"Rubber", 0.9f, 0.8f, 0.8f, 0.f},
        {"Metal", 0.4f, 0.05f, 5.f, 0.f},
        {"Feather", 0.5f, 0.05f, 0.1f, 3.f},
    };

    struct RoleTab {
        Role role;
        char const* name;
        char const* about;
    };
    constexpr RoleTab kRoles[] = {
        {Role::Falls, "Falls", "Moves with gravity and hits things."},
        {Role::Solid, "Solid", "Stays put. Things land on it. Give it a speed to make a conveyor."},
        {Role::Pad, "Pad", "Launches whatever touches it, in the direction it points."},
        {Role::Ghost, "Ignore", "Everything passes through it."},
    };
}

class RulesPopup : public Popup {
public:
    static RulesPopup* create(CCArray* objects) {
        auto ret = new RulesPopup();
        if (ret->init(objects)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

protected:
    std::vector<Ref<GameObject>> m_objects;
    Rules m_rules;
    bool m_glued = false;
    int m_glue = 0; // glue ID the whole selection already shares
    CCNode* m_page = nullptr;

    bool init(CCArray* objects) {
        if (!Popup::init(400.f, 270.f)) return false;
        auto session = Session::get();

        for (auto object : CCArrayExt<GameObject*>(objects)) m_objects.push_back(object);
        if (auto rules = session->rulesOf(m_objects.front())) m_rules = *rules;
        m_glue = m_rules.glue;
        for (auto const& object : m_objects) {
            auto rules = session->rulesOf(object);
            if (!rules || rules->glue != m_glue) m_glue = 0;
        }
        m_glued = m_glue != 0;

        this->setTitle(fmt::format("Gravity: {}", plural(static_cast<int>(m_objects.size()), "object")));
        this->rebuild();

        auto actions = makeRow(m_mainLayer, {200.f, 25.f}, 360.f, 12.f);
        actions->addChild(makeButton("Apply", 0.7f, [this] { this->apply(); }));
        actions->addChild(makeButton("Clear", 0.7f, [this] {
            for (auto const& object : m_objects) Session::get()->clearRules(object);
            this->onClose(nullptr);
        }, "GJ_button_06.png"));
        actions->updateLayout();
        return true;
    }

    void addNumbers(float y, std::vector<CCNode*> const& numbers) {
        float x = 200.f - 74.f * static_cast<float>(numbers.size() - 1) / 2.f;
        for (auto number : numbers) {
            number->setPosition({x, y});
            m_page->addChild(number);
            x += 74.f;
        }
    }

    CCNode* number(char const* name, float Rules::*field, float min, float max) {
        return makeNumber(name, m_rules.*field, min, max, [this, field](float value) { m_rules.*field = value; });
    }

    void rebuild() {
        if (m_page) m_page->removeFromParent();
        m_page = CCNode::create();
        m_mainLayer->addChild(m_page);

        auto tabs = makeRow(m_page, {200.f, 217.f}, 380.f);
        for (auto const& tab : kRoles) {
            tabs->addChild(makeButton(tab.name, 0.55f, [this, role = tab.role] {
                // Rebuilding deletes the button being clicked, so let the click finish first.
                Loader::get()->queueInMainThread([self = Ref(this), role] {
                    self->m_rules.role = role;
                    self->rebuild();
                });
            }, tab.role == m_rules.role ? "GJ_button_02.png" : "GJ_button_04.png"));
        }
        tabs->updateLayout();

        for (auto const& tab : kRoles) {
            if (tab.role != m_rules.role) continue;
            auto about = CCLabelBMFont::create(tab.about, "chatFont.fnt");
            about->limitLabelWidth(370.f, 0.6f, 0.3f);
            about->setPosition({200.f, 194.f});
            m_page->addChild(about);
        }

        if (m_rules.role == Role::Falls) {
            this->addNumbers(165.f, {
                this->number("Speed", &Rules::speed, -200.f, 200.f),
                this->number("Direction", &Rules::direction, -360.f, 360.f),
                this->number("Spin", &Rules::spin, -3000.f, 3000.f),
                this->number("Jump", &Rules::hopSpeed, 0.f, 200.f),
                this->number("Jump Every", &Rules::hopDelay, 0.f, 60.f),
            });
            this->addNumbers(122.f, {
                this->number("Gravity x", &Rules::gravityScale, -20.f, 20.f),
                this->number("Friction", &Rules::friction, 0.f, 10.f),
                this->number("Bounce", &Rules::bounce, 0.f, 1.f),
                this->number("Weight", &Rules::weight, 0.01f, 1000.f),
                this->number("Air Drag", &Rules::drag, 0.f, 50.f),
            });
        }
        else if (m_rules.role == Role::Solid) {
            this->addNumbers(150.f, {
                this->number("Speed", &Rules::speed, -200.f, 200.f),
                this->number("Direction", &Rules::direction, -360.f, 360.f),
                this->number("Friction", &Rules::friction, 0.f, 10.f),
                this->number("Bounce", &Rules::bounce, 0.f, 1.f),
            });
        }
        else if (m_rules.role == Role::Pad) {
            this->addNumbers(150.f, {this->number("Launch", &Rules::speed, 0.f, 200.f)});
        }

        if (m_rules.role == Role::Falls || m_rules.role == Role::Solid) {
            auto presets = makeRow(m_page, {200.f, 84.f}, 380.f, 5.f);
            for (auto const& preset : kPresets) {
                presets->addChild(makeButton(preset.name, 0.42f, [this, &preset] {
                    Loader::get()->queueInMainThread([self = Ref(this), &preset] {
                        self->m_rules.friction = preset.friction;
                        self->m_rules.bounce = preset.bounce;
                        self->m_rules.weight = preset.weight;
                        self->m_rules.drag = preset.drag;
                        self->rebuild();
                    });
                }, "GJ_button_05.png"));
            }
            presets->updateLayout();

            std::vector<CCNode*> toggles{
                makeToggle("Round", m_rules.round, [this](bool on) { m_rules.round = on; })
            };
            if (m_rules.role == Role::Falls) {
                toggles.push_back(makeToggle("No Spin", m_rules.noSpin, [this](bool on) { m_rules.noSpin = on; }));
                toggles.push_back(makeToggle("Glue Together", m_glued, [this](bool on) { m_glued = on; }));
            }
            float x = 200.f - 110.f * static_cast<float>(toggles.size() - 1) / 2.f;
            for (auto toggle : toggles) {
                toggle->setPosition({x, 56.f});
                m_page->addChild(toggle);
                x += 110.f;
            }
        }
        handleTouchPriority(this);
    }

    void apply() {
        auto session = Session::get();
        bool glue = m_glued && m_rules.role == Role::Falls;
        m_rules.glue = !glue ? 0 : m_glue ? m_glue : session->nextGlue();
        for (auto const& object : m_objects) session->setRules(object, m_rules);
        this->onClose(nullptr);
    }
};

class WorldPopup : public Popup {
public:
    static WorldPopup* create() {
        auto ret = new WorldPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

protected:
    bool init() {
        if (!Popup::init(340.f, 220.f)) return false;
        this->setTitle("GD Gravity");
        auto session = Session::get();
        auto& world = session->world;

        auto counts = session->count();
        auto summary = CCLabelBMFont::create(
            counts.falling
                ? fmt::format("{} falling. Blocks, slopes, pads and gravity portals join in by themselves.", counts.falling).c_str()
                : "Nothing falls yet. Select objects and press the green gravity button.",
            "chatFont.fnt"
        );
        summary->limitLabelWidth(320.f, 0.6f, 0.3f);
        summary->setPosition({170.f, 178.f});
        m_mainLayer->addChild(summary);

        auto numbers = {
            makeNumber("Gravity", world.gravity, 0.f, 500.f, [](float v) { Session::get()->world.gravity = v; }),
            makeNumber("Direction", world.direction, -360.f, 360.f, [](float v) { Session::get()->world.direction = v; }),
            makeNumber("Seconds", world.seconds, 0.1f, 60.f, [](float v) { Session::get()->world.seconds = v; }),
            // In GD units: how far a keyframe path may stray from the real motion.
            makeNumber("Max Error", world.tolerance, 0.1f, 10.f, [](float v) { Session::get()->world.tolerance = v; }),
        };
        float x = 170.f - 74.f * 1.5f;
        for (auto number : numbers) {
            number->setPosition({x, 143.f});
            m_mainLayer->addChild(number);
            x += 74.f;
        }

        auto ground = makeToggle("Ground", world.ground, [](bool on) { Session::get()->world.ground = on; });
        ground->setPosition({115.f, 100.f});
        m_mainLayer->addChild(ground);
        auto spawn = makeToggle("Spawn Trigger", world.spawnTriggered, [](bool on) {
            Session::get()->world.spawnTriggered = on;
        });
        spawn->setPosition({225.f, 100.f});
        m_mainLayer->addChild(spawn);

        auto main = makeRow(m_mainLayer, {170.f, 65.f}, 320.f, 10.f);
        main->addChild(makeButton("Watch", 0.75f, [this] { this->onWatch(); }, "GJ_button_02.png"));
        main->addChild(makeButton("Bake", 0.75f, [this] { this->onBake(); }));
        main->updateLayout();

        auto extra = makeRow(m_mainLayer, {170.f, 27.f}, 320.f, 10.f);
        extra->addChild(makeButton("Remove Bake", 0.45f, [this] {
            int removed = Session::get()->removeBake();
            Notification::create(
                removed ? fmt::format("Removed {}", plural(removed, "object")) : std::string("There is no bake to remove"),
                removed ? NotificationIcon::Success : NotificationIcon::Info
            )->show();
            if (removed) this->onClose(nullptr);
        }, "GJ_button_06.png"));
        extra->addChild(makeButton("Help", 0.45f, [] {
            FLAlertLayer::create(
                nullptr, "GD Gravity",
                "<cg>1.</c> Select objects and press the <cg>green</c> button to give them rules.\n"
                "<cg>2.</c> Press <cy>Watch</c> to see what happens.\n"
                "<cg>3.</c> Press <cy>Bake</c> to turn it into <cl>keyframes</c>, which work without this mod.\n\n"
                "Speeds are in <cy>blocks per second</c>. Directions are in degrees: "
                "<cy>0</c> right, <cy>90</c> up, <cy>180</c> left, <cy>270</c> down.\n"
                "A higher <cy>Max Error</c> means fewer keyframes.",
                "OK", nullptr, 380.f
            )->show();
        }, "GJ_button_05.png"));
        extra->updateLayout();
        return true;
    }

    void onWatch() {
        auto motions = Session::get()->simulate();
        if (motions.empty()) return this->nothingMoved();
        this->onClose(nullptr);
        openPreview(std::move(motions));
    }

    void onBake() {
        auto result = Session::get()->bake();
        if (result.bodies == 0 && result.full == 0) return this->nothingMoved();

        auto text = fmt::format(
            "<cg>{}</c> turned into <cy>{}</c>.\n\nThe animation triggers are selected. "
            "Move them to where the motion should start.",
            plural(result.bodies, "moving thing"), plural(result.keyframes, "keyframe")
        );
        if (result.spawnGroup) text += fmt::format("\nSpawn group <cy>{}</c> starts them all.", result.spawnGroup);
        if (result.full) {
            text += fmt::format(
                "\n\n<cr>Skipped {}:</c> an object already has 10 groups and has no room for another.", result.full
            );
        }
        this->onClose(nullptr);
        FLAlertLayer::create(nullptr, "Baked", text, "OK", nullptr, 340.f)->show();
    }

    void nothingMoved() {
        Notification::create(
            Session::get()->count().falling ? "Nothing moved. Is everything already resting?" : "Give some objects gravity first",
            NotificationIcon::Info
        )->show();
    }
};

class PreviewPopup : public Popup {
public:
    static PreviewPopup* create(std::vector<Session::Motion> motions) {
        auto ret = new PreviewPopup();
        if (ret->init(std::move(motions))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

protected:
    float m_time = 0.f, m_length = 0.f;
    bool m_playing = true;
    bool m_followingTime = false; // the slider is being moved by playback, not by the user
    SliderNode* m_slider = nullptr;
    CCLabelBMFont* m_clock = nullptr;

    bool init(std::vector<Session::Motion> motions) {
        if (!Popup::init(330.f, 80.f)) return false;
        // Keep the view clear: no dimming, and tucked against the bottom.
        this->setOpacity(0);
        m_noElasticity = true;
        m_mainLayer->setPositionY(m_mainLayer->getPositionY() - CCDirector::get()->getWinSize().height / 2.f + 45.f);

        int keyframes = 0;
        for (auto const& motion : motions) {
            keyframes += static_cast<int>(motion.keys.size());
            float length = 0.f;
            for (auto const& key : motion.keys) length += key.duration;
            m_length = std::max(m_length, length);
        }
        m_length = std::max(m_length, kFrameTime);

        m_slider = SliderNode::create([this](SliderNode*, float value) {
            if (m_followingTime) return;
            m_playing = false;
            this->seek(value);
        });
        m_slider->setMin(0.f);
        m_slider->setMax(m_length);
        m_slider->setScale(0.8f);
        m_slider->setAnchorPoint({0.5f, 0.5f});
        m_slider->setPosition({140.f, 56.f});
        m_mainLayer->addChild(m_slider);

        m_clock = CCLabelBMFont::create("", "bigFont.fnt");
        m_clock->setScale(0.35f);
        m_clock->setPosition({275.f, 56.f});
        m_mainLayer->addChild(m_clock);

        auto row = makeRow(m_mainLayer, {110.f, 24.f}, 200.f, 8.f);
        row->addChild(makeButton("Play", 0.55f, [this] {
            if (m_time >= m_length) m_time = 0.f;
            m_playing = true;
        }, "GJ_button_02.png"));
        row->addChild(makeButton("Pause", 0.55f, [this] { m_playing = false; }, "GJ_button_04.png"));
        row->updateLayout();

        auto info = CCLabelBMFont::create(plural(keyframes, "keyframe").c_str(), "goldFont.fnt");
        info->limitLabelWidth(100.f, 0.45f, 0.2f);
        info->setPosition({262.f, 24.f});
        m_mainLayer->addChild(info);

        Session::get()->startPreview(std::move(motions));
        this->seek(0.f);
        this->scheduleUpdate();
        return true;
    }

    void seek(float time) {
        m_time = std::clamp(time, 0.f, m_length);
        m_clock->setString(fmt::format("{:.1f} / {:.1f}", m_time, m_length).c_str());
        if (auto session = Session::get()) session->showPreview(m_time);
    }

    void update(float dt) override {
        if (!m_playing) return;
        this->seek(m_time + dt);
        m_followingTime = true;
        m_slider->setValue(m_time);
        m_followingTime = false;
        if (m_time >= m_length) m_playing = false;
    }

    // Covers every way out, not just the close button.
    void onExit() override {
        if (auto session = Session::get()) session->stopPreview();
        Popup::onExit();
    }
};

void openRules(CCArray* objects) {
    if (auto popup = RulesPopup::create(objects)) popup->show();
}

void openWorld() {
    if (auto popup = WorldPopup::create()) popup->show();
}

void openPreview(std::vector<Session::Motion> motions) {
    if (auto popup = PreviewPopup::create(std::move(motions))) popup->show();
}
