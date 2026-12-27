#include <Gravity.hpp>

#include <cmath>
#include <cstdio>
#include <string>

using namespace gravity;

namespace {
    int failures = 0;

    void check(bool ok, std::string const& what) {
        if (!ok) failures++;
        std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    }
    void near(float got, float want, float within, std::string const& what) {
        check(
            std::abs(got - want) <= within,
            what + " (got " + std::to_string(got) + ", want " + std::to_string(want) + ")"
        );
    }

    // Row 0 sits on the ground.
    Thing block(float column, float row, Rules rules = {}) {
        float x = 15.f + column * 30.f, y = 105.f + row * 30.f;
        return {{ShapeKind::Box, x, y, 30.f, 30.f}, rules, x, y};
    }
    Rules solid() { return {.role = Role::Solid}; }
    Frame end(Track const& t) { return t.frames.back(); }
    float highest(Track const& t, size_t from = 0) {
        float best = -1e9f;
        for (size_t i = from; i < t.frames.size(); i++) best = std::max(best, t.frames[i].y);
        return best;
    }

    float worstError(Track const& track, std::vector<Key> const& keys) {
        float worst = 0.f;
        for (size_t i = 0; i < track.frames.size(); i++) {
            auto f = sampleKeys(keys, static_cast<float>(i) * kFrameTime);
            worst = std::max(worst, std::hypot(f.x - track.frames[i].x, f.y - track.frames[i].y));
        }
        return worst;
    }

    void falling() {
        auto t = simulate({block(0, 5, {.bounce = 0.f})}, {})[0];
        near(end(t).y, 105.f, 0.5f, "a block lands flush on the ground");
        near(end(t).x, 15.f, 0.5f, "a block falls straight down");
        near(end(t).rotation, 0.f, 0.5f, "a block falls without turning");
        // 5 blocks at 30 blocks/s^2 takes sqrt(10/30) = 0.577s
        near(t.frames[57].y, 105.f, 3.f, "a block falls at the right speed");
        check(t.frames.size() < 120, "frames stop once everything is still");

        auto keys = fitKeyframes(t, 0.6f);
        check(keys.size() <= 6, "a plain drop needs very few keyframes, used " + std::to_string(keys.size()));

        auto up = simulate({block(0, 5, {.gravityScale = -1.f})}, {.seconds = 1.f})[0];
        check(end(up).y > 600.f, "negative gravity falls up");
        auto side = simulate({block(0, 5)}, {.direction = 0.f, .seconds = 1.f})[0];
        near(end(side).x, 15.f + 15.f * 30.f, 8.f, "gravity can point sideways");
        near(end(side).y, 255.f, 0.5f, "sideways gravity does not fall");
        auto still = simulate({block(0, 0)}, {})[0];
        check(!still.moved(0.6f), "a block already on the ground does not move");
    }

    void bouncing() {
        auto dead = simulate({block(0, 5, {.bounce = 0.f})}, {})[0];
        auto lively = simulate({block(0, 5, {.bounce = 0.8f})}, {})[0];
        near(highest(dead, 58), 105.f, 2.f, "no bounce means no bounce");
        near(highest(lively, 65), 105.f + 150.f * 0.64f, 12.f, "bounce 0.8 returns to 64% of the height");
    }

    void skidding() {
        auto run = [](float friction) {
            return end(simulate({block(0, 0, {.speed = 10.f, .friction = friction, .noSpin = true})}, {})[0]).x;
        };
        // v^2 / (2 * mu * g) with Box2D's sqrt(0.5 * 0.5) = 0.5 mix: 100 / 30 = 3.33 blocks
        near(run(0.5f), 15.f + 100.f, 6.f, "friction stops a skid at the right distance");
        check(run(0.05f) > run(0.5f) + 100.f, "less friction skids further");
        near(run(0.f), 15.f + 1500.f, 15.f, "no friction never stops");

        // The same skid over separate blocks must not trip on the seams.
        std::vector<Thing> floor{block(0, 1, {.speed = 14.f, .friction = 0.1f})};
        for (int i = -2; i < 60; i++) floor.push_back(block(static_cast<float>(i), 0, solid()));
        auto t = simulate(floor, {})[0];
        near(highest(t), 135.f, 1.f, "sliding across a row of blocks never trips");
        near(end(t).rotation, 0.f, 0.5f, "sliding across a row of blocks never tumbles");
        check(end(t).x > 400.f, "sliding across a row of blocks goes the distance");
    }

    void jumping() {
        auto t = simulate({block(0, 0, {.hopSpeed = 12.f, .hopDelay = 0.25f, .noSpin = true})}, {.seconds = 3.f})[0];
        near(highest(t), 105.f + 144.f / 60.f * 30.f, 4.f, "hops reach v^2/2g");
        int hops = 0;
        for (size_t i = 1; i < t.frames.size(); i++) hops += t.frames[i].y > 120.f && t.frames[i - 1].y <= 120.f;
        check(hops >= 2, "hops repeat");
    }

    void scenery() {
        Thing slope{{ShapeKind::Slope, 15.f, 105.f, 30.f, 30.f}, solid(), 15.f, 105.f};
        auto onto = [&](bool flip) {
            slope.shape.flipX = flip;
            return end(simulate({block(0, 3, {.friction = 0.f, .bounce = 0.f}), slope}, {.seconds = 2.f})[0]).x;
        };
        check(onto(false) < -20.f, "a slope rising right sends things left");
        check(onto(true) > 50.f, "a flipped slope sends things right");

        // A quarter turn clockwise points the same slope the other way.
        slope.shape.rotation = 90.f;
        check(onto(false) > 50.f, "a rotated slope sends things right");

        Thing pad = block(0, 0, {.role = Role::Pad});
        pad.shape.height = 5.f;
        pad.shape.y = 92.5f;
        auto t = simulate({block(0, 3, {.bounce = 0.f, .noSpin = true}), pad}, {.seconds = 1.5f})[0];
        near(highest(t, 50), 105.f + 120.f, 10.f, "a pad throws things about four blocks up");
        pad.shape.rotation = 90.f;
        t = simulate({block(0, 3, {.bounce = 0.f, .noSpin = true}), pad}, {.seconds = 1.5f})[0];
        check(end(t).x > 60.f, "a pad turned clockwise throws things right");

        Thing portal = block(0, 2, {.role = Role::FlipUp});
        t = simulate({block(0, 5), portal}, {.seconds = 2.f})[0];
        check(end(t).y > 300.f, "a gravity portal makes things fall up");

        Rules plank{.glue = 1};
        portal.rules.role = Role::FlipToggle;
        portal.shape.width = 120.f;
        portal.shape.height = 240.f; // too tall to fall out of the bottom of
        t = simulate({block(0, 9, plank), block(1, 9, plank), portal}, {.seconds = 1.f})[0];
        check(end(t).y > 200.f, "a glued body flips once per portal, not once per piece");

        auto belt = [&](float direction) {
            std::vector<Thing> all{block(0, 1)};
            for (int i = -20; i < 20; i++) {
                all.push_back(block(static_cast<float>(i), 0, {.role = Role::Solid, .speed = 5.f, .direction = direction}));
            }
            return end(simulate(all, {.seconds = 2.f})[0]).x;
        };
        check(belt(0.f) > 200.f, "a conveyor carries things right");
        check(belt(180.f) < -170.f, "a conveyor carries things left");

        auto ghost = simulate({block(0, 5), block(0, 2, {.role = Role::Ghost})}, {})[0];
        near(end(ghost).y, 105.f, 1.f, "ghosts are ignored");

        auto ball = block(0, 3);
        ball.shape.kind = ShapeKind::Circle;
        slope.shape.rotation = 0.f;
        slope.shape.flipX = true;
        t = simulate({ball, slope}, {.seconds = 2.f})[0];
        check(end(t).rotation > 90.f, "a ball rolls clockwise to the right");
    }

    void stackingAndGlue() {
        auto stack = simulate({block(0, 0), block(0, 1), block(0, 2)}, {});
        check(!stack[2].moved(1.5f), "a neat stack stays put");

        // An L of three glued blocks, held up only on one side, tips over in one piece.
        Rules glued{.glue = 1};
        std::vector<Thing> things{
            block(0, 2, glued), block(1, 2, glued), block(2, 2, glued), block(0, 0, solid()), block(0, 1, solid())
        };
        auto tracks = simulate(things, {});
        check(tracks.size() == 1 && tracks[0].things.size() == 3, "glued things are one body");
        check(tracks[0].pivot == 1, "the pivot is the most central thing");
        check(end(tracks[0]).rotation > 20.f, "it tips clockwise");
        auto const& pivot = things[1];
        for (auto const& f : tracks[0].frames) {
            auto a = poseOf(f, pivot.x, pivot.y, things[0].x, things[0].y);
            auto b = poseOf(f, pivot.x, pivot.y, things[2].x, things[2].y);
            if (std::abs(std::hypot(a.x - b.x, a.y - b.y) - 60.f) > 0.1f) {
                check(false, "glued things keep their distance");
                break;
            }
        }
        auto start = poseOf({pivot.x, pivot.y, 90.f}, pivot.x, pivot.y, things[2].x, things[2].y);
        near(start.y, pivot.y - 30.f, 0.01f, "turning 90 clockwise swings the right side down");
    }

    void keyframes() {
        // A messy scene: tumbling boxes over slopes and blocks.
        std::vector<Thing> things;
        for (int i = 0; i < 8; i++) {
            things.push_back(block(i * 1.3f, 6.f + static_cast<float>(i % 3) * 1.5f, {
                .speed = 6.f, .direction = 40.f * static_cast<float>(i), .spin = 200.f, .bounce = 0.5f
            }));
        }
        for (int i = 0; i < 12; i += 3) things.push_back(block(static_cast<float>(i), 1, solid()));
        size_t frames = 0, keyCount = 0;
        for (float tolerance : {0.3f, 0.6f, 1.5f}) {
            float worst = 0.f;
            for (auto const& t : simulate(things, {})) {
                auto keys = fitKeyframes(t, tolerance);
                worst = std::max(worst, worstError(t, keys));
                frames += t.frames.size();
                keyCount += keys.size();
                float total = 0.f;
                for (auto const& k : keys) total += k.duration;
                if (std::abs(total - static_cast<float>(t.frames.size() - 1) * kFrameTime) > 0.005f) {
                    check(false, "durations add up");
                }
            }
            check(worst <= tolerance * 1.01f, "keyframes stay within " + std::to_string(tolerance) + ": " + std::to_string(worst));
        }
        check(keyCount * 5 < frames, std::to_string(frames) + " frames became " + std::to_string(keyCount) + " keyframes");
    }

    void saving() {
        SaveData data;
        data.world = {.gravity = 12.5f, .direction = 90.f, .seconds = 8.f, .ground = false, .tolerance = 1.5f, .spawnTriggered = true};
        data.rules.push_back({1, 123456.785f, -45.5f, {.role = Role::Pad, .speed = 3.25f, .noSpin = true, .glue = 7}});
        data.bakes.push_back({12, 13});
        auto back = deserialize(serialize(data));
        check(back.world == data.world, "world settings survive saving");
        check(back.rules.size() == 1 && back.rules[0].rules == data.rules[0].rules, "rules survive saving");
        near(back.rules[0].x, 123456.785f, 0.02f, "far away positions survive saving");
        check(back.bakes.size() == 1 && back.bakes[0].keyframeGroup == 13, "bakes survive saving");
        for (auto text : {"", ";;;", "R,1,2", "W,nan,inf,1,1,1,1", "R,a,b,c,d,e,f,g,h,i,j,k,l,m,n,o,p,q", "B", "\xff\xfe,"}) {
            auto junk = deserialize(text);
            check(junk.world == World{} && junk.rules.empty() && junk.bakes.empty(), "junk is ignored");
        }

        KeyframeIDs ids{.animation = 4, .targetGroup = 10, .keyframeGroup = 11, .editorLayer = 2};
        auto text = keyframeString({{15.f, 105.f, 0.f, 0.5f, EaseIn, 2.f}, {15.f, 90.f, 370.f}}, ids, 90.f);
        check(
            text == "1,3032,2,15.000,3,15.000,6,0.000,36,1,10,0.500,30,2,85,2.000,373,4,374,0,524,1,57,11,20,2;"
                    "1,3032,2,15.000,3,0.000,6,370.000,36,1,10,0.000,30,0,85,2.000,373,4,374,1,524,1,57,11,20,2;",
            "keyframe level string"
        );
        check(
            triggerString(ids, 0.f, 90.f, 90.f)
                == "1,3033,2,0.000,3,0.000,36,1,51,10,76,11,520,1,521,1,545,1,522,1,523,1,546,1;",
            "trigger level string"
        );
    }

    void edges() {
        check(simulate({}, {}).empty(), "nothing in, nothing out");
        check(simulate({block(0, 0, solid())}, {}).empty(), "only scenery, nothing moves");
        Thing flat = block(0, 3);
        flat.shape.width = flat.shape.height = 0.f;
        check(simulate({flat}, {.seconds = 1.f}).size() == 1, "zero-sized things do not crash");
        check(simulate({block(0, 3)}, {.seconds = 0.f})[0].frames.size() == 1, "zero seconds");
        check(fitKeyframes(simulate({block(0, 3)}, {.seconds = 0.f})[0], 0.6f).size() == 1, "one frame, one keyframe");
        // Far along a long level
        auto t = simulate({block(20000, 5, {.bounce = 0.f})}, {})[0];
        near(end(t).y, 105.f, 0.6f, "works 20,000 blocks into a level");
    }
}

int main() {
    falling();
    bouncing();
    skidding();
    jumping();
    scenery();
    stackingAndGlue();
    keyframes();
    saving();
    edges();
    std::printf("\n%d failed\n", failures);
    return failures != 0;
}
