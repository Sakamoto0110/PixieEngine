#include "pixie/runtime/CollisionWorld2D.hpp"
#include <box2d/box2d.h>
#include <box2d/math_functions.h>
#include <array>
#include <algorithm>
#include <tuple>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <set>
#include <numbers>
#include <stdexcept>

namespace pixie {
namespace {
// IDs remain unique across service destruction/recreation, even if its allocation address is reused.
std::atomic<std::uint64_t> nextIdentity{1};
std::uint64_t Identity() {
    auto current = nextIdentity.load();
    for (;;) {
        if (current == std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("physics IDs exhausted");
        if (nextIdentity.compare_exchange_weak(current, current + 1)) return current;
    }
}
void Finite(double value) {
    if (!std::isfinite(value)) throw std::invalid_argument("collision input must be finite");
}
b2QueryFilter Filter(CollisionFilter2D filter) { return {filter.category, filter.mask}; }
struct Planes {
    const std::set<std::uint64_t>* skipped = nullptr; // Character proxy shapes a query does not see.
    std::array<b2CollisionPlane, 64> values{};
    std::array<b2ShapeId, 64> shapes{};
    std::array<b2Vec2, 64> points{};
    int count = 0;
    bool overflow = false;
};
bool CollectPlane(b2ShapeId shape, const b2PlaneResult* result, void* context) {
    if (b2Shape_IsSensor(shape)) return true;
    auto& planes = *static_cast<Planes*>(context);
    if (planes.skipped && planes.skipped->contains(b2StoreShapeId(shape))) return true;
    if (!result->hit) return true;
    if (planes.count == static_cast<int>(planes.values.size())) {
        planes.overflow = true;
        return false;
    }
    planes.shapes[planes.count] = shape;
    planes.points[planes.count] = result->point;
    planes.values[planes.count++] = {result->plane, FLT_MAX, 0, true};
    return true;
}
}

struct CollisionWorld2D::Impl {
    struct Shape { b2ShapeId shape{}; ColliderHandle2D handle; std::uint64_t body = 0; bool sensor = false, proxy = false; };
    struct Joint { b2JointId id; std::uint64_t a, b; };
    struct Body { b2BodyId body{}; std::vector<ColliderHandle2D> shapes; double area = 0; std::uint64_t revision = 1; };
    double units;
    pxVec2 gravity{0, 0};
    b2WorldId world;
    std::map<std::uint64_t, Body> bodies;
    std::map<std::uint64_t, Joint> joints;
    std::map<std::uint64_t, Shape> shapes;
    Telemetry* telemetry;
    MetricHandle moveTime, rayTime, bodyCount, iterationCount, stepTime, staticCount;
    std::size_t statics = 0, sensorCount = 0, contacts = 0, overlaps = 0;
    std::set<std::uint64_t> proxyShapes; // Backend shape IDs of character proxies.
    const std::set<std::uint64_t>* Skipped(CollisionFilter2D filter) const {
        return filter.characters || proxyShapes.empty() ? nullptr : &proxyShapes;
    }
    std::uint64_t generation = Identity(), steps = 0;
    using PairKey = std::tuple<std::uint64_t, std::uint64_t, PhysicsPairKind2D>;
    std::map<PairKey, PhysicsEvent2D> pairs;
    std::map<std::uint64_t, std::uint64_t> backendShapes;
    std::vector<PhysicsEvent2D> events, pending;
    MetricHandle eventTime, eventCount, contactCount, overlapCount, shapeCount, sensorsMetric, awakeCount;

    Impl(double scale, Telemetry* metrics) : units(scale), telemetry(metrics) {
        Finite(scale);
        if (scale < 0.001 || scale > 1000000) throw std::invalid_argument("unitsPerMeter must be in [0.001, 1000000]");
        if (metrics) {
            moveTime = metrics->RegisterTiming("collision.capsule_move");
            rayTime = metrics->RegisterTiming("collision.raycast");
            staticCount = metrics->RegisterGauge("collision.static_bodies", "bodies");
            bodyCount = metrics->RegisterGauge("physics.bodies", "bodies");
            iterationCount = metrics->RegisterGauge("collision.last_solver_iterations", "iterations");
            stepTime = metrics->RegisterTiming("physics.solve");
            eventTime = metrics->RegisterTiming("physics.events.collect");
            eventCount = metrics->RegisterGauge("physics.events", "events");
            contactCount = metrics->RegisterGauge("physics.contact_pairs", "pairs");
            overlapCount = metrics->RegisterGauge("physics.sensor_pairs", "pairs");
            shapeCount = metrics->RegisterGauge("physics.shapes", "shapes");
            sensorsMetric = metrics->RegisterGauge("physics.sensors", "shapes");
            awakeCount = metrics->RegisterGauge("physics.awake_bodies", "bodies");
        }
        auto definition = b2DefaultWorldDef();
        definition.gravity = {0, 0};
        definition.workerCount = 1;
        world = b2CreateWorld(&definition);
    }
    ~Impl() { b2DestroyWorld(world); }
    float Number(double value) const {
        Finite(value);
        if (std::abs(value) > 1000000) throw std::invalid_argument("physics scalar exceeds supported range");
        return static_cast<float>(value);
    }
    b2Rot Rotation(double value) const {
        Number(value);
        return {static_cast<float>(std::cos(value)), static_cast<float>(std::sin(value))};
    }
    float Scalar(double value) const { return Number(value / units); }
    b2Pos Position(pxPoint p) const { return {Scalar(p.x), Scalar(p.y)}; }
    b2Vec2 Vector(pxVec2 p) const { return {Scalar(p.x), Scalar(p.y)}; }
    void Count() const {
        if (telemetry) {
            telemetry->SetGauge(bodyCount, static_cast<double>(bodies.size()));
            telemetry->SetGauge(staticCount, static_cast<double>(statics));
            telemetry->SetGauge(shapeCount, static_cast<double>(shapes.size()));
            telemetry->SetGauge(sensorsMetric, static_cast<double>(sensorCount));
            telemetry->SetGauge(contactCount, static_cast<double>(contacts));
            telemetry->SetGauge(overlapCount, static_cast<double>(overlaps));
            telemetry->SetGauge(eventCount, static_cast<double>(events.size()));
            telemetry->SetGauge(awakeCount, b2World_GetAwakeBodyCount(world));
        }
    }
    const Body& Get(BodyHandle2D handle) const {
        if (handle.owner != this || !bodies.contains(handle.value))
            throw std::invalid_argument("foreign or stale body handle");
        return bodies.at(handle.value);
    }
    const Shape& Get(ColliderHandle2D handle) const {
        if (handle.owner != this || !shapes.contains(handle.value))
            throw std::invalid_argument("foreign or stale collider handle");
        return shapes.at(handle.value);
    }
    PhysicsEndpoint2D Endpoint(std::uint64_t shape) const {
        const auto& data = shapes.at(shape);
        return {data.handle, {this, data.body}, data.sensor};
    }
    PairKey Key(std::uint64_t a, std::uint64_t b, PhysicsPairKind2D kind) const {
        if (kind == PhysicsPairKind2D::Contact && a > b) std::swap(a, b);
        return {a, b, kind};
    }
    void EndPair(std::map<PairKey, PhysicsEvent2D>::iterator it, PhysicsEndReason2D reason,
                 std::vector<PhysicsEvent2D>& destination) {
        auto event = it->second;
        event.kind = PhysicsEventKind2D::End;
        event.reason = reason;
        event.step = steps + (&destination == &pending ? 1 : 0);
        destination.push_back(event);
        if (event.pair == PhysicsPairKind2D::Contact) --contacts; else --overlaps;
        pairs.erase(it);
    }
    void EndShape(std::uint64_t shape, PhysicsEndReason2D reason) {
        for (auto it = pairs.begin(); it != pairs.end();) {
            auto current = it++;
            if (current->second.a.collider.value == shape || current->second.b.collider.value == shape)
                EndPair(current, reason, pending);
        }
    }
    void Touch(b2ShapeId a, b2ShapeId b, PhysicsPairKind2D kind, bool begin) {
        auto first = backendShapes.find(b2StoreShapeId(a)), second = backendShapes.find(b2StoreShapeId(b));
        if (first == backendShapes.end() || second == backendShapes.end()) return;
        auto key = Key(first->second, second->second, kind);
        auto it = pairs.find(key);
        if (!begin) {
            if (it != pairs.end()) EndPair(it, PhysicsEndReason2D::Separated, events);
        } else if (it == pairs.end()) {
            PhysicsEvent2D event;
            event.pair = kind;
            event.a = Endpoint(std::get<0>(key)); event.b = Endpoint(std::get<1>(key));
            event.step = steps; event.generation = generation;
            pairs.emplace(key, event);
            events.push_back(event);
            if (kind == PhysicsPairKind2D::Contact) ++contacts; else ++overlaps;
        }
    }
    void CollectEvents() {
        std::optional<TelemetryScope> timing;
        if (telemetry) timing.emplace(*telemetry, eventTime);
        const auto contact = b2World_GetContactEvents(world);
        const auto sensor = b2World_GetSensorEvents(world);
        // Ends precede fresh begins after teleport/filter edits on surviving shape identities.
        for (int i = 0; i < contact.endCount; ++i)
            Touch(contact.endEvents[i].shapeIdA, contact.endEvents[i].shapeIdB, PhysicsPairKind2D::Contact, false);
        for (int i = 0; i < sensor.endCount; ++i)
            Touch(sensor.endEvents[i].sensorShapeId, sensor.endEvents[i].visitorShapeId, PhysicsPairKind2D::Sensor, false);
        for (int i = 0; i < contact.beginCount; ++i)
            Touch(contact.beginEvents[i].shapeIdA, contact.beginEvents[i].shapeIdB, PhysicsPairKind2D::Contact, true);
        for (int i = 0; i < sensor.beginCount; ++i)
            Touch(sensor.beginEvents[i].sensorShapeId, sensor.beginEvents[i].visitorShapeId, PhysicsPairKind2D::Sensor, true);
    }
    struct RayQuery { const Impl* owner; bool sensors; std::optional<CollisionHit2D> hit; bool characters = true; };
    static float RayHit(b2ShapeId id, b2Pos point, b2Vec2 normal, float fraction, void* context) {
        auto& query = *static_cast<RayQuery*>(context);
        const auto* shape = static_cast<const Shape*>(b2Shape_GetUserData(id));
        if (shape->sensor && !query.sensors) return -1;
        if (shape->proxy && !query.characters) return -1;
        if (!query.hit || fraction < query.hit->fraction
            || (fraction == query.hit->fraction && shape->handle.value < query.hit->collider.value))
            query.hit = CollisionHit2D{shape->handle, {point.x * query.owner->units, point.y * query.owner->units},
                {normal.x, normal.y}, fraction, shape->sensor, {query.owner, shape->body}};
        return static_cast<float>(query.hit->fraction);
    }
    struct OverlapQuery { bool sensors; std::vector<ColliderHandle2D> hits; bool characters = true; };
    static bool OverlapHit(b2ShapeId id, void* context) {
        auto& query = *static_cast<OverlapQuery*>(context);
        const auto* shape = static_cast<const Shape*>(b2Shape_GetUserData(id));
        if (shape->proxy && !query.characters) return true;
        if (query.sensors || !shape->sensor) query.hits.push_back(shape->handle);
        return true;
    }
    struct MoverQuery { b2Pos origin; b2Capsule capsule; b2Vec2 delta; float fraction = 1; const std::set<std::uint64_t>* skipped = nullptr; };
    static bool MoverHit(b2ShapeId id, void* context) {
        if (b2Shape_IsSensor(id)) return true;
        auto& query = *static_cast<MoverQuery*>(context);
        if (query.skipped && query.skipped->contains(b2StoreShapeId(id))) return true;
        const auto transform = b2ToRelativeTransform(b2Body_GetTransform(b2Shape_GetBody(id)), query.origin);
        const b2Vec2 points[]{b2InvTransformPoint(transform, query.capsule.center1),
                              b2InvTransformPoint(transform, query.capsule.center2)};
        b2ShapeCastInput input{};
        input.proxy = b2MakeProxy(points, 2, query.capsule.radius);
        input.translation = b2InvRotateVector(transform.q, query.delta);
        input.maxFraction = query.fraction;
        input.canEncroach = true;
        b2CastOutput output{};
        switch (b2Shape_GetType(id)) {
        case b2_polygonShape: { const auto shape = b2Shape_GetPolygon(id); output = b2CastShapePolygon(&shape, &input); break; }
        case b2_circleShape: { const auto shape = b2Shape_GetCircle(id); output = b2CastShapeCircle(&shape, &input); break; }
        case b2_capsuleShape: { const auto shape = b2Shape_GetCapsule(id); output = b2CastShapeCapsule(&shape, &input); break; }
        default: break; // This adapter creates only these shape types.
        }
        if (output.hit && output.fraction > 0) query.fraction = std::min(query.fraction, output.fraction);
        return true;
    }
    float CastMover(b2Pos origin, const b2Capsule& capsule, b2Vec2 delta, b2QueryFilter filter,
                    const std::set<std::uint64_t>* skipped) const {
        if (sensorCount == 0 && !skipped) return b2World_CastMover(world, origin, &capsule, delta, filter);
        MoverQuery query{origin, capsule, delta, 1, skipped};
        const float x = capsule.radius, y = std::abs(capsule.center1.y) + capsule.radius;
        const b2AABB box{{-x + std::min(0.0f, delta.x), -y + std::min(0.0f, delta.y)},
                        {x + std::max(0.0f, delta.x), y + std::max(0.0f, delta.y)}};
        b2World_OverlapAABB(world, origin, box, filter, &MoverHit, &query);
        return query.fraction;
    }
    // Build and validate every geometry before creating a body, so bad authoring never reaches an assertion.
    struct Geometry { b2Polygon polygon{}; b2Circle circle{}; b2Capsule capsule{}; BodyShapeKind2D kind; };
    Geometry GeometryFor(const BodyShape2D& data) const {
        Geometry result{};
        result.kind = data.kind;
        const auto offset = Vector({data.offset.x, data.offset.y});
        const auto angle = Number(data.rotation);
        const auto rot = Rotation(angle);
        auto local = [&](b2Vec2 p) { return b2Add(offset, b2RotateVector(rot, p)); };
        switch (data.kind) {
        case BodyShapeKind2D::Box: {
            const auto half = Vector(data.halfSize);
            if (half.x <= 0 || half.y <= 0) throw std::invalid_argument("box half sizes must be positive");
            result.polygon = b2MakeOffsetBox(half.x, half.y, offset, rot);
            break;
        }
        case BodyShapeKind2D::Circle:
        case BodyShapeKind2D::Capsule: {
            const auto radius = Scalar(data.radius), half = Scalar(data.halfSegment);
            if (radius <= 0 || half < 0) throw std::invalid_argument("invalid radius or capsule segment");
            result.circle = {offset, radius};
            result.capsule = {local({0, -half}), local({0, half}), radius};
            break;
        }
        case BodyShapeKind2D::Polygon: {
            if (data.points.size() < 3 || data.points.size() > B2_MAX_POLYGON_VERTICES)
                throw std::invalid_argument("polygon requires 3..8 hull points");
            std::array<b2Vec2, B2_MAX_POLYGON_VERTICES> vertices{};
            for (std::size_t i = 0; i < data.points.size(); ++i)
                vertices[i] = local(Vector({data.points[i].x, data.points[i].y}));
            const auto hull = b2ComputeHull(vertices.data(), static_cast<int>(data.points.size()));
            if (hull.count != static_cast<int>(data.points.size()) || !b2ValidateHull(&hull))
                throw std::invalid_argument("points must form a nondegenerate convex hull");
            result.polygon = b2MakePolygon(&hull, 0);
            break;
        }
        default: throw std::invalid_argument("unknown body shape kind");
        }
        return result;
    }
};
CollisionWorld2D::CollisionWorld2D(double scale, Telemetry* metrics)
    : impl_(std::make_unique<Impl>(scale, metrics)) {}
CollisionWorld2D::~CollisionWorld2D() = default;

BodyHandle2D CollisionWorld2D::AddBody(pxPoint position, double rotation, const RigidBody2D& data,
                                     std::span<const BodyShape2D> input) {
    auto& p = *impl_;
    if (input.empty() || input.size() > 256) throw std::invalid_argument("body requires 1..256 shapes");
    auto def = b2DefaultBodyDef();
    switch (data.type) {
    case BodyType2D::Static: def.type = b2_staticBody; break;
    case BodyType2D::Kinematic: def.type = b2_kinematicBody; break;
    case BodyType2D::Dynamic: def.type = b2_dynamicBody; break;
    default: throw std::invalid_argument("unknown body type");
    }
    def.position = p.Position(position);
    def.rotation = p.Rotation(rotation);
    def.linearVelocity = p.Vector(data.initialVelocity);
    def.angularVelocity = p.Number(data.initialAngularVelocity);
    def.gravityScale = p.Number(data.gravityScale);
    def.linearDamping = p.Number(data.linearDamping);
    def.angularDamping = p.Number(data.angularDamping);
    if (data.linearDamping < 0 || data.angularDamping < 0 || p.Number(data.massOverride) < 0
        || (data.massOverride > 0 && data.massOverride < 0.000001))
        throw std::invalid_argument("damping and mass override must be nonnegative");
    def.motionLocks.angularZ = data.fixedRotation;
    def.isBullet = data.continuous;
    std::vector<Impl::Geometry> geometry;
    double computedMass = 0, area = 0;
    for (const auto& shape : input) {
        if (p.Number(shape.density) < 0 || p.Number(shape.friction) < 0
            || p.Number(shape.restitution) < 0 || shape.restitution > 1 || shape.category == 0)
            throw std::invalid_argument("invalid shape density, material or collision category");
        geometry.push_back(p.GeometryFor(shape));
        const auto& g = geometry.back();
        const auto density = shape.sensor ? 0.0f : p.Number(shape.density);
        if (g.kind == BodyShapeKind2D::Circle) computedMass += b2ComputeCircleMass(&g.circle, density).mass;
        else if (g.kind == BodyShapeKind2D::Capsule) computedMass += b2ComputeCapsuleMass(&g.capsule, density).mass;
        else computedMass += b2ComputePolygonMass(&g.polygon, density).mass;
        if (!shape.sensor) {
            if (g.kind == BodyShapeKind2D::Circle) area += b2ComputeCircleMass(&g.circle, 1).mass;
            else if (g.kind == BodyShapeKind2D::Capsule) area += b2ComputeCapsuleMass(&g.capsule, 1).mass;
            else area += b2ComputePolygonMass(&g.polygon, 1).mass;
        }
    }
    if (data.type == BodyType2D::Dynamic && (!std::isfinite(computedMass) || computedMass < 0.000001 || computedMass > 1000000))
        throw std::invalid_argument("dynamic body requires computed mass in [0.000001, 1000000] kg");
    const BodyHandle2D handle{&p, Identity()};
    auto& record = p.bodies.try_emplace(handle.value).first->second;
    record.area = area;
    record.body = b2CreateBody(p.world, &def);
    if (def.type == b2_staticBody) ++p.statics;
    try {
        record.shapes.reserve(input.size());
        for (std::size_t i = 0; i < input.size(); ++i) {
            const auto& dataShape = input[i];
            const auto& g = geometry[i];
            const ColliderHandle2D collider{&p, Identity()};
            auto& shapeRecord = p.shapes.try_emplace(collider.value).first->second;
            record.shapes.push_back(collider);
            shapeRecord.handle = collider;
            shapeRecord.body = handle.value;
            shapeRecord.sensor = dataShape.sensor;
            auto shape = b2DefaultShapeDef();
            shape.filter.categoryBits = dataShape.category;
            shape.filter.maskBits = dataShape.mask;
            shape.userData = &shapeRecord;
            shape.density = dataShape.sensor ? 0.0f : p.Number(dataShape.density);
            shape.isSensor = dataShape.sensor;
            shape.enableSensorEvents = true;
            shape.enableContactEvents = true;
            shape.material.friction = p.Number(dataShape.friction);
            shape.material.restitution = p.Number(dataShape.restitution);
            if (g.kind == BodyShapeKind2D::Circle)
                shapeRecord.shape = b2CreateCircleShape(record.body, &shape, &g.circle);
            else if (g.kind == BodyShapeKind2D::Capsule)
                shapeRecord.shape = b2CreateCapsuleShape(record.body, &shape, &g.capsule);
            else shapeRecord.shape = b2CreatePolygonShape(record.body, &shape, &g.polygon);
            if (dataShape.sensor) ++p.sensorCount;
            p.backendShapes.emplace(b2StoreShapeId(shapeRecord.shape), collider.value);
        }
        if (data.type == BodyType2D::Dynamic) {
            auto mass = b2Body_GetMassData(record.body);
            if (!std::isfinite(mass.mass) || mass.mass <= 0 || !std::isfinite(mass.rotationalInertia))
                throw std::invalid_argument("body has unusable computed mass");
            if (data.massOverride > 0) {
                mass.rotationalInertia *= static_cast<float>(data.massOverride / mass.mass);
                mass.mass = static_cast<float>(data.massOverride);
                b2Body_SetMassData(record.body, mass);
            }
        }
    } catch (...) { RemoveBody(handle); throw; }
    p.Count();
    return handle;
}
BodyHandle2D CollisionWorld2D::AddCharacterProxy(pxPoint center, double radius, double halfSegment, CollisionFilter2D filter) {
    ValidateMoverCapsule(radius, halfSegment);
    if (filter.category == 0) throw std::invalid_argument("collision category must be nonzero");
    auto& p = *impl_;
    auto def = b2DefaultBodyDef();
    def.type = b2_kinematicBody;
    def.position = p.Position(center);
    const BodyHandle2D handle{&p, Identity()};
    auto& record = p.bodies.try_emplace(handle.value).first->second;
    record.body = b2CreateBody(p.world, &def);
    const ColliderHandle2D collider{&p, Identity()};
    auto& shapeRecord = p.shapes.try_emplace(collider.value).first->second;
    record.shapes.push_back(collider);
    shapeRecord.handle = collider;
    shapeRecord.body = handle.value;
    shapeRecord.proxy = true;
    auto shape = b2DefaultShapeDef();
    shape.filter.categoryBits = filter.category;
    shape.filter.maskBits = filter.mask;
    shape.userData = &shapeRecord;
    shape.density = 0;
    shape.enableSensorEvents = false;
    shape.enableContactEvents = false;
    // Smaller than the character by the mover's touching tolerance, so a body the character only
    // touches is not pushed by the proxy: pushing stays the motor's bounded impulse.
    const auto half = p.Scalar(halfSegment);
    const b2Capsule capsule{{0, -half}, {0, half}, std::max(p.Scalar(radius - CapsuleSlop()), 0.011f)};
    shapeRecord.shape = b2CreateCapsuleShape(record.body, &shape, &capsule);
    p.backendShapes.emplace(b2StoreShapeId(shapeRecord.shape), collider.value);
    p.proxyShapes.insert(b2StoreShapeId(shapeRecord.shape));
    p.Count();
    return handle;
}
void CollisionWorld2D::PlaceCharacterProxy(BodyHandle2D proxy, pxPoint center) {
    const auto id = impl_->Get(proxy).body;
    b2Body_SetTransform(id, impl_->Position(center), b2Rot_identity);
}
bool CollisionWorld2D::ContainsBody(BodyHandle2D body) const {
    return body.owner == impl_.get() && impl_->bodies.contains(body.value);
}
JointHandle2D CollisionWorld2D::AddRevoluteJoint(BodyHandle2D a, BodyHandle2D b, const RevoluteJoint2D& definition) {
    auto& physics = *impl_;
    const auto bodyA = physics.Get(a).body;
    const auto bodyB = physics.Get(b).body;
    if (a == b || (b2Body_GetType(bodyA) != b2_dynamicBody && b2Body_GetType(bodyB) != b2_dynamicBody)) {
        throw std::invalid_argument("revolute joint requires two distinct bodies and at least one dynamic body");
    }

    auto joint = b2DefaultRevoluteJointDef();
    joint.base.bodyIdA = bodyA;
    joint.base.bodyIdB = bodyB;
    joint.base.localFrameA.p = physics.Position(definition.localAnchorA);
    joint.base.localFrameB.p = physics.Position(definition.localAnchorB);
    joint.base.collideConnected = definition.collideConnected;

    const JointHandle2D handle{&physics, Identity()};
    auto& record = physics.joints.emplace(handle.value, Impl::Joint{{}, a.value, b.value}).first->second;
    record.id = b2CreateRevoluteJoint(physics.world, &joint);
    if (!b2Joint_IsValid(record.id)) {
        physics.joints.erase(handle.value);
        throw std::runtime_error("could not create revolute joint");
    }
    return handle;
}

bool CollisionWorld2D::ContainsJoint(JointHandle2D joint) const {
    return joint.owner == impl_.get() && impl_->joints.contains(joint.value);
}

bool CollisionWorld2D::RemoveJoint(JointHandle2D joint) {
    if (!ContainsJoint(joint)) return false;
    b2DestroyJoint(impl_->joints.at(joint.value).id);
    impl_->joints.erase(joint.value);
    return true;
}

bool CollisionWorld2D::RemoveBody(BodyHandle2D body, PhysicsEndReason2D reason) {
    if (!ContainsBody(body)) return false;
    const auto& record = impl_->Get(body);
    if (b2Body_GetType(record.body) == b2_staticBody) --impl_->statics;
    for (auto handle : record.shapes) {
        impl_->EndShape(handle.value, reason);
        const auto& shape = impl_->shapes.at(handle.value);
        impl_->backendShapes.erase(b2StoreShapeId(shape.shape));
        impl_->proxyShapes.erase(b2StoreShapeId(shape.shape));
        if (shape.sensor) --impl_->sensorCount;
    }
    b2DestroyBody(record.body);
    std::erase_if(impl_->joints, [&](const auto& item) {
        return item.second.a == body.value || item.second.b == body.value;
    });
    for (auto shape : record.shapes) impl_->shapes.erase(shape.value);
    impl_->bodies.erase(body.value);
    impl_->Count();
    return true;
}
std::vector<ColliderHandle2D> CollisionWorld2D::BodyColliders(BodyHandle2D body) const { return impl_->Get(body).shapes; }
BodyMotion2D CollisionWorld2D::BodyMotion(BodyHandle2D body) const {
    const auto id = impl_->Get(body).body;
    const auto pos = b2Body_GetPosition(id);
    const auto velocity = b2Body_GetLinearVelocity(id);
    const auto rot = b2Body_GetRotation(id);
    return {{pos.x * impl_->units, pos.y * impl_->units}, std::atan2(static_cast<double>(rot.s), static_cast<double>(rot.c)),
        {velocity.x * impl_->units, velocity.y * impl_->units}, b2Body_GetAngularVelocity(id), b2Body_IsAwake(id)};
}
BodyMass2D CollisionWorld2D::BodyMass(BodyHandle2D body) const {
    const auto& record = impl_->Get(body);
    const auto mass = b2Body_GetMassData(record.body);
    return {mass.mass, mass.rotationalInertia * impl_->units * impl_->units,
        {mass.center.x * impl_->units, mass.center.y * impl_->units}, record.area};
}
std::vector<PhysicsContactPoint2D> CollisionWorld2D::BodyContacts(BodyHandle2D body) const {
    const auto id = impl_->Get(body).body;
    const int capacity = b2Body_GetContactCapacity(id);
    std::vector<b2ContactData> data(static_cast<std::size_t>(capacity));
    const int count = capacity ? b2Body_GetContactData(id, data.data(), capacity) : 0;
    std::vector<PhysicsContactPoint2D> result;
    for (int i = 0; i < count; ++i) {
        const auto& contact = data[static_cast<std::size_t>(i)];
        const auto first = impl_->backendShapes.find(b2StoreShapeId(contact.shapeIdA));
        const auto second = impl_->backendShapes.find(b2StoreShapeId(contact.shapeIdB));
        if (first == impl_->backendShapes.end() || second == impl_->backendShapes.end()) continue;
        auto a = impl_->Endpoint(first->second), b = impl_->Endpoint(second->second);
        if (a.sensor || b.sensor) continue;
        const auto centerA = b2Body_GetWorldCenter(b2Shape_GetBody(contact.shapeIdA));
        const auto centerB = b2Body_GetWorldCenter(b2Shape_GetBody(contact.shapeIdB));
        for (int j = 0; j < contact.manifold.pointCount; ++j) {
            const auto& point = contact.manifold.points[j];
            const auto pa = b2OffsetPos(centerA, point.anchorA), pb = b2OffsetPos(centerB, point.anchorB);
            auto normal = pxVec2{contact.manifold.normal.x, contact.manifold.normal.y};
            auto left = a, right = b;
            if (left.collider.value > right.collider.value) { std::swap(left, right); normal = -normal; }
            result.push_back({left, right, {(pa.x+pb.x)*0.5*impl_->units, (pa.y+pb.y)*0.5*impl_->units},
                              normal, point.separation*impl_->units,
                              std::max(0.0, static_cast<double>(point.totalNormalImpulse))*impl_->units, point.id});
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return std::tie(a.a.collider.value, a.b.collider.value, a.pointId)
             < std::tie(b.a.collider.value, b.b.collider.value, b.pointId);
    });
    return result;
}
BodyType2D CollisionWorld2D::BodyType(BodyHandle2D body) const {
    switch (b2Body_GetType(impl_->Get(body).body)) {
    case b2_dynamicBody: return BodyType2D::Dynamic;
    case b2_kinematicBody: return BodyType2D::Kinematic;
    default: return BodyType2D::Static;
    }
}
bool CollisionWorld2D::BodyEnabled(BodyHandle2D body) const { return b2Body_IsEnabled(impl_->Get(body).body); }
std::uint64_t CollisionWorld2D::BodyRevision(BodyHandle2D body) const { return impl_->Get(body).revision; }
pxPoint CollisionWorld2D::BodyLocalPoint(BodyHandle2D body, pxPoint point) const {
    const auto p = b2Body_GetLocalPoint(impl_->Get(body).body, impl_->Position(point));
    return {p.x * impl_->units, p.y * impl_->units};
}
pxPoint CollisionWorld2D::BodyWorldPoint(BodyHandle2D body, pxPoint point) const {
    const auto p = b2Body_GetWorldPoint(impl_->Get(body).body, impl_->Vector({point.x, point.y}));
    return {p.x * impl_->units, p.y * impl_->units};
}
pxVec2 CollisionWorld2D::BodyPointVelocity(BodyHandle2D body, pxPoint point) const {
    const auto v = b2Body_GetWorldPointVelocity(impl_->Get(body).body, impl_->Position(point));
    return {v.x * impl_->units, v.y * impl_->units};
}
std::vector<PhysicsDebugLine2D> CollisionWorld2D::DebugGeometry(std::uint32_t flags) const {
    std::vector<PhysicsDebugLine2D> lines;
    if ((flags & kPhysicsDebugAll2D) == 0) return lines;
    const auto enabled = [&](PhysicsDebug2D kind) { return (flags & static_cast<std::uint32_t>(kind)) != 0; };
    const auto point = [&](b2Pos p) { return pxPoint{p.x * impl_->units, p.y * impl_->units}; };
    const auto line = [&](pxPoint a, pxPoint b, PhysicsDebug2D kind, pxColorRgba color) {
        lines.push_back({a, b, kind, color});
    };
    const auto loop = [&](const std::vector<pxPoint>& points, PhysicsDebug2D kind, pxColorRgba color) {
        for (std::size_t i = 0; i < points.size(); ++i) line(points[i], points[(i + 1) % points.size()], kind, color);
    };
    for (const auto& [identity, record] : impl_->bodies) {
        (void)identity;
        const auto body = record.body;
        if (!b2Body_IsEnabled(body)) continue;
        // The character draws its own capsule; its proxy would only repeat it.
        if (impl_->shapes.at(record.shapes.front().value).proxy) continue;
        const bool dynamic = b2Body_GetType(body) == b2_dynamicBody;
        const bool awake = b2Body_IsAwake(body);
        const pxColorRgba stateColor = awake ? pxColorRgba{80, 240, 120} : pxColorRgba{130, 130, 150};
        const auto origin = point(b2Body_GetPosition(body));
        const auto center = point(b2Body_GetWorldCenter(body));
        if (enabled(PhysicsDebug2D::Origins)) {
            const auto x = point(b2Body_GetWorldPoint(body, {static_cast<float>(6 / impl_->units), 0}));
            const auto y = point(b2Body_GetWorldPoint(body, {0, static_cast<float>(6 / impl_->units)}));
            line(origin, x, PhysicsDebug2D::Origins, {255, 90, 90});
            line(origin, y, PhysicsDebug2D::Origins, {90, 255, 90});
        }
        if (dynamic && enabled(PhysicsDebug2D::Centers)) {
            line({center.x - 4, center.y - 4}, {center.x + 4, center.y + 4}, PhysicsDebug2D::Centers, {255, 150, 255});
            line({center.x - 4, center.y + 4}, {center.x + 4, center.y - 4}, PhysicsDebug2D::Centers, {255, 150, 255});
        }
        if (enabled(PhysicsDebug2D::Velocities)) {
            const auto v = b2Body_GetLinearVelocity(body);
            if (v.x != 0 || v.y != 0)
                line(center, {center.x + v.x * impl_->units * 0.25, center.y + v.y * impl_->units * 0.25}, PhysicsDebug2D::Velocities, {100, 220, 255});
        }
        if (dynamic && enabled(PhysicsDebug2D::Awake)) {
            loop({{origin.x, origin.y - 5}, {origin.x + 5, origin.y}, {origin.x, origin.y + 5}, {origin.x - 5, origin.y}}, PhysicsDebug2D::Awake, stateColor);
        }
        for (auto handle : record.shapes) {
            const auto& shape = impl_->shapes.at(handle.value);
            const auto kind = shape.sensor ? PhysicsDebug2D::Sensors : PhysicsDebug2D::Colliders;
            if (!enabled(kind)) continue;
            const auto color = shape.sensor ? pxColorRgba{240, 100, 230}
                : dynamic && enabled(PhysicsDebug2D::Awake) ? stateColor : pxColorRgba{100, 190, 255};
            const auto worldPoint = [&](b2Vec2 p) { return point(b2Body_GetWorldPoint(body, p)); };
            std::vector<pxPoint> outline;
            switch (b2Shape_GetType(shape.shape)) {
            case b2_polygonShape: {
                const auto polygon = b2Shape_GetPolygon(shape.shape);
                for (int i = 0; i < polygon.count; ++i) outline.push_back(worldPoint(polygon.vertices[i]));
                break;
            }
            case b2_circleShape: {
                const auto circle = b2Shape_GetCircle(shape.shape);
                const auto c = worldPoint(circle.center);
                const double radius = circle.radius * impl_->units;
                for (int i = 0; i < 32; ++i) {
                    const double angle = i * 2 * std::numbers::pi / 32;
                    outline.emplace_back(c.x + radius * std::cos(angle), c.y + radius * std::sin(angle));
                }
                break;
            }
            case b2_capsuleShape: {
                const auto capsule = b2Shape_GetCapsule(shape.shape);
                const auto a = worldPoint(capsule.center1), b = worldPoint(capsule.center2);
                const double axis = std::atan2(b.y - a.y, b.x - a.x), radius = capsule.radius * impl_->units;
                for (int i = 0; i <= 16; ++i) {
                    const double angle = axis + std::numbers::pi / 2 + i * std::numbers::pi / 16;
                    outline.emplace_back(a.x + radius * std::cos(angle), a.y + radius * std::sin(angle));
                }
                for (int i = 0; i <= 16; ++i) {
                    const double angle = axis - std::numbers::pi / 2 + i * std::numbers::pi / 16;
                    outline.emplace_back(b.x + radius * std::cos(angle), b.y + radius * std::sin(angle));
                }
                break;
            }
            default: break;
            }
            loop(outline, kind, color);
        }
        if (enabled(PhysicsDebug2D::Contacts)) {
            std::vector<b2ContactData> contacts(static_cast<std::size_t>(b2Body_GetContactCapacity(body)));
            const int count = b2Body_GetContactData(body, contacts.data(), static_cast<int>(contacts.size()));
            for (int i = 0; i < count; ++i) {
                const auto& contact = contacts[static_cast<std::size_t>(i)];
                // Each pair belongs to two bodies; emit it only from shape A's owner.
                if (b2StoreBodyId(b2Shape_GetBody(contact.shapeIdA)) != b2StoreBodyId(body)) continue;
                const auto c = b2Body_GetWorldCenter(body);
                const auto normal = contact.manifold.normal;
                for (int j = 0; j < contact.manifold.pointCount; ++j) {
                    const auto anchor = contact.manifold.points[j].anchorA;
                    const auto start = point(b2OffsetPos(c, anchor));
                    line(start, {start.x + normal.x * 12, start.y + normal.y * 12}, PhysicsDebug2D::Contacts, {255, 230, 70});
                }
            }
        }
    }
    return lines;
}

void CollisionWorld2D::SetBodyVelocity(BodyHandle2D body, pxVec2 velocity, double angular) {
    const auto id = impl_->Get(body).body;
    const auto v = impl_->Vector(velocity);
    const auto a = impl_->Number(angular);
    b2Body_SetLinearVelocity(id, v);
    b2Body_SetAngularVelocity(id, a);
    b2Body_SetAwake(id, true);
}
void CollisionWorld2D::TeleportBody(BodyHandle2D body, pxPoint position, double rotation, bool clear) {
    const auto id = impl_->Get(body).body;
    const auto p = impl_->Position(position);
    const auto r = impl_->Rotation(rotation);
    for (auto collider : impl_->Get(body).shapes) impl_->EndShape(collider.value, PhysicsEndReason2D::Teleported);
    b2Body_SetTransform(id, p, r);
    ++impl_->bodies.at(body.value).revision;
    if (clear) { b2Body_SetLinearVelocity(id, {0, 0}); b2Body_SetAngularVelocity(id, 0); }
    b2Body_SetAwake(id, true);
}
void CollisionWorld2D::ApplyForce(BodyHandle2D body, pxVec2 force, pxPoint point) {
    const auto id = impl_->Get(body).body;
    const auto f = impl_->Vector(force);
    const auto p = impl_->Position(point);
    b2Body_ApplyForce(id, f, p, true);
}
void CollisionWorld2D::ApplyImpulse(BodyHandle2D body, pxVec2 impulse, pxPoint point) {
    const auto id = impl_->Get(body).body;
    const auto i = impl_->Vector(impulse);
    const auto p = impl_->Position(point);
    b2Body_ApplyLinearImpulse(id, i, p, true);
}
void CollisionWorld2D::ApplyTorque(BodyHandle2D body, double torque) {
    b2Body_ApplyTorque(impl_->Get(body).body, impl_->Number(torque / (impl_->units * impl_->units)), true);
}
void CollisionWorld2D::ApplyAngularImpulse(BodyHandle2D body, double impulse) {
    b2Body_ApplyAngularImpulse(impl_->Get(body).body, impl_->Number(impulse / (impl_->units * impl_->units)), true);
}
void CollisionWorld2D::SetGravity(pxVec2 gravity) {
    const auto vector = impl_->Vector(gravity);
    if (impl_->gravity == gravity) return;
    b2World_SetGravity(impl_->world, vector);
    impl_->gravity = gravity;
    // A world edit must reach resting bodies, but unchanged per-tick sync must preserve sleep.
    for (const auto& [identity, body] : impl_->bodies) {
        (void)identity;
        if (b2Body_GetType(body.body) == b2_dynamicBody) b2Body_SetAwake(body.body, true);
    }
}
void CollisionWorld2D::StepBodies(double delta, int substeps) {
    Finite(delta);
    if (delta <= 0 || delta > 0.1 || substeps < 1 || substeps > 32)
        throw std::invalid_argument("body step requires delta in (0, 0.1] and 1..32 substeps");
    impl_->events.clear();
    impl_->events.swap(impl_->pending);
    impl_->pending.clear();
    ++impl_->steps;
    for (auto& event : impl_->events) event.step = impl_->steps;
    {
        std::optional<TelemetryScope> timing;
        if (impl_->telemetry) timing.emplace(*impl_->telemetry, impl_->stepTime);
        b2World_Step(impl_->world, static_cast<float>(delta), substeps);
    }
    impl_->CollectEvents();
    impl_->Count();
}
ColliderHandle2D CollisionWorld2D::AddBox(pxPoint center, pxVec2 size, double angle, CollisionFilter2D filter) {
    BodyShape2D shape;
    shape.halfSize = size; shape.category = filter.category; shape.mask = filter.mask;
    RigidBody2D body; body.type = BodyType2D::Static;
    return BodyColliders(AddBody(center, angle, body, {&shape, 1})).front();
}
ColliderHandle2D CollisionWorld2D::AddCircle(pxPoint center, double radius, CollisionFilter2D filter) {
    BodyShape2D shape; shape.kind = BodyShapeKind2D::Circle;
    shape.radius = radius; shape.category = filter.category; shape.mask = filter.mask;
    RigidBody2D body; body.type = BodyType2D::Static;
    return BodyColliders(AddBody(center, 0, body, {&shape, 1})).front();
}
ColliderHandle2D CollisionWorld2D::AddPolygon(pxPoint center, std::span<const pxPoint> points, double angle, CollisionFilter2D filter) {
    BodyShape2D shape; shape.kind = BodyShapeKind2D::Polygon;
    shape.points.assign(points.begin(), points.end()); shape.category = filter.category; shape.mask = filter.mask;
    RigidBody2D body; body.type = BodyType2D::Static;
    return BodyColliders(AddBody(center, angle, body, {&shape, 1})).front();
}
bool CollisionWorld2D::Contains(ColliderHandle2D collider) const {
    return collider.owner == impl_.get() && impl_->shapes.contains(collider.value);
}
bool CollisionWorld2D::Remove(ColliderHandle2D collider, PhysicsEndReason2D reason) {
    if (!Contains(collider)) return false;
    // Compatibility: legacy removal owns the whole body. Compound shapes are removed through RemoveBody.
    return RemoveBody({impl_.get(), impl_->Get(collider).body}, reason);
}
void CollisionWorld2D::SetTransform(ColliderHandle2D collider, pxPoint position, double rotation) {
    TeleportBody({impl_.get(), impl_->Get(collider).body}, position, rotation, false);
}
std::size_t CollisionWorld2D::Size() const { return impl_->shapes.size(); }
CollisionMaterial2D CollisionWorld2D::Material(ColliderHandle2D collider) const {
    const auto shape = impl_->Get(collider).shape;
    return {b2Shape_GetFriction(shape), b2Shape_GetRestitution(shape)};
}
pxVec2 CollisionWorld2D::Gravity() const { return impl_->gravity; }
bool CollisionWorld2D::OverlapsCircle(pxPoint center, double radius, CollisionFilter2D filter) const {
    const auto r = impl_->Scalar(radius);
    if (r <= 0) throw std::invalid_argument("overlap circle radius must be positive");
    const b2Vec2 point{0, 0};
    const auto proxy = b2MakeProxy(&point, 1, r);
    Impl::OverlapQuery query{false, {}, filter.characters};
    b2World_OverlapShape(impl_->world, impl_->Position(center), &proxy, Filter(filter), &Impl::OverlapHit, &query);
    return !query.hits.empty();
}
std::optional<CollisionHit2D> CollisionWorld2D::CircleCast(pxPoint origin, double radius, pxVec2 translation,
                                                        CollisionFilter2D filter) const {
    const auto r = impl_->Scalar(radius);
    if (r <= 0) throw std::invalid_argument("circle cast radius must be positive");
    const b2Vec2 point{0, 0};
    const auto proxy = b2MakeProxy(&point, 1, r);
    Impl::RayQuery query{impl_.get(), false, {}, filter.characters};
    b2World_CastShape(impl_->world, impl_->Position(origin), &proxy, impl_->Vector(translation), Filter(filter), &Impl::RayHit, &query);
    return query.hit;
}
std::optional<CollisionHit2D> CollisionWorld2D::RayCast(pxPoint origin, pxVec2 translation,
                                                       CollisionFilter2D filter, bool includeSensors) const {
    std::optional<TelemetryScope> timing;
    if (impl_->telemetry) timing.emplace(*impl_->telemetry, impl_->rayTime);
    impl_->Count();
    Impl::RayQuery query{impl_.get(), includeSensors, {}, filter.characters};
    b2World_CastRay(impl_->world, impl_->Position(origin), impl_->Vector(translation), Filter(filter), &Impl::RayHit, &query);
    return query.hit;
}
std::vector<ColliderHandle2D> CollisionWorld2D::OverlapBox(pxPoint center, pxVec2 halfSize,
                                                        CollisionFilter2D filter, bool includeSensors) const {
    const auto half = impl_->Vector(halfSize);
    if (half.x <= 0 || half.y <= 0) throw std::invalid_argument("overlap box half sizes must be positive");
    const auto box = b2MakeBox(half.x, half.y);
    const auto proxy = b2MakeProxy(box.vertices, box.count, box.radius);
    Impl::OverlapQuery query{includeSensors, {}, filter.characters};
    b2World_OverlapShape(impl_->world, impl_->Position(center), &proxy, Filter(filter), &Impl::OverlapHit, &query);
    std::sort(query.hits.begin(), query.hits.end(), [](auto a, auto b) { return a.value < b.value; });
    return query.hits;
}
void CollisionWorld2D::SetBodyEnabled(BodyHandle2D body, bool enabled) {
    const auto& data = impl_->Get(body);
    if (b2Body_IsEnabled(data.body) == enabled) return;
    ++impl_->bodies.at(body.value).revision;
    if (enabled) b2Body_Enable(data.body);
    else {
        for (auto shape : data.shapes) impl_->EndShape(shape.value, PhysicsEndReason2D::Disabled);
        b2Body_Disable(data.body);
    }
}
void CollisionWorld2D::SetCollisionFilter(ColliderHandle2D collider, CollisionFilter2D filter) {
    if (filter.category == 0) throw std::invalid_argument("collision category must be nonzero");
    const auto& shape = impl_->Get(collider);
    auto current = b2Shape_GetFilter(shape.shape);
    if (current.categoryBits == filter.category && current.maskBits == filter.mask) return;
    impl_->EndShape(collider.value, PhysicsEndReason2D::FilterChanged);
    current.categoryBits = filter.category; current.maskBits = filter.mask;
    b2Shape_SetFilter(shape.shape, current);
    ++impl_->bodies.at(shape.body).revision;
    b2Body_SetAwake(impl_->Get(BodyHandle2D{impl_.get(), shape.body}).body, true);
}
std::span<const PhysicsEvent2D> CollisionWorld2D::Events() const { return impl_->events; }
PhysicsStats2D CollisionWorld2D::Stats() const {
    return {impl_->bodies.size(), impl_->shapes.size(), impl_->sensorCount, impl_->contacts,
        impl_->overlaps, b2World_GetAwakeBodyCount(impl_->world)};
}
std::uint64_t CollisionWorld2D::Generation() const { return impl_->generation; }
bool CollisionWorld2D::NeedsSimulation() const {
    // Proxies only stop moving bodies; with nothing else in motion there is nothing to solve.
    return impl_->bodies.size() > impl_->statics + impl_->proxyShapes.size() || impl_->sensorCount > 0 || !impl_->pending.empty();
}
void CollisionWorld2D::Reset() {
    while (!impl_->bodies.empty()) RemoveBody({impl_.get(), impl_->bodies.begin()->first}, PhysicsEndReason2D::Reset);
    impl_->events.clear();
    impl_->events.swap(impl_->pending);
    impl_->pending.clear();
    impl_->steps = 0;
    impl_->generation = Identity();
    impl_->Count();
}

void CollisionWorld2D::ValidateMoverCapsule(double radius, double halfSegment) const {
    ValidateMoverCapsule(radius, halfSegment, impl_->units);
}
void CollisionWorld2D::ValidateMoverCapsule(double radius, double halfSegment, double units) {
    Finite(units);
    if (units < 0.001 || units > 1000000) throw std::invalid_argument("unitsPerMeter must be in [0.001, 1000000]");
    Finite(radius);
    Finite(halfSegment);
    if (std::abs(radius / units) > 1000000 || std::abs(halfSegment / units) > 1000000)
        throw std::invalid_argument("physics scalar exceeds supported range");
    const float r = static_cast<float>(radius / units), half = static_cast<float>(halfSegment / units);
    // Box2D 3.2.0's mover queries require radius > 2 * B2_LINEAR_SLOP (0.01 m).
    // Check the converted float too: rounding a barely larger double can reach the assertion.
    if (r <= 0.01f)
        throw std::invalid_argument(std::format("capsule radius must exceed {} world units at {} units per meter; increase the motor radius", 0.01 * units, units));
    if (half < 0 || halfSegment < 0) throw std::invalid_argument("capsule half segment must be nonnegative");
}

double CollisionWorld2D::CapsuleSlop() const { return 0.0051 * impl_->units; }
std::vector<CapsuleContact2D> CollisionWorld2D::CapsuleContacts(pxPoint center, double radius, double halfSegment,
                                                            CollisionFilter2D filter) const {
    ValidateMoverCapsule(radius, halfSegment);
    const auto origin = impl_->Position(center);
    const b2Capsule capsule{{0, -impl_->Scalar(halfSegment)}, {0, impl_->Scalar(halfSegment)}, impl_->Scalar(radius)};
    Planes planes;
    planes.skipped = impl_->Skipped(filter);
    b2World_CollideMover(impl_->world, origin, &capsule, Filter(filter), &CollectPlane, &planes);
    if (planes.overflow) throw std::runtime_error("capsule contact plane capacity exceeded");
    std::vector<CapsuleContact2D> result;
    result.reserve(static_cast<std::size_t>(planes.count));
    for (int i = 0; i < planes.count; ++i) {
        const auto found = impl_->backendShapes.find(b2StoreShapeId(planes.shapes[i]));
        if (found == impl_->backendShapes.end()) continue;
        const auto& shape = impl_->shapes.at(found->second);
        const auto point = b2OffsetPos(origin, planes.points[i]);
        const auto normal = planes.values[i].plane.normal;
        result.push_back({shape.handle, {impl_.get(), shape.body}, {point.x * impl_->units, point.y * impl_->units},
            {normal.x, normal.y}, b2PlaneSeparation(planes.values[i].plane, {0, 0}) * impl_->units});
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.collider.value < b.collider.value; });
    return result;
}
CapsuleMotion2D CollisionWorld2D::MoveCapsule(pxPoint center, double radius, double halfSegment,
                                             pxVec2 translation, pxVec2 velocity, double minGroundNormal,
                                             CollisionFilter2D filter) const {
    std::optional<TelemetryScope> timing;
    if (impl_->telemetry) timing.emplace(*impl_->telemetry, impl_->moveTime);
    impl_->Count();
    ValidateMoverCapsule(radius, halfSegment);
    const float r = impl_->Scalar(radius), half = impl_->Scalar(halfSegment);
    Finite(minGroundNormal);
    if (r <= 0 || half < 0 || minGroundNormal <= 0 || minGroundNormal > 1)
        throw std::invalid_argument("invalid capsule or ground threshold");
    b2Pos position = impl_->Position(center);
    const auto delta = impl_->Vector(translation);
    const auto target = b2OffsetPos(position, delta);
    const auto initialVelocity = impl_->Vector(velocity);
    const b2Capsule capsule{{0, -half}, {0, half}, r};
    const auto query = Filter(filter);
    const auto* skipped = impl_->Skipped(filter);
    Planes planes;
    planes.skipped = skipped;
    int iterations = 0;
    auto collect = [&] {
        planes.count = 0;
        b2World_CollideMover(impl_->world, position, &capsule, query, &CollectPlane, &planes);
        if (planes.overflow) throw std::runtime_error("capsule contact plane capacity exceeded");
    };
    for (int pass = 0; pass < 8; ++pass) {
        collect();
        const b2Vec2 remaining{static_cast<float>(target.x - position.x), static_cast<float>(target.y - position.y)};
        const auto solve = b2SolvePlanes(remaining, planes.values.data(), planes.count);
        iterations += solve.iterationCount;
        const float fraction = impl_->CastMover(position, capsule, solve.delta, query, skipped);
        const auto advance = b2MulSV(fraction, solve.delta);
        position = b2OffsetPos(position, advance);
        if (b2LengthSquared(advance) < 1e-10f) break;
    }
    collect();
    // A fresh contact query has no solver push history. Clip only touching planes;
    // otherwise b2ClipVector sees zero pushes and keeps velocity into a wall.
    // Box2D's plane solver permits 0.005 m of penetration to prevent jitter.
    for (int i = 0; i < planes.count; ++i) {
        if (b2PlaneSeparation(planes.values[i].plane, {0, 0}) <= 0.0051f)
            planes.values[i].push = 1.0f;
    }
    const auto clipped = b2ClipVector(initialVelocity, planes.values.data(), planes.count);
    CapsuleMotion2D result;
    result.position = {position.x * impl_->units, position.y * impl_->units};
    result.velocity = {clipped.x * impl_->units, clipped.y * impl_->units};
    result.planeCount = planes.count;
    result.solverIterations = iterations;
    for (int i = 0; i < planes.count; ++i) {
        const auto normal = planes.values[i].plane.normal;
        if (planes.values[i].push > 0 && normal.y <= -minGroundNormal && b2Dot(initialVelocity, normal) <= 0.001f) {
            if (!result.grounded || normal.y < result.groundNormal.y) result.groundNormal = {normal.x, normal.y};
            result.grounded = true;
        }
    }
    if (impl_->telemetry) impl_->telemetry->SetGauge(impl_->iterationCount, iterations);
    return result;
}
} // namespace pixie
