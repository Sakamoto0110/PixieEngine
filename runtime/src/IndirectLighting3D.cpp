#include "IndirectLighting3D.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <utility>

namespace pixie {
namespace {

using Clock = std::chrono::steady_clock;
using Vec = pxVec3f;
using Coord = glm::ivec3;
constexpr float kPi = 3.14159265f;
constexpr float kOffset = 0.035f;
constexpr std::array<Vec, 6> kFaces{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};

double Milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

float Unit(float value, float fallback, float minimum, float maximum) {
    return std::isfinite(value) ? std::clamp(value, minimum, maximum) : fallback;
}

struct Key {
    const void* world;
    const GIRequest3D* request;
    std::uint64_t revision;
    GIAlgorithm3D algorithm;
    int bounces, resolution;
    Vec minimum, maximum;
    float spacing, visibility;
    bool operator==(const Key&) const = default;
};

Key SnapshotKey(const GIRequest3D& request, const void* world) {
    const auto& s = request.settings;
    return {world, &request, request.revision, s.algorithm, std::clamp(s.BounceCount, 1, 4),
            std::clamp(s.ProbeResolution, 4, 16), request.minimum, request.maximum,
            Unit(s.ProbeSpacing, 1.5f, 0.5f, 8.0f), Unit(s.VisibilityWeighting, 1.0f, 0.0f, 1.0f)};
}

struct Box {
    Vec minimum{std::numeric_limits<float>::max()};
    Vec maximum{-std::numeric_limits<float>::max()};

    void Include(Vec point) {
        minimum = glm::min(minimum, point);
        maximum = glm::max(maximum, point);
    }

    bool Intersects(Vec origin, Vec inverse, float limit) const {
        const Vec a = (minimum - origin) * inverse;
        const Vec b = (maximum - origin) * inverse;
        const Vec near = glm::min(a, b);
        const Vec far = glm::max(a, b);
        return std::max({near.x, near.y, near.z, 0.0f}) <= std::min({far.x, far.y, far.z, limit});
    }
};

struct Triangle {
    Vec origin, edge1, edge2, diffuse, normal, center;
    Box bounds;
};

struct Hit {
    float distance;
    const Triangle* triangle = nullptr;
};

class RayTree {
public:
    void Build(const std::vector<GISurface3D>& surfaces) {
        std::size_t count = 0;
        for (const auto& surface : surfaces) count += surface.mesh->triangles.size();
        triangles_.reserve(count);
        for (const auto& surface : surfaces) {
            const auto& mesh = *surface.mesh;
            const auto position = [&](std::uint32_t i) {
                return Vec(surface.transform * pxVec4f(mesh.vertices[i].position, 1.0f));
            };
            const float winding = glm::determinant(glm::mat3(surface.transform)) < 0.0f ? -1.0f : 1.0f;
            for (const auto& t : mesh.triangles) {
                const auto a = position(t.a), b = position(t.b), c = position(t.c);
                const auto normal = glm::cross(b - a, c - a);
                const auto length = glm::length(normal);
                if (length < 0.000001f || !std::isfinite(length)) continue;
                Triangle face{a, b - a, c - a, glm::clamp(surface.diffuse, Vec(0), Vec(1)),
                              normal * (winding / length), (a + b + c) / 3.0f, {}};
                face.bounds.Include(a);
                face.bounds.Include(b);
                face.bounds.Include(c);
                triangles_.push_back(face);
            }
        }
        if (!triangles_.empty()) Divide(0, triangles_.size());
    }

    Hit Cast(Vec origin, Vec direction, float distance) const {
        Hit hit{distance};
        if (nodes_.empty()) return hit;
        Vec inverse;
        for (int axis = 0; axis < 3; ++axis)
            inverse[axis] = std::abs(direction[axis]) > 1e-9f ? 1.0f / direction[axis] : 1e9f;
        Visit(0, origin, direction, inverse, hit);
        return hit;
    }

    std::size_t Bytes() const {
        return triangles_.capacity() * sizeof(Triangle) + nodes_.capacity() * sizeof(Node);
    }

private:
    struct Node {
        Box bounds;
        std::size_t first, last, right = 0;
    };

    void Divide(std::size_t first, std::size_t last) {
        Box bounds, centers;
        for (auto i = first; i < last; ++i) {
            bounds.Include(triangles_[i].bounds.minimum);
            bounds.Include(triangles_[i].bounds.maximum);
            centers.Include(triangles_[i].center);
        }
        const auto index = nodes_.size();
        nodes_.push_back({bounds, first, last});
        if (last - first <= 8) return;
        const auto extent = centers.maximum - centers.minimum;
        int axis = extent.x > extent.y ? 0 : 1;
        if (extent.z > extent[axis]) axis = 2;
        const auto middle = first + (last - first) / 2;
        std::nth_element(triangles_.begin() + first, triangles_.begin() + middle, triangles_.begin() + last,
            [axis](const Triangle& a, const Triangle& b) { return a.center[axis] < b.center[axis]; });
        Divide(first, middle);
        nodes_[index].right = nodes_.size();
        Divide(middle, last);
    }

    void Visit(std::size_t index, Vec o, Vec d, Vec inverse, Hit& closest) const {
        const auto& node = nodes_[index];
        if (!node.bounds.Intersects(o, inverse, closest.distance)) return;
        if (node.right) {
            Visit(index + 1, o, d, inverse, closest);
            Visit(node.right, o, d, inverse, closest);
            return;
        }
        for (auto i = node.first; i < node.last; ++i) {
            const auto& t = triangles_[i];
            const Vec p = glm::cross(d, t.edge2);
            const float determinant = glm::dot(t.edge1, p);
            if (std::abs(determinant) < 1e-7f) continue;
            const Vec relative = o - t.origin;
            const float u = glm::dot(relative, p) / determinant;
            if (u < 0.0f || u > 1.0f) continue;
            const Vec q = glm::cross(relative, t.edge1);
            const float v = glm::dot(d, q) / determinant;
            if (v < 0.0f || u + v > 1.0f) continue;
            const float depth = glm::dot(t.edge2, q) / determinant;
            if (depth > 0.0001f && depth < closest.distance) closest = {depth, &t};
        }
    }

    std::vector<Triangle> triangles_;
    std::vector<Node> nodes_;
};

struct Cell {
    std::array<Vec, 6> light{Vec(0), Vec(0), Vec(0), Vec(0), Vec(0), Vec(0)};
    std::array<float, 6> distance{};
};

struct Vpl {
    Vec position, normal, flux, diffuse;
    float area;
};

struct Snapshot {
    Key key;
    std::vector<GISurface3D> geometry;
    std::vector<Light3D> lights;
    Clock::time_point started = Clock::now();
};

struct Volume {
    Coord size;
    Vec origin;
    float spacing;
    std::vector<pxVec4f> texels;
};

Vec BasisRight(Vec normal) {
    const Vec reference = std::abs(normal.y) < 0.9f ? Vec(0, 1, 0) : Vec(1, 0, 0);
    return glm::normalize(glm::cross(normal, reference));
}

Vec Sphere(float phase, float y) {
    const auto radius = std::sqrt(std::max(0.0f, 1.0f - y * y));
    return {radius * std::cos(phase), y, radius * std::sin(phase)};
}

Vec Incident(const Light3D& light, Vec position, Vec& direction, float& distance) {
    if (light.kind == LightKind3D::Directional) {
        direction = -glm::normalize(Vec(light.direction));
        distance = 1000.0f;
        return light.color * light.intensity;
    }
    const Vec offset = Vec(light.position) - position;
    distance = glm::length(offset);
    if (distance < 0.001f || distance >= light.range) return Vec(0);
    direction = offset / distance;
    const float falloff = 1.0f - distance / light.range;
    float cone = 1.0f;
    if (light.kind == LightKind3D::Spot) {
        const float inner = std::cos(glm::radians(light.innerAngleDegrees));
        const float outer = std::cos(glm::radians(light.outerAngleDegrees));
        cone = glm::smoothstep(outer, inner, glm::dot(-direction, glm::normalize(Vec(light.direction))));
    }
    return light.color * (light.intensity * falloff * falloff * cone);
}

class Solve {
public:
    explicit Solve(Snapshot snapshot) : snapshot_(std::move(snapshot)) {
        const auto& key = snapshot_.key;
        const Vec extent = key.maximum - key.minimum;
        spacing_ = std::max({key.spacing, extent.x / 63.0f, extent.y / 23.0f, extent.z / 63.0f});
        origin_ = key.minimum;
        size_ = Coord(glm::ceil(extent / spacing_)) + 1;
        count_ = std::size_t(size_.x) * size_.y * size_.z;
        field_.resize(count_);
        if (key.algorithm != GIAlgorithm3D::IrradianceProbes) {
            scratch_.resize(count_);
            frontier_.resize(count_);
        }
        captureSteps_ = snapshot_.lights.size() * std::size_t(key.resolution * key.resolution);
    }

    GIStatistics3D Tick(double budget) {
        const auto start = Clock::now();
        std::size_t updated = 0;
        rays_ = 0;
        do {
            switch (stage_) {
                case Stage::Geometry:
                    tree_.Build(snapshot_.geometry);
                    stage_ = Stage::Visibility;
                    break;
                case Stage::Visibility: UpdateVisibility(); break;
                case Stage::Capture: Capture(); break;
                case Stage::Transport: Transport(); ++updated; break;
                case Stage::Pack: Pack(); break;
                case Stage::Done: break;
            }
        } while (stage_ != Stage::Done && Milliseconds(start) < budget);
        GIStatistics3D stats;
        stats.GIUpdateTimeMs = Milliseconds(start);
        stats.ProbesUpdatedPerFrame = updated;
        stats.GIRaysTraced = rays_;
        stats.GIVirtualPointLights = vpls_.size();
        stats.GIConvergenceTimeMs = Milliseconds(snapshot_.started);
        stats.GIMemoryUsage = Memory();
        stats.progress = Progress();
        stats.converged = stage_ == Stage::Done;
        return stats;
    }

    std::optional<Volume> TakeVolume() { return std::move(volume_); }

private:
    enum class Stage { Geometry, Visibility, Capture, Transport, Pack, Done };

    Coord Coordinate(std::size_t index) const {
        const auto plane = std::size_t(size_.x) * size_.y;
        return {index % size_.x, (index % plane) / size_.x, index / plane};
    }

    std::size_t Index(Coord p) const {
        return std::size_t(p.x) + std::size_t(size_.x) * (std::size_t(p.y) + std::size_t(size_.y) * p.z);
    }

    bool Inside(Coord p) const {
        return glm::all(glm::greaterThanEqual(p, Coord(0))) && glm::all(glm::lessThan(p, size_));
    }

    Vec Position(std::size_t index) const { return origin_ + Vec(Coordinate(index)) * spacing_; }

    Hit Cast(Vec origin, Vec direction, float limit) {
        ++rays_;
        return tree_.Cast(origin, direction, limit);
    }

    Vec Direct(Vec position, Vec normal) {
        Vec result(0);
        for (const auto& light : snapshot_.lights) {
            Vec direction(0);
            float distance = 0;
            const Vec radiance = Incident(light, position, direction, distance);
            const float cosine = glm::dot(normal, direction);
            if (cosine <= 0.0f || glm::all(glm::lessThanEqual(radiance, Vec(0.00001f)))) continue;
            if (!Cast(position + normal * kOffset, direction, distance - kOffset).triangle)
                result += radiance * cosine;
        }
        return result;
    }

    Vec Trace(Vec origin, Vec direction, int bounces, float phase) {
        const auto hit = Cast(origin, direction, spacing_ * 12.0f);
        if (!hit.triangle) return Vec(0);
        const auto& face = *hit.triangle;
        const auto normal = face.normal;
        if (glm::dot(normal, direction) >= 0.0f) return Vec(0);
        const auto position = origin + direction * hit.distance;
        Vec outgoing = Direct(position, normal) * face.diffuse;
        if (bounces > 1) {
            const Vec right = BasisRight(normal);
            const Vec up = glm::cross(normal, right);
            const float radial = std::sqrt(0.5f + 0.45f * std::sin(phase * 0.91f));
            const auto next = (right * std::cos(phase) + up * std::sin(phase)) * radial +
                              normal * std::sqrt(1.0f - radial * radial);
            outgoing += Trace(position + normal * kOffset, next, bounces - 1, phase + 1.77f) * face.diffuse;
        }
        return outgoing;
    }

    void UpdateVisibility() {
        auto& cell = field_[cursor_];
        const auto point = Position(cursor_);
        for (std::size_t face = 0; face < kFaces.size(); ++face) {
            const auto hit = Cast(point, kFaces[face], spacing_ * 1.8f);
            cell.distance[face] = hit.distance;
        }
        if (++cursor_ != count_) return;
        cursor_ = 0;
        stage_ = snapshot_.key.algorithm == GIAlgorithm3D::IrradianceProbes || !captureSteps_ ?
            Stage::Transport : Stage::Capture;
    }

    void Capture() {
        const auto& key = snapshot_.key;
        const auto resolution = key.resolution;
        const auto texels = std::size_t(resolution * resolution);
        const auto& light = snapshot_.lights[cursor_ / texels];
        const float u = (float(cursor_ % resolution) + 0.5f) / float(resolution) * 2.0f - 1.0f;
        const float v = (float((cursor_ % texels) / resolution) + 0.5f) / float(resolution) * 2.0f - 1.0f;
        Vec direction, from(light.position);
        float limit = light.range, projectionArea;
        if (light.kind == LightKind3D::Directional) {
            direction = glm::normalize(Vec(light.direction));
            const auto right = BasisRight(direction), up = glm::cross(direction, right);
            const Vec half = (key.maximum - key.minimum) * 0.5f;
            const float width = glm::dot(glm::abs(right), half), height = glm::dot(glm::abs(up), half);
            const float depth = glm::length(half) + 2.0f;
            from = (key.maximum + key.minimum) * 0.5f - direction * depth + u * width * right + v * height * up;
            limit = 2.0f * depth;
            projectionArea = 4.0f * width * height / float(texels);
        } else if (light.kind == LightKind3D::Spot) {
            const auto forward = glm::normalize(Vec(light.direction));
            const auto right = BasisRight(forward), up = glm::cross(forward, right);
            const float tangent = std::tan(glm::radians(light.outerAngleDegrees));
            direction = glm::normalize(forward + tangent * (u * right + v * up));
            projectionArea = 4.0f * tangent * tangent *
                std::pow(glm::dot(direction, forward), 3.0f) / float(texels);
        } else {
            direction = Sphere(float(cursor_ % texels) * 2.39996323f, v + (u + 1.0f) / float(resolution) -
                                                                         1.0f / float(resolution));
            projectionArea = 4.0f * kPi / float(texels);
        }
        const auto hit = Cast(from, direction, limit);
        if (hit.triangle) {
            const auto normal = hit.triangle->normal;
            const float cosine = glm::dot(normal, -direction);
            if (cosine > 0.02f) {
                const auto position = from + direction * hit.distance;
                const Vec grid = (position - origin_) / spacing_;
                if (Inside(Coord(glm::round(grid)))) {
                    if (light.kind != LightKind3D::Directional) projectionArea *= hit.distance * hit.distance;
                    Vec toLight;
                    float distance;
                    const auto flux = Incident(light, position, toLight, distance) * (cosine * hit.triangle->diffuse);
                    if (glm::any(glm::greaterThan(flux, Vec(0.0001f))))
                        vpls_.push_back({position, normal, flux, hit.triangle->diffuse,
                            std::min(projectionArea / cosine, spacing_ * spacing_ * 4.0f)});
                }
            }
        }
        if (++cursor_ != captureSteps_) return;
        cursor_ = 0;
        if (key.algorithm == GIAlgorithm3D::LightPropagationVolume) Inject();
        stage_ = Stage::Transport;
    }

    void AddLobes(Cell& cell, Vec direction, Vec irradiance) const {
        for (std::size_t i = 0; i < kFaces.size(); ++i)
            cell.light[i] += irradiance * std::max(0.0f, glm::dot(kFaces[i], direction));
    }

    void GatherProbes() {
        auto& cell = field_[cursor_];
        const int samples = snapshot_.key.resolution * snapshot_.key.resolution;
        const auto position = Position(cursor_);
        for (int i = 0; i < samples; ++i) {
            const float phase = float(i) * 2.39996323f + float(cursor_ % 97) * 0.75f;
            const Vec direction = Sphere(phase, 1.0f - 2.0f * (float(i) + 0.5f) / float(samples));
            AddLobes(cell, direction, Trace(position, direction, snapshot_.key.bounces, phase) * (4.0f / float(samples)));
        }
    }

    void GatherRsm() {
        if (vpls_.empty()) return;
        const auto position = Position(cursor_);
        const auto samples = std::min<std::size_t>(vpls_.size(), 128);
        const auto visibility = snapshot_.key.visibility;
        auto& result = scratch_[cursor_];
        result.light.fill(Vec(0));
        for (std::size_t sample = 0; sample < samples; ++sample) {
            const auto i = (sample * vpls_.size() / samples + (cursor_ * 7919) % vpls_.size()) % vpls_.size();
            const auto& vpl = vpls_[i];
            const auto delta = vpl.position - position;
            const float distance = glm::length(delta);
            if (distance < 0.06f || distance > spacing_ * 8.0f) continue;
            const auto direction = delta / distance;
            const float cosine = glm::dot(vpl.normal, -direction);
            if (cosine <= 0.0f) continue;
            const float area = std::min(vpl.area / (kPi * distance * distance), 0.8f);
            const bool occluded = visibility > 0.0f && Cast(position, direction, distance - kOffset * 2.0f).triangle;
            Vec flux = vpl.flux;
            if (pass_ > 0) {
                const auto cell = Coord(glm::round((vpl.position + vpl.normal * 0.56f * spacing_ - origin_) / spacing_));
                if (!Inside(cell)) continue;
                flux = Vec(0);
                for (std::size_t face = 0; face < kFaces.size(); ++face)
                    flux += frontier_[Index(cell)].light[face] * std::max(0.0f, glm::dot(vpl.normal, kFaces[face]));
                flux *= vpl.diffuse * 0.45f;
            }
            AddLobes(result, direction, flux * (cosine * area * (occluded ? 1.0f - visibility : 1.0f)));
        }
        for (auto& face : result.light) face *= float(vpls_.size()) / float(samples);
    }

    void Inject() {
        for (const auto& vpl : vpls_) {
            const auto grid = (vpl.position + vpl.normal * (0.55f * spacing_) - origin_) / spacing_;
            const auto cell = Coord(glm::round(grid));
            if (!Inside(cell)) continue;
            const auto index = Index(cell);
            const auto delta = Position(index) - vpl.position;
            const float distance = glm::length(delta);
            if (distance < kOffset || glm::dot(delta, vpl.normal) <= 0.0f) continue;
            if (Cast(vpl.position + vpl.normal * kOffset, delta / distance, distance - kOffset * 2.0f).triangle) continue;
            AddLobes(frontier_[index], -vpl.normal, vpl.flux * std::min(1.0f, vpl.area / (spacing_ * spacing_)));
        }
        for (std::size_t i = 0; i < count_; ++i) field_[i].light = frontier_[i].light;
    }

    void Propagate() {
        const auto coordinate = Coordinate(cursor_);
        auto& result = scratch_[cursor_];
        result.light.fill(Vec(0));
        for (std::size_t incoming = 0; incoming < kFaces.size(); ++incoming) {
            const auto neighbor = coordinate + Coord(kFaces[incoming]);
            if (!Inside(neighbor)) continue;
            const auto index = Index(neighbor);
            const bool wall = std::min(field_[cursor_].distance[incoming], field_[index].distance[incoming ^ 1]) <
                spacing_ - kOffset;
            const float attenuation = (wall ? 1.0f - snapshot_.key.visibility : 1.0f) * 0.42f;
            const auto& source = frontier_[index].light;
            Vec scattered(0);
            for (const auto& lobe : source) scattered += lobe;
            result.light[incoming] += (source[incoming] * 0.67f + scattered * 0.055f) * attenuation;
        }
        for (std::size_t i = 0; i < kFaces.size(); ++i) field_[cursor_].light[i] += result.light[i];
    }

    int Passes() const {
        if (snapshot_.key.algorithm == GIAlgorithm3D::IrradianceProbes) return 1;
        if (snapshot_.key.algorithm == GIAlgorithm3D::LightPropagationVolume) return snapshot_.key.bounces * 3;
        return snapshot_.key.bounces;
    }

    void Transport() {
        switch (snapshot_.key.algorithm) {
            case GIAlgorithm3D::IrradianceProbes: GatherProbes(); break;
            case GIAlgorithm3D::LightPropagationVolume: Propagate(); break;
            case GIAlgorithm3D::ReflectiveShadowMap: GatherRsm(); break;
        }
        if (++cursor_ != count_) return;
        cursor_ = 0;
        if (snapshot_.key.algorithm == GIAlgorithm3D::LightPropagationVolume) frontier_.swap(scratch_);
        if (snapshot_.key.algorithm == GIAlgorithm3D::ReflectiveShadowMap) {
            for (std::size_t i = 0; i < count_; ++i)
                for (std::size_t face = 0; face < kFaces.size(); ++face) field_[i].light[face] += scratch_[i].light[face];
            frontier_.swap(scratch_);
        }
        if (++pass_ == Passes()) {
            volume_.emplace(Volume{size_, origin_, spacing_, std::vector<pxVec4f>(count_ * 6)});
            stage_ = Stage::Pack;
        }
    }

    void Pack() {
        const auto p = Coordinate(cursor_);
        const auto stride = std::size_t(size_.x) * size_.y;
        const auto row = std::size_t(p.y) * size_.x + p.x;
        for (std::size_t i = 0; i < kFaces.size(); ++i)
            volume_->texels[(std::size_t(p.z) * 6 + i) * stride + row] =
                pxVec4f(glm::min(field_[cursor_].light[i], Vec(32.0f)), field_[cursor_].distance[i]);
        if (++cursor_ == count_) stage_ = Stage::Done;
    }

    float Progress() const {
        switch (stage_) {
            case Stage::Geometry: return 0.0f;
            case Stage::Visibility: return 0.04f + 0.10f * float(cursor_) / float(count_);
            case Stage::Capture: return 0.14f + 0.10f * float(cursor_) / float(captureSteps_);
            case Stage::Transport: return 0.24f + 0.73f *
                (float(pass_) + float(cursor_) / float(count_)) / float(Passes());
            case Stage::Pack: return 0.97f + 0.03f * float(cursor_) / float(count_);
            case Stage::Done: return 1.0f;
        }
        return 0.0f;
    }

    std::size_t Memory() const {
        return tree_.Bytes() + (field_.capacity() + scratch_.capacity() + frontier_.capacity()) * sizeof(Cell) +
            vpls_.capacity() * sizeof(Vpl) + snapshot_.geometry.capacity() * sizeof(GISurface3D) +
            snapshot_.lights.capacity() * sizeof(Light3D) +
            (volume_ ? volume_->texels.capacity() * sizeof(pxVec4f) : 0);
    }

    Snapshot snapshot_;
    RayTree tree_;
    std::vector<Cell> field_, scratch_, frontier_;
    std::vector<Vpl> vpls_;
    std::optional<Volume> volume_;
    Vec origin_;
    Coord size_;
    float spacing_;
    std::size_t count_, captureSteps_, cursor_ = 0, rays_ = 0;
    int pass_ = 0;
    Stage stage_ = Stage::Geometry;
};

} // namespace

struct IndirectLighting3D::State {
    std::mutex mutex;
    std::condition_variable_any signal;
    std::optional<Key> key;
    std::optional<Snapshot> pending;
    std::optional<Volume> volume;
    GIStatistics3D statistics;
    float budget = 0;
    bool permit = false;
    std::uint64_t epoch = 0;
    Vec origin{0};
    float spacing = 1;
    std::size_t gpuBytes = 0;
    std::jthread worker{[this](std::stop_token stop) {
        std::optional<Solve> solve;
        std::uint64_t current = 0;
        for (;;) {
            std::unique_lock lock(mutex);
            if (!signal.wait(lock, stop, [&] { return permit || epoch != current; })) return;
            if (epoch != current) {
                current = epoch;
                auto snapshot = std::exchange(pending, std::nullopt);
                lock.unlock();
                solve.reset();
                if (snapshot) solve.emplace(std::move(*snapshot));
                lock.lock();
            }
            if (current != epoch || !permit) continue;
            permit = false;
            if (!solve) continue;
            const auto allowance = budget;
            lock.unlock();
            auto result = solve->Tick(allowance);
            auto publication = result.converged ? solve->TakeVolume() : std::nullopt;
            if (publication) {
                result.GIMemoryUsage = publication->texels.capacity() * sizeof(pxVec4f);
                solve.reset();
            }
            lock.lock();
            if (current != epoch) continue;
            result.GIUpdateTimeMs += statistics.GIUpdateTimeMs;
            result.ProbesUpdatedPerFrame += statistics.ProbesUpdatedPerFrame;
            result.GIRaysTraced += statistics.GIRaysTraced;
            statistics = result;
            if (publication) volume = std::move(publication);
        }
    }};
    std::size_t sourceBytes = 0;
};

IndirectLighting3D::IndirectLighting3D() : state_(std::make_unique<State>()) {}
IndirectLighting3D::~IndirectLighting3D() {
    if (texture_) glDeleteTextures(1, &texture_);
}

bool IndirectLighting3D::NeedsSnapshot(const GIRequest3D& request, const void* world) const {
    return request.settings.IndirectLightingEnabled && state_->key != SnapshotKey(request, world);
}

GIVolume3D IndirectLighting3D::Tick(GIRequest3D& request, const void* world, std::vector<GISurface3D> geometry,
                                   std::vector<Light3D> lights) {
    auto& state = *state_;
    const auto key = SnapshotKey(request, world);
    const bool validBounds = glm::all(glm::greaterThan(key.maximum, key.minimum)) &&
        glm::all(glm::lessThan(key.maximum - key.minimum, Vec(1000.0f))) &&
        IsFinite3D(pxVec3(key.minimum)) && IsFinite3D(pxVec3(key.maximum));
    const bool active = request.settings.IndirectLightingEnabled && validBounds;
    std::optional<Volume> publication;
    if (active && state.key != key) {
        std::unordered_set<const Mesh3D*> unique;
        state.sourceBytes = 0;
        for (const auto& surface : geometry) {
            if (unique.insert(surface.mesh.get()).second)
                state.sourceBytes += surface.mesh->vertices.capacity() * sizeof(MeshVertex3D) +
                                      surface.mesh->triangles.capacity() * sizeof(Triangle3D);
        }
    }
    {
        std::scoped_lock lock(state.mutex);
        if ((active && state.key != key) || (!active && state.key)) {
            ++state.epoch;
            if (active) state.pending.emplace(Snapshot{key, std::move(geometry), std::move(lights)});
            else state.pending.reset();
            state.key = active ? std::optional(key) : std::nullopt;
            state.volume.reset();
            state.statistics = {};
            request.statistics = {};
            if (texture_) glDeleteTextures(1, &texture_);
            texture_ = 0;
            state.gpuBytes = 0;
        }
        if (!active) {
            state.permit = false;
            state.signal.notify_one();
            return {};
        }
        publication = std::exchange(state.volume, std::nullopt);
        const auto lastResolve = request.statistics.GIResolveTimeMs;
        const auto hasResolve = request.statistics.resolveSampleAvailable;
        const auto lastUpload = request.statistics.GIVolumeUploadTimeMs;
        request.statistics = state.statistics;
        request.statistics.GIResolveTimeMs = lastResolve;
        request.statistics.resolveSampleAvailable = hasResolve;
        request.statistics.GIVolumeUploadTimeMs = lastUpload;
        state.statistics.GIUpdateTimeMs = 0;
        state.statistics.ProbesUpdatedPerFrame = 0;
        state.statistics.GIRaysTraced = 0;
        state.budget = Unit(request.settings.UpdateBudgetMs, 2.0f, 0.2f, 12.0f);
        state.permit = !state.statistics.converged;
        state.signal.notify_one();
    }
    if (publication) {
        const auto start = Clock::now();
        const auto dimensions = publication->size;
        glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &texture_);
        glTextureStorage3D(texture_, 1, GL_RGBA16F, dimensions.x, dimensions.y, dimensions.z * 6);
        glTextureSubImage3D(texture_, 0, 0, 0, 0, dimensions.x, dimensions.y, dimensions.z * 6, GL_RGBA, GL_FLOAT,
                            publication->texels.data());
        glTextureParameteri(texture_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(texture_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        state.origin = publication->origin;
        state.spacing = publication->spacing;
        state.gpuBytes = publication->texels.size() * 8;
        request.statistics.GIVolumeUploadTimeMs = Milliseconds(start);
        request.statistics.uploadedThisFrame = true;
        std::scoped_lock lock(state.mutex);
        state.statistics.GIMemoryUsage = 0;
    }
    request.statistics.GIMemoryUsage += state.gpuBytes + state.sourceBytes;
    return {texture_, state.origin, state.spacing, Unit(request.settings.IndirectIntensity, 1.0f, 0.0f, 8.0f),
            key.visibility, &request.statistics};
}

} // namespace pixie
