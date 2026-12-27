#include "Session.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

using namespace geode::prelude;
using namespace gravity;

namespace {
    constexpr int kKeyframeID = 3032;
    constexpr int kAnimationTriggerID = 3033;

    float gameEase(float t, int easing, float rate) {
        return GameToolbox::getEasedValue(t, easing, rate);
    }

    // Blocks and slopes collide with their real hitbox. Everything else uses what it looks like,
    // because hitboxes of things like spikes are far smaller than their sprites.
    Shape shapeOf(GameObject* object, bool round) {
        auto type = object->m_objectType;
        bool usesHitbox = type != GameObjectType::Decoration && type != GameObjectType::Hazard
            && type != GameObjectType::AnimatedHazard && object->m_width > 0.f && object->m_height > 0.f;

        Shape shape;
        shape.rotation = object->getRotationX();
        shape.flipX = object->isFlipX();
        shape.flipY = object->isFlipY();
        shape.x = object->getPositionX();
        shape.y = object->getPositionY();

        if (usesHitbox) {
            shape.width = object->m_width * std::abs(object->m_scaleX);
            shape.height = object->m_height * std::abs(object->m_scaleY);
            // Some hitboxes are off centre. The bounds of a turned box share its centre.
            auto rect = object->getObjectRect();
            float dx = rect.getMidX() - shape.x, dy = rect.getMidY() - shape.y;
            if (std::hypot(dx, dy) < std::max(shape.width, shape.height)) {
                shape.x += dx;
                shape.y += dy;
            }
        }
        else {
            auto size = object->getContentSize();
            shape.width = size.width * std::abs(object->getScaleX());
            shape.height = size.height * std::abs(object->getScaleY());
            if (shape.width < 1.f || shape.height < 1.f) shape.width = shape.height = kBlock;
        }

        if (type == GameObjectType::Slope) shape.kind = ShapeKind::Slope;
        else if (round || object->m_objectRadius > 0.f) shape.kind = ShapeKind::Circle;
        return shape;
    }

    // The editor draws objects higher up than level strings say. Asking an object is safer than
    // assuming by how much.
    float saveOffsetY(GameObject* object, LevelEditorLayer* layer) {
        auto parts = utils::string::split(object->getSaveString(layer), ",");
        for (size_t i = 0; i + 1 < parts.size(); i += 2) {
            if (parts[i] == "3") {
                if (auto y = utils::numFromString<float>(parts[i + 1])) return object->getPositionY() - y.unwrap();
            }
        }
        log::warn("Couldn't read an object's saved position, assuming the usual offset");
        return 90.f;
    }

    ccColor4F colorOf(Role role, float alpha) {
        switch (role) {
            case Role::Falls: return {0.35f, 1.f, 0.6f, alpha};
            case Role::Solid: return {0.4f, 0.6f, 1.f, alpha};
            case Role::Ghost: return {0.7f, 0.7f, 0.7f, alpha};
            default: return {1.f, 0.85f, 0.25f, alpha};
        }
    }

    void drawArrow(CCDrawNode* canvas, CCPoint from, float degrees, float length, ccColor4F const& color) {
        auto point = [](CCPoint at, float angle, float reach) {
            float a = CC_DEGREES_TO_RADIANS(angle);
            return at + ccp(std::cos(a) * reach, std::sin(a) * reach);
        };
        auto tip = point(from, degrees, length);
        canvas->drawSegment(from, tip, 0.8f, color);
        canvas->drawSegment(tip, point(tip, degrees + 150.f, 7.f), 0.8f, color);
        canvas->drawSegment(tip, point(tip, degrees - 150.f, 7.f), 0.8f, color);
    }
}

std::optional<Rules> Session::rulesOf(GameObject* object) const {
    auto it = m_entries.find(object);
    if (it == m_entries.end()) return std::nullopt;
    return it->second.rules;
}

void Session::setRules(GameObject* object, Rules const& rules) {
    m_entries.insert_or_assign(object, Entry{object, rules});
}

void Session::clearRules(GameObject* object) {
    m_entries.erase(object);
}

int Session::nextGlue() const {
    int highest = 0;
    for (auto const& [_, entry] : m_entries) highest = std::max(highest, entry.rules.glue);
    return highest + 1;
}

std::vector<Session::Entry const*> Session::present() const {
    std::vector<Entry const*> result;
    if (m_entries.empty()) return result;
    for (auto object : CCArrayExt<GameObject*>(m_layer->m_objects)) {
        if (auto it = m_entries.find(object); it != m_entries.end()) result.push_back(&it->second);
    }
    return result;
}

Session::Counts Session::count() const {
    Counts counts;
    for (auto entry : this->present()) {
        switch (entry->rules.role) {
            case Role::Falls: counts.falling++; break;
            case Role::Solid: counts.solid++; break;
            default: counts.other++;
        }
    }
    return counts;
}

void Session::load(std::string const& text) {
    auto data = deserialize(text);
    world = data.world;
    m_bakes = data.bakes;
    if (data.rules.empty()) return;

    std::unordered_multimap<int, SavedRule const*> byID;
    for (auto const& saved : data.rules) byID.emplace(saved.objectID, &saved);
    for (auto object : CCArrayExt<GameObject*>(m_layer->m_objects)) {
        auto [from, to] = byID.equal_range(object->m_objectID);
        for (auto it = from; it != to; ++it) {
            auto const& saved = *it->second;
            if (std::abs(object->getPositionX() - saved.x) < 0.1f && std::abs(object->getPositionY() - saved.y) < 0.1f) {
                this->setRules(object, saved.rules);
                // Each saved rule belongs to one object, even if several are stacked up.
                byID.erase(it);
                break;
            }
        }
    }
    if (!byID.empty()) log::warn("{} gravity rules no longer match an object", byID.size());
}

std::string Session::save() const {
    auto entries = this->present();
    if (entries.empty() && m_bakes.empty() && world == World{}) return "";
    SaveData data{world, {}, m_bakes};
    for (auto entry : entries) {
        auto object = entry->object.data();
        data.rules.push_back({object->m_objectID, object->getPositionX(), object->getPositionY(), entry->rules});
    }
    return serialize(data);
}

// How an object without rules of its own takes part, if at all.
std::optional<Rules> Session::scenery(GameObject* object) const {
    if (object->m_isNoTouch) return std::nullopt;
    auto pad = [&](float blocksHigh) {
        return Rules{.role = Role::Pad, .speed = std::sqrt(2.f * std::max(std::abs(world.gravity), 10.f) * blocksHigh)};
    };
    switch (object->m_objectType) {
        case GameObjectType::Solid:
        case GameObjectType::Slope:
        case GameObjectType::Breakable: return Rules{.role = Role::Solid, .bounce = 0.f};
        case GameObjectType::YellowJumpPad: return pad(4.f);
        case GameObjectType::PinkJumpPad: return pad(2.f);
        case GameObjectType::RedJumpPad: return pad(6.5f);
        case GameObjectType::GravityPad:
        case GameObjectType::GravityTogglePortal: return Rules{.role = Role::FlipToggle};
        case GameObjectType::InverseGravityPortal: return Rules{.role = Role::FlipUp};
        case GameObjectType::NormalGravityPortal: return Rules{.role = Role::FlipDown};
        default: return std::nullopt;
    }
}

std::vector<Session::Motion> Session::simulate() const {
    std::vector<Thing> things;
    std::vector<GameObject*> objects;
    for (auto object : CCArrayExt<GameObject*>(m_layer->m_objects)) {
        auto rules = this->rulesOf(object);
        if (!rules) rules = this->scenery(object);
        if (!rules || rules->role == Role::Ghost) continue;
        things.push_back({shapeOf(object, rules->round), *rules, object->getPositionX(), object->getPositionY()});
        objects.push_back(object);
    }

    std::vector<Motion> motions;
    for (auto const& track : gravity::simulate(things, world)) {
        if (!track.moved(world.tolerance)) continue;
        Motion motion;
        motion.pivot = objects[track.pivot];
        motion.keys = fitKeyframes(track, world.tolerance, gameEase);
        motion.left = things[track.pivot].x - track.radius;
        motion.top = things[track.pivot].y + track.radius;
        for (int i : track.things) motion.objects.push_back(objects[i]);
        motions.push_back(std::move(motion));
    }
    return motions;
}

int Session::removeBake() {
    auto doomed = CCArray::create();
    for (auto object : CCArrayExt<GameObject*>(m_layer->m_objects)) {
        for (auto const& bake : m_bakes) {
            bool isKeyframe = object->m_objectID == kKeyframeID && object->belongsToGroup(bake.keyframeGroup);
            auto trigger = object->m_objectID == kAnimationTriggerID ? typeinfo_cast<EffectGameObject*>(object) : nullptr;
            if (isKeyframe || (trigger && trigger->m_animationID == bake.keyframeGroup)) {
                doomed->addObject(object);
                break;
            }
        }
    }
    m_bakes.clear();
    if (doomed->count() == 0) return 0;

    // Selected objects must not disappear from under the editor.
    m_layer->m_editorUI->deselectAll();
    m_layer->addToUndoList(UndoObject::createWithArray(doomed, UndoCommand::DeleteMulti), false);
    for (auto object : CCArrayExt<GameObject*>(doomed)) m_layer->removeObject(object, true);
    m_layer->updateKeyframeObjects();
    m_layer->m_editorUI->updateButtons();
    return static_cast<int>(doomed->count());
}

Session::BakeResult Session::bake() {
    BakeResult result;
    auto motions = this->simulate();
    auto oldBakes = m_bakes;
    this->removeBake();
    if (motions.empty()) return result;

    std::unordered_set<int> taken;
    auto freeGroup = [&] {
        int id = m_layer->getNextFreeGroupID(taken);
        taken.insert(id);
        return id;
    };
    // Re-baking the same objects reuses their group, so they don't collect a new one every time.
    auto reusableGroup = [&](Motion const& motion) {
        for (auto const& old : oldBakes) {
            auto group = m_layer->getGroup(old.targetGroup);
            if (!group || group->count() != motion.objects.size() || taken.contains(old.targetGroup)) continue;
            bool all = std::all_of(motion.objects.begin(), motion.objects.end(), [&](auto const& object) {
                return object->belongsToGroup(old.targetGroup);
            });
            if (all) return old.targetGroup;
        }
        return 0;
    };

    // Keyframes get an editor layer to themselves so they don't bury the level.
    std::unordered_set<int> layers;
    for (auto object : CCArrayExt<GameObject*>(m_layer->m_objects)) {
        layers.insert(object->m_editorLayer);
        layers.insert(object->m_editorLayer2);
    }
    int editorLayer = 1;
    while (layers.contains(editorLayer)) editorLayer++;

    float const offsetY = saveOffsetY(motions.front().pivot, m_layer);
    if (world.spawnTriggered) result.spawnGroup = freeGroup();

    float left = motions.front().left;
    float top = motions.front().top;
    for (auto const& motion : motions) {
        left = std::min(left, motion.left);
        top = std::max(top, motion.top);
    }

    std::string level;
    size_t expected = 0;
    std::vector<int> animations;
    for (auto const& motion : motions) {
        int target = reusableGroup(motion);
        if (target == 0) {
            target = freeGroup();
            for (auto const& object : motion.objects) m_layer->addObjectToGroup(object, target);
        }
        taken.insert(target);
        bool fits = std::all_of(motion.objects.begin(), motion.objects.end(), [&](auto const& object) {
            return object->belongsToGroup(target);
        });
        if (!fits) {
            result.full++;
            continue;
        }
        // Rotation happens around the group parent.
        if (m_layer->getGroupParent(target) != motion.pivot) m_layer->setGroupParent(motion.pivot, target);

        KeyframeIDs ids{
            .animation = m_layer->createNewKeyframeAnim()->getTag(),
            .targetGroup = target,
            .keyframeGroup = freeGroup(),
            .editorLayer = editorLayer,
            .spawnGroup = result.spawnGroup,
        };
        level += keyframeString(motion.keys, ids, offsetY);
        // Triggers go in a tidy grid just left of the action.
        float x = std::max(left - 60.f - 30.f * static_cast<float>(result.bodies / 10), 15.f);
        float y = top + 30.f * static_cast<float>(result.bodies % 10);
        level += triggerString(ids, x, y, offsetY);

        expected += motion.keys.size() + 1;
        animations.push_back(ids.animation);
        m_bakes.push_back({target, ids.keyframeGroup});
        result.bodies++;
        result.keyframes += static_cast<int>(motion.keys.size());
    }
    if (level.empty()) return result;

    auto created = m_layer->createObjectsFromString(level, true, true);
    if (!created || created->count() != expected) {
        log::error("Expected {} baked objects, got {}", expected, created ? created->count() : 0);
    }
    if (!created) return result;

    m_layer->addToUndoList(UndoObject::createWithArray(created, UndoCommand::Paste), false);
    for (int animation : animations) m_layer->updateKeyframeOrder(animation);
    m_layer->updateKeyframeObjects();

    auto triggers = CCArray::create();
    for (auto object : CCArrayExt<GameObject*>(created)) {
        if (object->m_objectID == kAnimationTriggerID) triggers->addObject(object);
    }
    // Leave the triggers selected, ready to be moved to wherever the action should start.
    auto ui = m_layer->m_editorUI;
    ui->deselectAll();
    ui->selectObjects(triggers, true);
    ui->updateButtons();
    return result;
}

void Session::addCanvas(Ref<CCDrawNode>& node) {
    if (node) return;
    node = CCDrawNode::create();
    // CCDrawNode defaults to additive blending, which vanishes on bright backgrounds.
    node->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
    m_layer->m_objectLayer->addChild(node, 10000);
}

void Session::startPreview(std::vector<Motion> motions) {
    this->stopPreview();
    m_motions = std::move(motions);
    this->addCanvas(m_paths);
    m_paths->clear();
    for (size_t i = 0; i < m_motions.size(); i++) {
        auto const& motion = m_motions[i];
        auto color = colorOf(Role::Falls, 0.6f);
        for (size_t k = 0; k + 1 < motion.keys.size(); k++) {
            m_paths->drawSegment(
                {motion.keys[k].x, motion.keys[k].y}, {motion.keys[k + 1].x, motion.keys[k + 1].y}, 0.5f, color
            );
        }
        for (auto const& object : motion.objects) {
            m_posed.push_back({
                object, object->getPosition(), motion.pivot->getPosition(),
                object->getRotationX(), object->getRotationY(), i
            });
        }
    }
    this->showPreview(0.f);
}

void Session::showPreview(float time) {
    m_previewTime = time;
    for (auto const& pose : m_posed) {
        auto now = poseOf(
            sampleKeys(m_motions[pose.motion].keys, time, gameEase),
            pose.pivot.x, pose.pivot.y, pose.position.x, pose.position.y
        );
        pose.object->setPosition({now.x, now.y});
        pose.object->setRotationX(pose.rotationX + now.rotation);
        pose.object->setRotationY(pose.rotationY + now.rotation);
    }
}

void Session::restorePoses() {
    for (auto const& pose : m_posed) {
        pose.object->setPosition(pose.position);
        pose.object->setRotationX(pose.rotationX);
        pose.object->setRotationY(pose.rotationY);
    }
}

void Session::stopPreview() {
    this->restorePoses();
    m_posed.clear();
    m_motions.clear();
    if (m_paths) m_paths->clear();
}

void Session::drawOutlines(bool visible) {
    if (!visible || m_entries.empty()) {
        if (m_outlines) m_outlines->clear();
        return;
    }
    this->addCanvas(m_outlines);
    m_outlines->clear();
    for (auto entry : this->present()) {
        auto const& rules = entry->rules;
        auto shape = shapeOf(entry->object, rules.round);
        auto corners = outline(shape);
        auto color = colorOf(rules.role, 0.9f);
        for (size_t i = 0; i < corners.size(); i++) {
            auto const& a = corners[i];
            auto const& b = corners[(i + 1) % corners.size()];
            m_outlines->drawSegment({a.x, a.y}, {b.x, b.y}, 0.6f, color);
        }
        bool moves = rules.role == Role::Falls || rules.role == Role::Solid;
        if (moves && rules.speed != 0.f) {
            float length = std::clamp(rules.speed * 3.f, -90.f, 90.f);
            drawArrow(m_outlines, {shape.x, shape.y}, rules.direction, length, color);
        }
    }
}
