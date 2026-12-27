#pragma once

#include "../core/Gravity.hpp"

#include <Geode/Geode.hpp>

#include <optional>
#include <unordered_map>
#include <vector>

// Everything GD Gravity knows about the level open in the editor.
class Session {
public:
    static Session* get(); // null outside the editor
    explicit Session(LevelEditorLayer* layer) : m_layer(layer) {}

    gravity::World world;

    std::optional<gravity::Rules> rulesOf(GameObject* object) const;
    void setRules(GameObject* object, gravity::Rules const& rules);
    void clearRules(GameObject* object);
    int nextGlue() const;

    void load(std::string const& text);
    std::string save() const;

    struct Counts {
        int falling = 0, solid = 0, other = 0;
    };
    Counts count() const;

    // A simulated body, ready to be played back or baked.
    struct Motion {
        std::vector<geode::Ref<GameObject>> objects;
        geode::Ref<GameObject> pivot = nullptr;
        std::vector<gravity::Key> keys;
        float top = 0.f, left = 0.f;
    };
    std::vector<Motion> simulate() const; // only bodies that actually move

    struct BakeResult {
        int bodies = 0, keyframes = 0, full = 0; // full: skipped, an object had no room for a group
        int spawnGroup = 0;
    };
    BakeResult bake();
    int removeBake(); // returns how many objects were removed

    // Preview moves the real objects, and must always put them back.
    void startPreview(std::vector<Motion> motions);
    void showPreview(float time);
    void stopPreview();
    bool previewing() const { return !m_posed.empty(); }

    // Runs fn with every object where the level says it belongs.
    template <class Fn>
    auto withoutPreview(Fn&& fn) {
        this->restorePoses();
        auto result = fn();
        if (this->previewing()) this->showPreview(m_previewTime);
        return result;
    }

    void drawOutlines(bool visible);

private:
    struct Entry {
        geode::Ref<GameObject> object;
        gravity::Rules rules;
    };
    struct Pose {
        geode::Ref<GameObject> object;
        cocos2d::CCPoint position, pivot;
        float rotationX, rotationY;
        size_t motion;
    };

    LevelEditorLayer* m_layer;
    // Deleted objects stay in here so that undoing the deletion brings the rules back too.
    std::unordered_map<GameObject*, Entry> m_entries;
    std::vector<gravity::SavedBake> m_bakes;
    std::vector<Motion> m_motions;
    std::vector<Pose> m_posed;
    float m_previewTime = 0.f;
    geode::Ref<cocos2d::CCDrawNode> m_outlines = nullptr;
    geode::Ref<cocos2d::CCDrawNode> m_paths = nullptr;

    std::vector<Entry const*> present() const; // entries whose object is still in the level
    std::optional<gravity::Rules> scenery(GameObject* object) const;
    void restorePoses();
    void addCanvas(geode::Ref<cocos2d::CCDrawNode>& node);
};

// The rules text travels inside the level's own save data.
std::string storedRules(GJGameLevel* level);
void storeRules(GJGameLevel* level, std::string const& text);

void openRules(cocos2d::CCArray* objects);
void openWorld();
void openPreview(std::vector<Session::Motion> motions);
