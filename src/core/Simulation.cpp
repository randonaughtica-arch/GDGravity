#include "Gravity.hpp"

#include <box2d/box2d.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <tuple>

namespace gravity {
    namespace {
        // Two physics steps per recorded frame.
        constexpr int kSubSteps = 2;
        constexpr float kStep = kFrameTime / kSubSteps;
        constexpr float kMaxSeconds = 60.f;
        // Box2D rests shapes slightly apart; falling shapes shrink by this so they look flush.
        constexpr float kSkin = 0.01f;
        constexpr float kMinSize = 0.05f;

        float radians(float degrees) { return degrees * b2_pi / 180.f; }
        float gdDegrees(float radians) { return -radians * 180.f / b2_pi; }
        b2Vec2 heading(float degrees) { return {std::cos(radians(degrees)), std::sin(radians(degrees))}; }

        // What Box2D fixtures point back to while the world runs.
        struct Tag {
            Rules rules;
            b2Vec2 up{0.f, 1.f};
            b2Vec2 belt{0.f, 0.f};
        };

        struct Body {
            Track track;
            b2Body* body = nullptr;
            b2Vec2 pivot{0.f, 0.f}; // relative to the body
            float hopTimer = 0.f;
            float hopSpeed = 0.f, hopDelay = 0.f;
            bool canHop = false;
        };

        bool isTrigger(Role role) {
            return role == Role::Pad || role == Role::FlipUp || role == Role::FlipDown || role == Role::FlipToggle;
        }

        class Listener : public b2ContactListener {
        public:
            // Box2D forbids changing bodies mid-step, so touches queue up until the step ends.
            std::vector<std::pair<b2Body*, Tag const*>> touches;

            void BeginContact(b2Contact* contact) override {
                this->touch(contact->GetFixtureA(), contact->GetFixtureB(), 1);
                this->touch(contact->GetFixtureB(), contact->GetFixtureA(), 1);
            }

            void EndContact(b2Contact* contact) override {
                this->touch(contact->GetFixtureA(), contact->GetFixtureB(), -1);
                this->touch(contact->GetFixtureB(), contact->GetFixtureA(), -1);
            }

            void PreSolve(b2Contact* contact, b2Manifold const*) override {
                auto belt = [&](b2Fixture* mover, b2Fixture* other, float sign, b2Vec2 tangent) {
                    auto tag = reinterpret_cast<Tag const*>(mover->GetUserData().pointer);
                    if (tag && tag->belt.LengthSquared() > 0.f && other->GetBody()->GetType() == b2_dynamicBody) {
                        contact->SetTangentSpeed(sign * b2Dot(tag->belt, tangent));
                    }
                };
                b2WorldManifold manifold;
                contact->GetWorldManifold(&manifold);
                b2Vec2 tangent = b2Cross(manifold.normal, 1.f);
                belt(contact->GetFixtureA(), contact->GetFixtureB(), 1.f, tangent);
                belt(contact->GetFixtureB(), contact->GetFixtureA(), -1.f, tangent);
            }

        private:
            // Pieces of each body inside each sensor. A glued body only counts as entering once.
            std::map<std::pair<b2Body*, Tag const*>, int> m_inside;

            void touch(b2Fixture* sensor, b2Fixture* other, int change) {
                if (!sensor->IsSensor() || other->GetBody()->GetType() != b2_dynamicBody) return;
                std::pair key{other->GetBody(), reinterpret_cast<Tag const*>(sensor->GetUserData().pointer)};
                int& pieces = m_inside[key];
                pieces += change;
                if (change > 0 && pieces == 1) touches.push_back(key);
            }
        };

        // Adds a shape to a body whose origin is at `origin` (metres), unrotated.
        void addFixture(
            b2Body* body, Shape const& s, bool round, b2Vec2 centre, float shrink, b2FixtureDef def
        ) {
            float w = std::max(std::abs(s.width) / kBlock, kMinSize);
            float h = std::max(std::abs(s.height) / kBlock, kMinSize);

            if (round || s.kind == ShapeKind::Circle) {
                b2CircleShape circle;
                circle.m_radius = std::max(std::min(w, h) / 2.f - shrink / 2.f, kMinSize / 2.f);
                circle.m_p = centre;
                def.shape = &circle;
                body->CreateFixture(&def);
                return;
            }

            std::vector<b2Vec2> points;
            for (auto p : outline(s, shrink * kBlock)) {
                points.push_back(b2Vec2((p.x - s.x) / kBlock, (p.y - s.y) / kBlock) + centre);
            }
            b2PolygonShape polygon;
            polygon.Set(points.data(), static_cast<int32>(points.size()));
            def.shape = &polygon;
            body->CreateFixture(&def);
        }

        bool isUpright(Shape const& s) {
            float quarter = std::remainder(s.rotation, 90.f);
            return s.kind == ShapeKind::Box && std::abs(quarter) < 0.01f;
        }

        // Things sliding over a row of separate blocks trip on the seams between them, so
        // touching boxes that behave the same are joined into long ones first.
        std::vector<Thing> mergeSolids(std::vector<Thing> solids) {
            std::vector<Thing> result, boxes;
            for (auto& t : solids) {
                if (t.rules.round || !isUpright(t.shape)) {
                    result.push_back(t);
                    continue;
                }
                // Turn a quarter-rotated box into an unrotated one.
                if (std::abs(std::remainder(t.shape.rotation, 180.f)) > 45.f) std::swap(t.shape.width, t.shape.height);
                t.shape.rotation = 0.f;
                boxes.push_back(t);
            }

            constexpr float kClose = 0.1f;
            auto same = [](Rules const& a, Rules const& b) {
                return a.friction == b.friction && a.bounce == b.bounce && a.speed == b.speed
                    && (a.speed == 0.f || a.direction == b.direction);
            };
            // along/across let one pass handle both rows and columns.
            auto pass = [&](float Shape::*along, float Shape::*across, float Shape::*length, float Shape::*breadth) {
                // Rounded, so that nearly equal rows sort together without breaking the ordering.
                auto key = [&](Thing const& t) {
                    auto const& s = t.shape;
                    return std::make_tuple(
                        std::lround(s.*across / kClose), std::lround(s.*breadth / kClose), s.*along - s.*length / 2.f
                    );
                };
                std::sort(boxes.begin(), boxes.end(), [&](Thing const& a, Thing const& b) { return key(a) < key(b); });
                std::vector<Thing> merged;
                for (auto const& t : boxes) {
                    if (!merged.empty()) {
                        auto& last = merged.back();
                        auto& a = last.shape;
                        auto const& b = t.shape;
                        float aStart = a.*along - a.*length / 2.f, aEnd = a.*along + a.*length / 2.f;
                        float bStart = b.*along - b.*length / 2.f, bEnd = b.*along + b.*length / 2.f;
                        if (
                            std::abs(a.*across - b.*across) < kClose && std::abs(a.*breadth - b.*breadth) < kClose
                            && bStart <= aEnd + kClose && same(last.rules, t.rules)
                        ) {
                            float end = std::max(aEnd, bEnd);
                            a.*along = (aStart + end) / 2.f;
                            a.*length = end - aStart;
                            continue;
                        }
                    }
                    merged.push_back(t);
                }
                boxes = std::move(merged);
            };
            pass(&Shape::x, &Shape::y, &Shape::width, &Shape::height);
            pass(&Shape::y, &Shape::x, &Shape::height, &Shape::width);

            result.insert(result.end(), boxes.begin(), boxes.end());
            return result;
        }

        bool isGrounded(b2Body* body, b2Vec2 up) {
            for (auto edge = body->GetContactList(); edge; edge = edge->next) {
                auto contact = edge->contact;
                if (!contact->IsTouching() || contact->GetFixtureA()->IsSensor() || contact->GetFixtureB()->IsSensor()) {
                    continue;
                }
                b2WorldManifold manifold;
                contact->GetWorldManifold(&manifold);
                b2Vec2 away = contact->GetFixtureA()->GetBody() == body ? -manifold.normal : manifold.normal;
                if (b2Dot(away, up) > 0.5f) return true;
            }
            return false;
        }
    }

    std::vector<Point> outline(Shape const& s, float shrink) {
        constexpr float kMin = kMinSize * kBlock / 2.f;
        float w = std::max(std::abs(s.width) / 2.f - shrink, kMin);
        float h = std::max(std::abs(s.height) / 2.f - shrink, kMin);
        std::vector<Point> points;
        switch (s.kind) {
            case ShapeKind::Slope: points = {{-w, -h}, {w, -h}, {w, h}}; break;
            case ShapeKind::Box: points = {{-w, -h}, {w, -h}, {w, h}, {-w, h}}; break;
            case ShapeKind::Circle: {
                constexpr int kSides = 20;
                float radius = std::min(w, h);
                for (int i = 0; i < kSides; i++) {
                    b2Vec2 p = radius * heading(360.f * static_cast<float>(i) / kSides);
                    points.push_back({p.x, p.y});
                }
                break;
            }
        }
        b2Rot turn(radians(-s.rotation));
        for (auto& p : points) {
            b2Vec2 v = b2Mul(turn, b2Vec2(s.flipX ? -p.x : p.x, s.flipY ? -p.y : p.y));
            p = {v.x + s.x, v.y + s.y};
        }
        return points;
    }

    Frame poseOf(Frame const& frame, float pivotX, float pivotY, float atX, float atY) {
        b2Vec2 arm = b2Mul(b2Rot(radians(-frame.rotation)), b2Vec2(atX - pivotX, atY - pivotY));
        return {frame.x + arm.x, frame.y + arm.y, frame.rotation};
    }

    std::vector<Track> simulate(std::vector<Thing> const& things, World const& settings) {
        // Group the falling things into bodies.
        std::vector<Body> bodies;
        std::map<int, size_t> glued;
        std::vector<Thing> solids;
        for (size_t i = 0; i < things.size(); i++) {
            auto const& rules = things[i].rules;
            if (rules.role == Role::Solid) solids.push_back(things[i]);
            if (rules.role != Role::Falls) continue;

            if (rules.glue != 0) {
                auto [it, isNew] = glued.try_emplace(rules.glue, bodies.size());
                if (!isNew) {
                    bodies[it->second].track.things.push_back(static_cast<int>(i));
                    continue;
                }
            }
            bodies.emplace_back().track.things.push_back(static_cast<int>(i));
        }
        if (bodies.empty()) return {};

        // Work near the origin, where floats are most precise.
        auto const& anchor = things[bodies[0].track.things[0]];
        b2Vec2 const origin(anchor.x, anchor.y);
        auto toMetres = [&](float x, float y) { return b2Vec2((x - origin.x) / kBlock, (y - origin.y) / kBlock); };

        b2Vec2 const down = heading(settings.direction);
        b2World world(settings.gravity * down);
        Listener listener;
        world.SetContactListener(&listener);

        std::vector<std::unique_ptr<Tag>> tags;
        auto tag = [&](Rules const& rules) {
            tags.push_back(std::make_unique<Tag>(Tag{rules}));
            return tags.back().get();
        };
        auto fixture = [](Rules const& rules, Tag* tag) {
            b2FixtureDef def;
            def.friction = std::max(rules.friction, 0.f);
            def.restitution = std::clamp(rules.bounce, 0.f, 1.f);
            def.density = std::max(rules.weight, 0.01f);
            def.userData.pointer = reinterpret_cast<uintptr_t>(tag);
            return def;
        };

        // Scenery
        b2BodyDef staticDef;
        auto scenery = world.CreateBody(&staticDef);
        for (auto const& t : mergeSolids(std::move(solids))) {
            auto info = tag(t.rules);
            info->belt = t.rules.speed * heading(t.rules.direction);
            addFixture(scenery, t.shape, t.rules.round, toMetres(t.shape.x, t.shape.y), 0.f, fixture(t.rules, info));
        }
        for (auto const& t : things) {
            if (!isTrigger(t.rules.role)) continue;
            auto info = tag(t.rules);
            info->up = heading((t.shape.flipY ? 270.f : 90.f) - t.shape.rotation);
            auto def = fixture(t.rules, info);
            def.isSensor = true;
            addFixture(scenery, t.shape, t.rules.round, toMetres(t.shape.x, t.shape.y), 0.f, def);
        }
        if (settings.ground) {
            b2EdgeShape floor;
            float y = toMetres(0.f, settings.groundY).y;
            floor.SetTwoSided({-5000.f, y}, {5000.f, y});
            b2FixtureDef def;
            def.shape = &floor;
            def.friction = 0.5f;
            scenery->CreateFixture(&def);
        }

        // Falling bodies
        for (auto& b : bodies) {
            auto const& first = things[b.track.things[0]];
            b2BodyDef def;
            def.type = b2_dynamicBody;
            def.position = toMetres(first.x, first.y);
            def.linearVelocity = first.rules.speed * heading(first.rules.direction);
            def.angularVelocity = radians(-first.rules.spin);
            def.linearDamping = std::max(first.rules.drag, 0.f);
            def.angularDamping = std::max(first.rules.drag, 0.f);
            def.gravityScale = first.rules.gravityScale;
            def.fixedRotation = first.rules.noSpin;
            def.bullet = bodies.size() <= 100;
            b.body = world.CreateBody(&def);
            b.hopSpeed = first.rules.hopSpeed;
            b.hopDelay = std::max(first.rules.hopDelay, 0.f);
            b.canHop = b.hopSpeed > 0.f;

            for (int i : b.track.things) {
                auto const& t = things[i];
                b2Vec2 centre = toMetres(t.shape.x, t.shape.y) - def.position;
                addFixture(b.body, t.shape, t.rules.round, centre, kSkin, fixture(t.rules, tag(t.rules)));
            }

            // Following the member nearest the centre of mass keeps the path smooth.
            b2Vec2 middle = b.body->GetWorldCenter();
            auto distance = [&](int i) { return b2DistanceSquared(toMetres(things[i].x, things[i].y), middle); };
            b.track.pivot = *std::min_element(
                b.track.things.begin(), b.track.things.end(), [&](int i, int j) { return distance(i) < distance(j); }
            );
            auto const& pivot = things[b.track.pivot];
            b.pivot = toMetres(pivot.x, pivot.y) - def.position;
            for (int i : b.track.things) {
                auto const& s = things[i].shape;
                b.track.radius = std::max(
                    b.track.radius,
                    std::hypot(s.x - pivot.x, s.y - pivot.y) + std::hypot(s.width, s.height) / 2.f
                );
            }
            // Exact, rather than round-tripped through metres.
            b.track.frames.push_back({pivot.x, pivot.y, 0.f});
        }

        int const frameCount = static_cast<int>(
            std::lround(std::clamp(settings.seconds, 0.f, kMaxSeconds) / kFrameTime)
        );
        for (int frame = 0; frame < frameCount; frame++) {
            for (int step = 0; step < kSubSteps; step++) {
                world.Step(kStep, 8, 4);

                for (auto [body, info] : listener.touches) {
                    float scale = body->GetGravityScale();
                    switch (info->rules.role) {
                        case Role::FlipUp: scale = -std::abs(scale); break;
                        case Role::FlipDown: scale = std::abs(scale); break;
                        case Role::FlipToggle: scale = -scale; break;
                        default: {
                            // Replace the speed along the pad's "up" and keep the rest.
                            // By default a pad throws things four blocks high.
                            float power = info->rules.speed > 0.f
                                ? info->rules.speed
                                : std::sqrt(2.f * std::max(std::abs(settings.gravity), 10.f) * 4.f);
                            b2Vec2 v = body->GetLinearVelocity();
                            body->SetLinearVelocity(v + (power - b2Dot(v, info->up)) * info->up);
                        }
                    }
                    body->SetGravityScale(scale);
                    body->SetAwake(true);
                }
                listener.touches.clear();
            }

            bool anyAwake = false;
            for (auto& b : bodies) {
                if (b.canHop) {
                    b2Vec2 up = b.body->GetGravityScale() < 0.f ? down : -down;
                    if (isGrounded(b.body, up)) {
                        b.hopTimer += kFrameTime;
                        if (b.hopTimer >= b.hopDelay) {
                            b.hopTimer = 0.f;
                            b2Vec2 v = b.body->GetLinearVelocity();
                            b.body->SetLinearVelocity(v + (b.hopSpeed - b2Dot(v, up)) * up);
                            b.body->SetAwake(true);
                        }
                    }
                }
                b2Vec2 p = b.body->GetWorldPoint(b.pivot);
                b.track.frames.push_back({
                    p.x * kBlock + origin.x, p.y * kBlock + origin.y, gdDegrees(b.body->GetAngle())
                });
                anyAwake |= b.body->IsAwake() || b.canHop;
            }
            if (!anyAwake) break;
        }

        // Drop the time each body spends lying still at the end.
        std::vector<Track> tracks;
        for (auto& b : bodies) {
            auto& frames = b.track.frames;
            auto last = frames.back();
            while (frames.size() > 1) {
                auto const& f = frames[frames.size() - 2];
                if (std::hypot(f.x - last.x, f.y - last.y) > 0.05f || std::abs(f.rotation - last.rotation) > 0.1f) break;
                frames.pop_back();
            }
            tracks.push_back(std::move(b.track));
        }
        return tracks;
    }
}
