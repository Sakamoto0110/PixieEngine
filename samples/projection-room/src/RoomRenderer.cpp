#include "RoomRenderer.hpp"

#include "pixie/render/2d/Camera2D.hpp"
#include "pixie/render/RenderTarget.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <string>

namespace projection_room {
namespace {

using namespace pixie;

Image Tiles() {
    constexpr int edge = 320;
    constexpr int tile = 20;
    Image result{edge, edge, {}};
    result.pixels.reserve(edge * edge * 4);
    for (int z = 0; z < edge; ++z) {
        for (int x = 0; x < edge; ++x) {
            const bool dark = (x / tile + z / tile) % 2 != 0;
            const bool grout = x % tile == 0 || z % tile == 0;
            const std::array<std::uint8_t, 4> texel = grout
                ? std::array<std::uint8_t, 4>{44, 56, 68, 255}
                : (dark ? std::array<std::uint8_t, 4>{75, 93, 110, 255}
                        : std::array<std::uint8_t, 4>{101, 119, 133, 255});
            result.pixels.insert(result.pixels.end(), texel.begin(), texel.end());
        }
    }
    return result;
}

pxVec4f Color(Paint paint) {
    switch (paint) {
    case Paint::Wall: return {0.24f, 0.34f, 0.43f, 1};
    case Paint::Trim: return {0.28f, 0.44f, 0.49f, 1};
    case Paint::Step: return {0.29f, 0.44f, 0.53f, 1};
    case Paint::Deck: return {0.24f, 0.36f, 0.41f, 1};
    case Paint::Lift: return {0.38f, 0.46f, 0.50f, 1};
    case Paint::Ramp: return {0.30f, 0.50f, 0.54f, 1};
    case Paint::Crate: return {0.71f, 0.42f, 0.18f, 1};
    case Paint::SmallCrate: return {0.25f, 0.66f, 0.62f, 1};
    case Paint::Control: return {0.27f, 0.77f, 0.65f, 1};
    case Paint::Target: return {0.32f, 0.43f, 0.48f, 1};
    case Paint::Deflector: return {0.82f, 0.075f, 0.062f, 1};
    case Paint::Emitter: return {0.72f, 0.37f, 0.10f, 1};
    case Paint::Glass: break;
    }
    return {1, 1, 1, 1};
}

pxVec3 TransformPoint(const Transform3D& transform, pxVec3 point) {
    return transform.position + transform.rotation * point;
}

Light3D Point(pxVec3 center, pxVec3f color, float range, float intensity) {
    Light3D light;
    light.position = center;
    light.color = color;
    light.range = range;
    light.intensity = intensity;
    return light;
}

std::size_t CollectRoomParticleLights(std::span<const Particle3D> particles, std::span<Light3D> lights) {
    const auto isImpact = [](const Particle3D& particle) { return particle.streak != pxVec3(0); };
    const auto impactTotal = static_cast<std::size_t>(std::ranges::count_if(particles, isImpact));
    const auto quota = std::min({impactTotal, lights.size(), std::size_t{8}});
    std::size_t written = 0;
    std::size_t seen = 0;
    std::size_t selected = 0;
    for (const auto& particle : particles) {
        if (selected == quota) break;
        if (!isImpact(particle) || seen++ != selected * impactTotal / quota) continue;
        // Spread the reserved lights across the burst, including distinct ricochet contacts.
        written += CollectParticleLights3D(std::span(&particle, 1), lights.subspan(written));
        ++selected;
    }
    for (const auto& particle : particles) {
        if (written == lights.size()) break;
        if (!isImpact(particle)) {
            written += CollectParticleLights3D(std::span(&particle, 1), lights.subspan(written));
        }
    }
    return written;
}

std::size_t ChangedPixels(std::span<const std::uint8_t> first, std::span<const std::uint8_t> second) {
    std::size_t changed = 0;
    for (std::size_t base = 0; base < first.size(); base += 4) {
        const auto delta = [&](std::size_t channel) {
            return std::abs(static_cast<int>(first[base + channel]) - static_cast<int>(second[base + channel]));
        };
        if (std::max({delta(0), delta(1), delta(2)}) >= 3) ++changed;
    }
    return changed;
}

} // namespace

std::string_view Name(Pov pov) {
    switch (pov) {
    case Pov::Overhead: return "Overhead";
    case Pov::Angled: return "Angled";
    case Pov::FirstPerson: return "First person";
    }
    return {};
}

bool RoomRenderer::Create() {
    std::string error;
    font_ = Font::Load(PIXIE_PROJECTION_ROOM_FONT, error);
    if (!font_) std::cerr << error << '\n';
    shadowCamera_.SetViewport({1024, 1024});
    shadowCamera_.SetOrthographic(30, 0.1, 55);
    shadowCamera_.LookAt({-12, 24, 8}, {0, 0, 0});
    batch_.reserve(192);
    return font_ && meshes_.Create() && particles_.Create() && box_.Create(MakeBoxMesh3D({1, 1, 1})) &&
        floor_.Create(MakePlaneMesh3D({10, 8})) && tiles_.Create(Tiles()) &&
        hudShapes_.Create() && hudSprites_.Create();
}

void RoomRenderer::Destroy() {
    hudText_.Destroy();
    hudSprites_.Destroy();
    hudShapes_.Destroy();
    tiles_.Destroy();
    floor_.Destroy();
    box_.Destroy();
    particles_.Destroy();
    meshes_.Destroy();
}

void RoomRenderer::Add(pxVec3 position, pxVec3 size, pxVec4f color, glm::dquat rotation, pxVec3f emission) {
    MeshDraw3D mesh;
    mesh.mesh = &box_;
    mesh.transform = {position, rotation, size};
    mesh.material.baseColor = color;
    mesh.material.emissive = emission;
    batch_.push_back(mesh);
}

void RoomRenderer::Limb(pxVec3 first, pxVec3 second, double width, pxVec4f color) {
    const auto line = second - first;
    const auto direction = glm::normalize(line);
    const auto up = std::abs(direction.y) > 0.98 ? pxVec3(1, 0, 0) : pxVec3(0, 1, 0);
    Add((first + second) * 0.5, {width, width, glm::length(line) * 0.5}, color,
        glm::quatLookAtRH(direction, up));
}

void RoomRenderer::DrawRifle(const ArmPose& arm) {
    const auto basis = glm::quatLookAtRH(arm.forward, {0, 1, 0});
    const auto part = [&](double forward, double height, pxVec3 half, pxVec4f color,
                          glm::dquat tilt = {1, 0, 0, 0}) {
        Add(arm.wrist + basis * pxVec3(0, height, -forward), half, color, basis * tilt);
    };
    const pxVec4f receiver{0.20f, 0.23f, 0.25f, 1};
    const pxVec4f steel{0.27f, 0.30f, 0.32f, 1};
    const pxVec4f wood{0.40f, 0.23f, 0.12f, 1};
    part(-0.18, -0.01, {0.050, 0.062, 0.18}, wood, glm::angleAxis(-0.12, pxVec3(1, 0, 0)));
    part(-0.34, -0.025, {0.054, 0.078, 0.026}, receiver);
    part(0.084, 0.013, {0.055, 0.060, 0.135}, receiver);
    part(0.067, -0.055, {0.035, 0.050, 0.051}, steel);
    part(0.31, 0.005, {0.043, 0.039, 0.15}, wood);
    part(kRifleMuzzle - 0.20, 0, {0.023, 0.025, 0.20}, steel);
    part(0.64, 0.056, {0.017, 0.015, 0.026}, receiver);
    part(0.065, 0.080, {0.038, 0.016, 0.038}, steel);
}

void RoomRenderer::BuildMeshes(const Room& room, pxVec3 operatorPosition, Pov pov) {
    batch_.clear();
    MeshDraw3D floor;
    floor.mesh = &floor_;
    floor.material.albedo = &tiles_;
    floor.castsShadow = false;
    batch_.push_back(floor);

    const pxVec4f gold{0.91f, 0.57f, 0.19f, 1};
    const pxVec4f metal{0.13f, 0.23f, 0.27f, 1};
    static const auto glass = VisualMaterial3D::Glass();
    for (const auto& block : room.Blocks()) {
        const auto& pose = block.transform;
        if (block.paint == Paint::Glass) {
            MeshDraw3D pane;
            pane.mesh = &box_;
            pane.transform = pose;
            pane.sharedMaterial = &glass;
            batch_.push_back(pane);
            continue;
        }
        auto color = Color(block.paint);
        pxVec3f glow(0.0f);
        if (block.paint == Paint::Control) {
            const auto index = static_cast<std::size_t>(&block - room.Blocks().data());
            for (const auto& console : room.Consoles()) {
                if (console.block != index) continue;
                const bool active = room.ActionIsActive(console.action);
                color = active ? pxVec4f(0.16f, 0.86f, 0.64f, 1) : gold;
                glow = pxVec3f(color) * 0.28f;
                break;
            }
        }
        if (block.paint == Paint::Emitter && room.EmittersOn()) glow = pxVec3f(0.25f, 0.09f, 0.01f);
        Add(pose.position, pose.scale, color, pose.rotation, glow);

        if (block.paint == Paint::Crate || block.paint == Paint::SmallCrate) {
            const double band = pose.scale.x * 0.13;
            for (const double side : {-0.58, 0.58}) {
                Add(TransformPoint(pose, {pose.scale.x * side, pose.scale.y + 0.013, 0}),
                    {band, 0.013, pose.scale.z}, metal, pose.rotation);
            }
        } else if (block.paint == Paint::Deflector) {
            for (const double side : {-0.71, 0.71}) {
                Add(TransformPoint(pose, {pose.scale.x * side, pose.scale.y + 0.015, 0}),
                    {0.037, 0.015, pose.scale.z}, metal, pose.rotation);
            }
        } else if (block.paint == Paint::Step) {
            Add(TransformPoint(pose, {0, pose.scale.y + 0.009, pose.scale.z - 0.05}),
                {pose.scale.x * 0.94, 0.009, 0.025}, gold, pose.rotation);
        } else if (block.paint == Paint::Lift || block.paint == Paint::Ramp) {
            for (const double side : {-0.87, 0.87}) {
                Add(TransformPoint(pose, {pose.scale.x * side, pose.scale.y + 0.009, 0}),
                    {0.045, 0.009, pose.scale.z * 0.93}, gold, pose.rotation);
            }
        } else if (block.paint == Paint::Target) {
            const auto indicator = room.Hits() ? pxVec4f(0.2f, 0.95f, 0.52f, 1) : gold;
            Add(pose.position + pxVec3(0, 0, 0.14), {0.16, 0.16, 0.025}, indicator, {1, 0, 0, 0},
                pxVec3f(indicator) * 0.25f);
        }
    }

    // Vertical guide rails show the elevator travel from every viewpoint.
    for (const pxVec3 base : {pxVec3(6.6, 0, -4.65), pxVec3(7.05, 0, 4.75)}) {
        for (const double side : {-1.0, 1.0}) {
            Add(base + pxVec3(side * 1.32, 0.98, -0.83), {0.055, 0.98, 0.055}, metal);
        }
    }

    const pxVec4f suit{0.26f, 0.54f, 0.66f, 1};
    const auto body = glm::angleAxis(-room.Facing(), pxVec3(0, 1, 0));
    if (pov != Pov::FirstPerson) {
        Add(operatorPosition + pxVec3(0, 0.24, 0), {0.235, 0.285, 0.185}, suit, body);
        Add(operatorPosition + pxVec3(0, 0.64, 0), {0.19, 0.18, 0.17}, gold, body);
        Add(operatorPosition + pxVec3(0, 0.64, 0) + Forward(room.Facing()) * 0.17, {0.145, 0.075, 0.035}, metal, body);
        for (const double side : {-1.0, 1.0}) {
            Add(operatorPosition + Right(room.Facing()) * (0.12 * side) - pxVec3(0, 0.43, 0),
                {0.10, 0.33, 0.11}, metal, body);
        }
    }
    for (const bool lamp : {true, false}) {
        const auto arm = room.Pose(lamp, operatorPosition);
        Limb(arm.shoulder, arm.elbow, 0.068, suit);
        Add(arm.elbow, {0.082, 0.082, 0.082}, gold);
        Limb(arm.elbow, arm.wrist, 0.058, suit);
        if (!lamp && !room.IsHolding()) {
            DrawRifle(arm);
            continue;
        }
        const auto toolEnd = arm.wrist + arm.forward * (lamp ? 0.21 : 0.09);
        Limb(arm.wrist, toolEnd, lamp ? 0.082 : 0.055, metal);
        if (lamp && room.LampOn()) {
            Add(toolEnd, {0.044, 0.044, 0.044}, {0.70f, 0.90f, 1, 1}, {1, 0, 0, 0}, {0.28f, 0.45f, 0.66f});
        }
    }
}

bool RoomRenderer::Draw(const Room& room, const Camera3D& camera, pxVec3 operatorPosition, Pov pov,
                        bool particleLights, bool shadows) {
    BuildMeshes(room, operatorPosition, pov);
    std::array<Light3D, MeshRenderer3D::kMaxLights> lights{};
    lights[0].kind = LightKind3D::Directional;
    lights[0].direction = {12, -24, -8};
    lights[0].color = {0.76f, 0.85f, 1};
    lights[0].intensity = 0.67f;
    lights[1] = Point({-5.1, 2.9, -5.9}, {0.30f, 0.82f, 1}, 7, 1.35f);
    lights[2] = Point({6.6, 2.8, -4.2}, {0.27f, 0.76f, 1}, 6, 1.30f);
    lights[3] = Point({-2.25, 2.25, 3.55}, {1, 0.56f, 0.22f}, 6, 0.90f);
    lights[4] = Point({6.7, 2.65, 4.65}, {1, 0.56f, 0.27f}, 5, 1.20f);
    std::size_t count = 5;
    std::optional<ShadowView3D> lampShadow;
    if (room.LampOn()) {
        const auto arm = room.Pose(true, operatorPosition);
        auto lamp = Point(arm.wrist + arm.forward * 0.23, {0.54f, 0.80f, 1}, 11, 3.6f);
        lamp.kind = LightKind3D::Spot;
        lamp.direction = arm.forward;
        lamp.innerAngleDegrees = 14;
        lamp.outerAngleDegrees = 26;
        if (shadows) {
            Camera3D lightView;
            lightView.SetViewport({1024, 1024});
            lightView.SetPerspective(2.0 * lamp.outerAngleDegrees, 0.085, lamp.range);
            lightView.LookAt(lamp.position, lamp.position + lamp.direction);
            lampShadow = ShadowView3D{lightView.MakeView(), count, 0.0008f};
        }
        lights[count++] = lamp;
    }
    const auto directLights = count;
    if (particleLights) count += CollectRoomParticleLights(room.Particles(), std::span(lights).subspan(count));
    Lighting3D lighting;
    lighting.ambient = {0.20f, 0.23f, 0.31f};
    lighting.lights = std::span(lights).first(count);
    if (shadows) lighting.shadow = ShadowView3D{shadowCamera_.MakeView(), 0, 0.0009f};
    lighting.secondaryShadow = lampShadow;

    ClearColor(0.017f, 0.027f, 0.049f);
    ClearDepth();
    const auto view = camera.MakeView();
    return meshes_.Draw(view, batch_, lighting) &&
        particles_.Draw(view, room.Particles(), {0.42f, 0.47f, 0.53f}, lighting.lights.first(directLights));
}

void RoomRenderer::DrawHud(const Room& room, FramebufferSize size, Pov pov) {
    Camera2D hud;
    hud.SetViewport(size);
    hud.SetCenter({size.width * 0.5, size.height * 0.5});
    hudShapes_.Submit(ShapeKind::Quad, {{200, 59}, 0, {184, 43}, {13, 21, 30, 230}});
    if (pov == Pov::FirstPerson) {
        const pxPointf center(static_cast<float>(size.width) * 0.5f, static_cast<float>(size.height) * 0.5f);
        hudShapes_.Submit(ShapeKind::Quad, {center, 0, {8, 1}, {220, 238, 245, 242}});
        hudShapes_.Submit(ShapeKind::Quad, {center, 0, {1, 8}, {220, 238, 245, 242}});
    }
    hudShapes_.Flush(hud.MakeView());

    std::string title(Name(pov));
    title += "   /   Hits ";
    title += std::to_string(room.Hits());
    title += "   /   Ricochets " + std::to_string(room.Ricochets());
    hudText_.SubmitPixels(hudSprites_, *font_, title, {28, 26}, 17, {218, 243, 249, 255});
    hudText_.SubmitPixels(hudSprites_, *font_, "WASD move   P view   Q lamp aim   G grab", {28, 53}, 14, {200, 215, 222, 255});
    const auto prompt = room.Prompt();
    const std::string hint = !prompt.empty() ? "E  " + std::string(prompt) :
        (room.IsHolding() ? "G  release crate" : (pov == Pov::Overhead ? "Scroll  zoom   T  spark lights   L  lamp" :
            (pov == Pov::Angled ? "RMB  fire   Scroll  zoom   T  spark lights" : "RMB  fire   T  spark lights   L  lamp")));
    hudText_.SubmitPixels(hudSprites_, *font_, hint, {28, 76}, 14, {246, 184, 109, 255});
    hudSprites_.Flush(hud.MakeView());
}

bool RoomRenderer::VerifyLighting(const Room& room, const Camera3D& camera, Pov pov) {
    const auto size = camera.Viewport();
    const auto bytes = static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height) * 4;
    std::vector<std::uint8_t> baseline(bytes), lit(bytes), unshadowed(bytes);
    const auto capture = [&](std::vector<std::uint8_t>& frame, bool lights, bool shadows) {
        if (!Draw(room, camera, room.Position(), pov, lights, shadows)) return false;
        glReadPixels(0, 0, size.width, size.height, GL_RGBA, GL_UNSIGNED_BYTE, frame.data());
        return glGetError() == GL_NO_ERROR;
    };
    if (!capture(baseline, false, true) || !capture(lit, true, true) || !capture(unshadowed, false, false)) return false;
    const auto lightCount = ChangedPixels(baseline, lit);
    const auto shadowCount = ChangedPixels(baseline, unshadowed);
    std::cout << Name(pov) << ": " << lightCount << " pixels changed with particle lighting, "
              << shadowCount << " with shadows\n";
    return lightCount >= 50 && shadowCount >= 50;
}

} // namespace projection_room
