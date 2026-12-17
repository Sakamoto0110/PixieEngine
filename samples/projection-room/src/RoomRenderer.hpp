#pragma once

#include "Room.hpp"

#include "pixie/render/2d/ShapeRenderer.hpp"
#include "pixie/render/2d/TextRenderer.hpp"
#include "pixie/render/3d/Camera3D.hpp"
#include "pixie/render/3d/MeshRenderer3D.hpp"

#include <optional>

namespace projection_room {

enum class Pov { Overhead, Angled, FirstPerson };
std::string_view Name(Pov pov);

class RoomRenderer {
public:
    bool Create();
    void Destroy();
    bool Draw(const Room& room, const pixie::Camera3D& camera, pxVec3 operatorPosition, Pov pov,
              bool particleLights, bool shadows);
    void DrawHud(const Room& room, pixie::FramebufferSize size, Pov pov);
    bool VerifyLighting(const Room& room, const pixie::Camera3D& camera, Pov pov);

private:
    void Add(pxVec3 position, pxVec3 size, pxVec4f color, glm::dquat rotation = {1, 0, 0, 0},
             pxVec3f emission = pxVec3f(0));
    void Limb(pxVec3 first, pxVec3 second, double width, pxVec4f color);
    void DrawRifle(const ArmPose& arm);
    void BuildMeshes(const Room& room, pxVec3 operatorPosition, Pov pov);

    pixie::MeshRenderer3D meshes_;
    pixie::ParticleRenderer3D particles_;
    pixie::MeshBuffer3D box_;
    pixie::MeshBuffer3D floor_;
    pixie::Texture tiles_;
    pixie::Camera3D shadowCamera_;
    pixie::ShapeRenderer hudShapes_;
    pixie::SpriteRenderer hudSprites_;
    pixie::TextRenderer hudText_;
    std::optional<pixie::Font> font_;
    std::vector<pixie::MeshDraw3D> batch_;
};

} // namespace projection_room
