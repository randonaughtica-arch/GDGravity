#include "Gravity.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

// Format: records separated by ';', numbers inside separated by ','.
//   W,<world>   R,<objectID>,<x>,<y>,<rules>   B,<target group>,<keyframe group>
// Plain digits and punctuation only, so it survives any save file or XML escaping.

namespace gravity {
    namespace {
        void put(std::string& out, float value) {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), ",%.6g", value);
            out += buffer;
        }

        std::vector<std::string> split(std::string const& text, char by) {
            std::vector<std::string> parts;
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = text.find(by, start);
                if (end == std::string::npos) end = text.size();
                parts.push_back(text.substr(start, end - start));
                start = end + 1;
            }
            return parts;
        }

        // Reads the numbers after a record's tag. ok turns false if any is missing or not finite.
        struct Reader {
            std::vector<std::string> const& fields;
            size_t next = 1;
            bool ok = true;

            float number() {
                if (next >= fields.size() || fields[next].empty()) {
                    ok = false;
                    return 0.f;
                }
                auto const& field = fields[next++];
                char* end = nullptr;
                float value = std::strtof(field.c_str(), &end);
                if (*end != '\0' || !std::isfinite(value)) {
                    ok = false;
                    return 0.f;
                }
                return value;
            }
            int integer() {
                return static_cast<int>(std::lround(std::clamp(this->number(), -1e6f, 1e6f)));
            }
            bool flag() { return this->number() != 0.f; }
        };
    }

    std::string serialize(SaveData const& data) {
        auto const& w = data.world;
        std::string out = "W";
        for (float v : {
            w.gravity, w.direction, w.seconds, w.ground ? 1.f : 0.f, w.tolerance, w.spawnTriggered ? 1.f : 0.f
        }) put(out, v);

        for (auto const& saved : data.rules) {
            auto const& r = saved.rules;
            out += ";R," + std::to_string(saved.objectID);
            // Far along a level, %.6g would round positions too coarsely to find the object again.
            char at[64];
            std::snprintf(at, sizeof(at), ",%.3f,%.3f", saved.x, saved.y);
            out += at;
            for (float v : {
                static_cast<float>(r.role), r.speed, r.direction, r.spin, r.friction, r.bounce, r.weight, r.drag,
                r.gravityScale, r.hopSpeed, r.hopDelay, r.noSpin ? 1.f : 0.f, r.round ? 1.f : 0.f,
                static_cast<float>(r.glue)
            }) put(out, v);
        }
        for (auto const& bake : data.bakes) {
            out += ";B," + std::to_string(bake.targetGroup) + "," + std::to_string(bake.keyframeGroup);
        }
        return out;
    }

    SaveData deserialize(std::string const& text) {
        SaveData data;
        for (auto const& record : split(text, ';')) {
            auto fields = split(record, ',');
            Reader in{fields};
            if (fields[0] == "W") {
                World w;
                w.gravity = in.number();
                w.direction = in.number();
                w.seconds = in.number();
                w.ground = in.flag();
                w.tolerance = in.number();
                w.spawnTriggered = in.flag();
                if (in.ok) data.world = w;
            }
            else if (fields[0] == "R") {
                SavedRule s;
                s.objectID = in.integer();
                s.x = in.number();
                s.y = in.number();
                auto& r = s.rules;
                int role = in.integer();
                r.role = static_cast<Role>(role);
                r.speed = in.number();
                r.direction = in.number();
                r.spin = in.number();
                r.friction = in.number();
                r.bounce = in.number();
                r.weight = in.number();
                r.drag = in.number();
                r.gravityScale = in.number();
                r.hopSpeed = in.number();
                r.hopDelay = in.number();
                r.noSpin = in.flag();
                r.round = in.flag();
                r.glue = in.integer();
                if (in.ok && role >= 0 && role <= static_cast<int>(Role::Ghost)) data.rules.push_back(s);
            }
            else if (fields[0] == "B") {
                SavedBake b;
                b.targetGroup = in.integer();
                b.keyframeGroup = in.integer();
                if (in.ok) data.bakes.push_back(b);
            }
        }
        return data;
    }
}
