#include "Gravity.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gravity {
    namespace {
        constexpr float kPi = 3.14159265f;

        struct Candidate {
            int easing;
            float rate;
        };

        // Constant acceleration from rest is exactly EaseIn rate 2, so falls and slides often
        // collapse into a single keyframe. The rest are there to catch slowing down.
        constexpr Candidate kCandidates[] = {
            {Linear, 2.f}, {EaseIn, 2.f}, {EaseIn, 1.5f}, {EaseIn, 1.2f},
            {SineOut, 2.f}, {EaseOut, 1.2f}, {EaseOut, 1.5f}, {SineIn, 2.f},
        };

        bool fits(
            std::vector<Frame> const& frames, size_t from, size_t to,
            Candidate c, float tolerance, float turnTolerance, EaseFn const& ease
        ) {
            auto const& a = frames[from];
            auto const& b = frames[to];
            // More than half a turn in one hop would be ambiguous about which way to spin.
            if (std::abs(b.rotation - a.rotation) > 170.f) return false;

            float const span = static_cast<float>(to - from);
            for (size_t i = from + 1; i < to; i++) {
                float e = ease(static_cast<float>(i - from) / span, c.easing, c.rate);
                float dx = a.x + (b.x - a.x) * e - frames[i].x;
                float dy = a.y + (b.y - a.y) * e - frames[i].y;
                float dr = a.rotation + (b.rotation - a.rotation) * e - frames[i].rotation;
                if (dx * dx + dy * dy > tolerance * tolerance || std::abs(dr) > turnTolerance) return false;
            }
            return true;
        }

        void put(std::string& out, int key, float value) {
            char buffer[48];
            std::snprintf(buffer, sizeof(buffer), "%d,%.3f,", key, value);
            out += buffer;
        }

        void put(std::string& out, int key, int value) {
            out += std::to_string(key) + "," + std::to_string(value) + ",";
        }

        void finish(std::string& out) {
            out.back() = ';';
        }
    }

    float standardEase(float t, int easing, float rate) {
        switch (easing) {
            case EaseIn: return std::pow(t, rate);
            case EaseOut: return std::pow(t, 1.f / rate);
            case SineIn: return 1.f - std::cos(t * kPi / 2.f);
            case SineOut: return std::sin(t * kPi / 2.f);
            default: return t;
        }
    }

    bool Track::moved(float tolerance) const {
        return std::any_of(frames.begin(), frames.end(), [&](Frame const& f) {
            auto const& start = frames.front();
            return std::hypot(f.x - start.x, f.y - start.y) > tolerance
                || std::abs(f.rotation - start.rotation) > 1.f;
        });
    }

    std::vector<Key> fitKeyframes(Track const& track, float tolerance, EaseFn const& ease) {
        auto const& frames = track.frames;
        std::vector<Key> keys;
        if (frames.empty()) return keys;

        // Turning swings the outer edge of a big body further, so it gets less leeway.
        float const turnTolerance = std::clamp(
            tolerance * 2.f / std::max(track.radius, 1.f) * 180.f / kPi, 0.25f, 4.f
        );
        // How many frames in a row may fail before giving up on a longer hop.
        constexpr size_t kPatience = 25;

        size_t at = 0;
        while (at + 1 < frames.size()) {
            size_t best = at + 1;
            Candidate bestEase = kCandidates[0];
            for (size_t to = at + 2; to < frames.size() && to <= best + kPatience; to++) {
                for (auto const& c : kCandidates) {
                    if (fits(frames, at, to, c, tolerance, turnTolerance, ease)) {
                        best = to;
                        bestEase = c;
                        break;
                    }
                }
            }
            auto const& f = frames[at];
            keys.push_back({
                f.x, f.y, f.rotation, static_cast<float>(best - at) * kFrameTime, bestEase.easing, bestEase.rate
            });
            at = best;
        }
        auto const& last = frames.back();
        keys.push_back({last.x, last.y, last.rotation});
        return keys;
    }

    Frame sampleKeys(std::vector<Key> const& keys, float time, EaseFn const& ease) {
        if (keys.empty()) return {0.f, 0.f, 0.f};
        for (size_t i = 0; i + 1 < keys.size(); i++) {
            auto const& a = keys[i];
            if (time < a.duration) {
                auto const& b = keys[i + 1];
                float e = ease(std::max(time, 0.f) / a.duration, a.easing, a.rate);
                return {
                    a.x + (b.x - a.x) * e,
                    a.y + (b.y - a.y) * e,
                    a.rotation + (b.rotation - a.rotation) * e
                };
            }
            time -= a.duration;
        }
        return {keys.back().x, keys.back().y, keys.back().rotation};
    }

    std::string keyframeString(std::vector<Key> const& keys, KeyframeIDs const& ids, float saveOffsetY) {
        std::string out;
        for (size_t i = 0; i < keys.size(); i++) {
            auto const& k = keys[i];
            put(out, 1, 3032);
            put(out, 2, k.x);
            put(out, 3, k.y - saveOffsetY);
            // Rotation stays unwrapped (it may exceed 360) so the turn between two keyframes
            // is the plain difference and never the long way round.
            put(out, 6, k.rotation);
            put(out, 36, 1);
            put(out, 10, k.duration);
            put(out, 30, k.easing);
            put(out, 85, k.rate);
            put(out, 373, ids.animation);
            put(out, 374, static_cast<int>(i));
            put(out, 524, 1);
            put(out, 57, ids.keyframeGroup);
            if (ids.editorLayer > 0) put(out, 20, ids.editorLayer);
            finish(out);
        }
        return out;
    }

    std::string triggerString(KeyframeIDs const& ids, float x, float y, float saveOffsetY) {
        std::string out;
        put(out, 1, 3033);
        put(out, 2, x);
        put(out, 3, y - saveOffsetY);
        put(out, 36, 1);
        put(out, 51, ids.targetGroup);
        put(out, 76, ids.keyframeGroup);
        // Time, position, rotation and scale multipliers
        for (int key : {520, 521, 545, 522, 523, 546}) put(out, key, 1);
        if (ids.spawnGroup > 0) {
            put(out, 62, 1);
            put(out, 87, 1);
            put(out, 57, ids.spawnGroup);
        }
        finish(out);
        return out;
    }
}
