#pragma once

#include "pixie/render/2d/Camera2D.hpp"
#include "pixie/render/2d/LightRenderer.hpp"
#include "pixie/render/gl/GlBuffer.hpp"
#include "pixie/render/gl/GlVertexArray.hpp"
#include "pixie/render/gl/ShaderProgram.hpp"

#include <pixie/pxColorRgba.hpp>

#include <array>
#include <span>
#include <vector>

namespace projection_room {

struct Vertex {
    std::array<float, 3> position;
    std::array<float, 3> normal;
    pxColorRgba color;
};

using Mesh = std::vector<Vertex>;

void Surface(Mesh& mesh, pxPoint center, pxVec2 halfSize, double height, pxColorRgba color);
void Box(Mesh& mesh, pxPoint center, pxVec2 halfSize, double base, double top, pxColorRgba color);

// Use the camera's ground projection, with perspective elevations and a depth range for opaque geometry.
pixie::View RoomView(const pixie::Camera2D& camera);
pixie::View LiftPlane(const pixie::View& view, double height);

enum class MeshPass { Floor, SolidFaces, SolidReceivers, FloorDetails };

class RoomMeshRenderer {
public:
    bool Create();
    void Destroy();
    void BeginDepth(pixie::FramebufferSize size);
    void EndDepth();
    void SetLights(std::span<const pixie::LightInstance> lights);
    void Draw(const Mesh& mesh, const pixie::View& view, MeshPass pass);

private:
    pixie::ShaderProgram shader_;
    pixie::GlBuffer vertices_;
    pixie::GlBuffer lights_;
    pixie::GlVertexArray attributes_;
    pixie::FramebufferSize depthSize_;
    GLuint depth_ = 0;
    GLint lightCount_ = 0;
};

} // namespace projection_room
