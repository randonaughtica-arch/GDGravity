#pragma once

// The game-independent half of GD Gravity: rules, physics, and turning motion into keyframes.
// Nothing in src/core includes Geode, so it all builds and runs in the tests/ project.
//
// Units: positions are GD units (30 = one block), angles are GD degrees (clockwise positive),
// speeds are blocks per second. Directions are the usual maths angle: 0 = right, 90 = up.

#include <functional>
#include <string>
#include <vector>

namespace gravity {
    constexpr float kBlock = 30.f;
    // Keyframe durations are multiples of this, so saving them with two decimals loses nothing.
    constexpr float kFrameTime = 0.01f;

    enum class Role {
        Falls = 0,     // moves with physics
        Solid = 1,     // never moves, things land on it
        Pad = 2,       // launches whatever touches it
        FlipUp = 3,    // gravity portal: things fall up afterwards
        FlipDown = 4,  // gravity portal: things fall down afterwards
        FlipToggle = 5, // reverses gravity of whatever touches it
        Ghost = 6,     // ignored completely
    };

    struct Rules {
        Role role = Role::Falls;
        float speed = 0.f;       // Falls: start speed. Solid: conveyor speed. Pad: launch speed (0 = default)
        float direction = 0.f;   // of speed; unused by pads, which launch along their own "up"
        float spin = 0.f;        // degrees per second, clockwise
        float friction = 0.5f;
        float bounce = 0.2f;     // 0 = thud, 1 = bounces forever
        float weight = 1.f;      // density multiplier
        float drag = 0.f;        // air resistance
        float gravityScale = 1.f; // 0 floats, negative falls up
        float hopSpeed = 0.f;    // jumps by itself whenever it has been grounded for hopDelay
        float hopDelay = 0.5f;
        bool noSpin = false;     // never rotates
        bool round = false;      // collides as a circle
        int glue = 0;            // things sharing a non-zero glue ID move as one body

        bool operator==(Rules const&) const = default;
    };

    enum class ShapeKind { Box, Slope, Circle };

    // A slope is a right triangle, solid at the bottom right (rising to the right) before flips.
    struct Shape {
        ShapeKind kind = ShapeKind::Box;
        float x = 0.f, y = 0.f;  // centre
        float width = kBlock, height = kBlock;
        float rotation = 0.f;
        bool flipX = false, flipY = false;
    };

    struct Point {
        float x, y;
    };
    // Corners in world space, optionally pulled in on every side.
    std::vector<Point> outline(Shape const& shape, float shrink = 0.f);

    struct Thing {
        Shape shape;
        Rules rules;
        float x = 0.f, y = 0.f;  // the object's own position, which is what keyframes move
    };

    struct World {
        float gravity = 30.f;     // blocks per second squared
        float direction = 270.f;  // 270 = down
        float seconds = 5.f;
        bool ground = true;
        float groundY = 90.f;     // the editor's floor
        float tolerance = 0.6f;   // how far keyframes may stray from the simulation, in GD units
        bool spawnTriggered = false;

        bool operator==(World const&) const = default;
    };

    // Position of the body's pivot, and how far it has turned since the start.
    struct Frame {
        float x, y, rotation;
    };

    struct Track {
        std::vector<int> things;  // indices into the simulated list
        int pivot = 0;            // the thing (index) whose position the frames follow
        float radius = 0.f;       // furthest reach from the pivot, in GD units
        std::vector<Frame> frames; // one per kFrameTime; frames[0] is the starting pose
        bool moved(float tolerance) const;
    };

    // One track per falling body, in order of the first thing in each.
    std::vector<Track> simulate(std::vector<Thing> const& things, World const& world);

    // Where thing `at` (with the pivot starting at `pivot`) sits in a given frame.
    Frame poseOf(Frame const& frame, float pivotX, float pivotY, float atX, float atY);

    // Matches GD's own easing IDs.
    enum Easing { Linear = 0, EaseIn = 2, EaseOut = 3, SineIn = 14, SineOut = 15 };
    using EaseFn = std::function<float(float t, int easing, float rate)>;
    float standardEase(float t, int easing, float rate);

    // duration and easing describe the trip from this keyframe to the next one.
    struct Key {
        float x, y, rotation;
        float duration = 0.f;
        int easing = Linear;
        float rate = 2.f;
    };

    std::vector<Key> fitKeyframes(Track const& track, float tolerance, EaseFn const& ease = standardEase);
    Frame sampleKeys(std::vector<Key> const& keys, float time, EaseFn const& ease = standardEase);

    struct KeyframeIDs {
        int animation;     // GD's internal keyframe chain ID
        int targetGroup;   // what moves
        int keyframeGroup; // how the trigger finds the chain
        int editorLayer = 0;
        int spawnGroup = 0; // non-zero makes the trigger spawn-triggered with this group
    };

    // Level-string objects. saveOffsetY is editor Y minus saved Y.
    std::string keyframeString(std::vector<Key> const& keys, KeyframeIDs const& ids, float saveOffsetY);
    std::string triggerString(KeyframeIDs const& ids, float x, float y, float saveOffsetY);

    // What gets stored with a level.
    struct SavedRule {
        int objectID;
        float x, y;
        Rules rules;
    };
    struct SavedBake {
        int targetGroup, keyframeGroup;
    };
    struct SaveData {
        World world;
        std::vector<SavedRule> rules;
        std::vector<SavedBake> bakes;
    };
    std::string serialize(SaveData const& data);
    SaveData deserialize(std::string const& text); // never throws; skips anything malformed
}
