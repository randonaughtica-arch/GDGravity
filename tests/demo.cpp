// Prints a sample scene as JSON for tools/render_demo.py, played back from the fitted keyframes
// (not the raw simulation), so the picture shows what Geometry Dash will play.

#include <Gravity.hpp>

#include <cstdio>

using namespace gravity;

int main() {
    std::vector<Thing> things;
    auto add = [&](ShapeKind kind, float column, float row, Rules rules, bool flipX = false) {
        float x = 15.f + column * 30.f, y = 105.f + row * 30.f;
        things.push_back({{kind, x, y, 30.f, 30.f, 0.f, flipX}, rules, x, y});
        return things.size() - 1;
    };
    Rules solid{.role = Role::Solid};

    // A staircase with a slide on the end
    for (int row = 0; row < 3; row++) add(ShapeKind::Box, 0, static_cast<float>(row), solid);
    for (int i = 0; i < 3; i++) {
        add(ShapeKind::Slope, static_cast<float>(1 + i), static_cast<float>(2 - i), solid, true);
        for (int row = 0; row < 2 - i; row++) add(ShapeKind::Box, static_cast<float>(1 + i), static_cast<float>(row), solid);
    }
    for (int column = 14; column < 17; column++) add(ShapeKind::Box, static_cast<float>(column), 0, solid);
    // A pad to finish the run
    auto pad = add(ShapeKind::Box, 9, 0, {.role = Role::Pad, .speed = 15.f});
    things[pad].shape.height = 5.f;
    things[pad].shape.y = 92.5f;

    add(ShapeKind::Circle, 0.2f, 5, {.speed = 2.f, .friction = 0.4f, .bounce = 0.4f});
    add(ShapeKind::Box, 0.3f, 8, {.speed = 3.f, .friction = 0.05f, .bounce = 0.1f});
    add(ShapeKind::Box, 6, 7, {.spin = 120.f, .bounce = 0.6f});
    for (float column : {11.f, 12.f, 13.f}) add(ShapeKind::Box, column, 6, {.spin = -60.f, .bounce = 0.3f, .glue = 1});
    add(ShapeKind::Box, 12, 9, {.weight = 3.f});

    World world{.seconds = 5.f};
    auto tracks = simulate(things, world);

    std::printf("{\"things\":[");
    for (size_t i = 0; i < things.size(); i++) {
        auto const& s = things[i].shape;
        std::printf(
            "%s{\"kind\":%d,\"role\":%d,\"x\":%g,\"y\":%g,\"w\":%g,\"h\":%g,\"r\":%g,\"fx\":%d}", i ? "," : "",
            static_cast<int>(s.kind), static_cast<int>(things[i].rules.role), s.x, s.y, s.width, s.height, s.rotation, s.flipX
        );
    }
    std::printf("],\"tracks\":[");
    for (size_t t = 0; t < tracks.size(); t++) {
        auto keys = fitKeyframes(tracks[t], world.tolerance);
        auto const& pivot = things[tracks[t].pivot];
        std::printf("%s{\"keys\":[", t ? "," : "");
        for (size_t k = 0; k < keys.size(); k++) std::printf("%s[%g,%g]", k ? "," : "", keys[k].x, keys[k].y);
        std::printf("],\"members\":[");
        for (size_t m = 0; m < tracks[t].things.size(); m++) {
            int index = tracks[t].things[m];
            std::printf("%s{\"thing\":%d,\"poses\":[", m ? "," : "", index);
            for (int frame = 0; frame * 0.04f <= world.seconds; frame++) {
                auto pose = poseOf(
                    sampleKeys(keys, static_cast<float>(frame) * 0.04f), pivot.x, pivot.y, things[index].x, things[index].y
                );
                std::printf("%s[%g,%g,%g]", frame ? "," : "", pose.x, pose.y, pose.rotation);
            }
            std::printf("]}");
        }
        std::printf("]}");
    }
    std::printf("]}\n");
}
