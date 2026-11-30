#include "RoomMesh.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>

namespace projection_room {
namespace {

constexpr auto kVertex = R"(#version 450 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec4 color;
layout(location = 2) in vec3 normal;
layout(location = 0) uniform mat4 viewProjection;
out vec4 tint;
out vec3 surfacePosition;
flat out vec3 surfaceNormal;
void main() {
    gl_Position = viewProjection * vec4(position, 1.0);
    tint = color;
    surfacePosition = position;
    surfaceNormal = normal;
}
)";

constexpr auto kFragment = R"(#version 450 core
layout(std430, binding = 2) readonly buffer Lights { vec4 lightRows[]; };
layout(location = 1) uniform int pass;
layout(location = 2) uniform int lightCount;
in vec4 tint;
in vec3 surfacePosition;
flat in vec3 surfaceNormal;
out vec4 pixel;

vec3 decode(vec3 color) {
    return mix(color / 12.92, pow((color + 0.055) / 1.055, vec3(2.4)), step(0.04045, color));
}

vec3 encode(vec3 color) {
    return mix(color * 12.92, 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, color));
}

vec3 floorColor() {
    const vec2 tileSize = vec2(80.0, 76.0);
    const vec2 seamHalfWidth = 0.4 / tileSize;
    vec2 tile = surfacePosition.xy / tileSize + 0.5;
    vec2 footprint = max(fwidth(tile), vec2(1e-5));
    vec2 distanceToEdge = min(fract(tile), 1.0 - fract(tile));

    vec2 parity = 1.0 - 2.0 * mod(floor(tile), 2.0);
    vec2 interior = parity * clamp(2.0 * distanceToEdge / footprint, 0.0, 1.0);
    float checker = 0.5 - 0.5 * interior.x * interior.y;

    // Intersect the pixel footprint with each seam to retain fractional coverage as the camera moves.
    vec2 lower = max(distanceToEdge - footprint * 0.5, -seamHalfWidth);
    vec2 upper = min(distanceToEdge + footprint * 0.5, seamHalfWidth);
    vec2 coverage = clamp((upper - lower) / footprint, 0.0, 1.0);
    float seam = 1.0 - (1.0 - coverage.x) * (1.0 - coverage.y);
    vec3 base = mix(decode(tint.rgb), decode(vec3(64.0, 78.0, 97.0) / 255.0), checker);
    return encode(base * mix(1.0, 0.56, seam));
}

void main() {
    if (pass == 0) {
        pixel = vec4(floorColor(), 1.0);
        return;
    }
    if (pass == 3) {
        pixel = tint;
        return;
    }
    // Visible opaque faces supply their own lighting. Clear their ground-light receiver layers.
    if (pass == 2) {
        pixel = vec4(0.0, 1.0, 0.0, 1.0);
        return;
    }

    const vec3 fillDirection = normalize(vec3(-0.4, 0.65, 0.8));
    vec3 illumination = vec3(0.30, 0.34, 0.43) + 0.26 * max(dot(surfaceNormal, fillDirection), 0.0);
    for (int i = 0; i < lightCount; ++i) {
        vec4 geometry = lightRows[4 * i];
        vec4 color = lightRows[4 * i + 1];
        vec4 cone = lightRows[4 * i + 2];
        uint kind = floatBitsToUint(color.w);
        if (kind == 2u) continue;
        vec3 offset = vec3(geometry.xy, kind == 1u ? 52.0 : 125.0) - surfacePosition;
        float distanceToLight = length(offset);
        if (distanceToLight >= geometry.z) continue;
        float radiusFraction = distanceToLight / geometry.z;
        float attenuation = pow(1.0 - radiusFraction * radiusFraction, geometry.w);
        if (kind == 1u) {
            float horizontalDistance = length(offset.xy);
            float angle = horizontalDistance > 0.0 ? dot(-offset.xy / horizontalDistance, cone.xy) : 1.0;
            attenuation *= cone.w > cone.z ? smoothstep(cone.z, cone.w, angle) : step(cone.z, angle);
        }
        float facing = max(dot(surfaceNormal, offset / max(distanceToLight, 0.001)), 0.0);
        illumination += 0.7 * color.rgb * facing * attenuation;
    }
    pixel = vec4(encode(clamp(decode(tint.rgb) * illumination, 0.0, 1.0)), 1.0);
}
)";

using Corners = std::array<pxPoint, 4>;
using Normal = std::array<float, 3>;

Corners Footprint(pxPoint center, pxVec2 halfSize) {
    return {{{center.x - halfSize.x, center.y - halfSize.y}, {center.x + halfSize.x, center.y - halfSize.y},
             {center.x + halfSize.x, center.y + halfSize.y}, {center.x - halfSize.x, center.y + halfSize.y}}};
}

Vertex At(pxPoint point, double height, Normal normal, pxColorRgba color) {
    return {{static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(height)}, normal, color};
}

void Quad(Mesh& mesh, Vertex a, Vertex b, Vertex c, Vertex d) {
    mesh.insert(mesh.end(), {a, b, c, c, d, a});
}

} // namespace

void Surface(Mesh& mesh, pxPoint center, pxVec2 halfSize, double height, pxColorRgba color) {
    const auto points = Footprint(center, halfSize);
    constexpr Normal up{0, 0, 1};
    Quad(mesh, At(points[0], height, up, color), At(points[1], height, up, color),
         At(points[2], height, up, color), At(points[3], height, up, color));
}

void Box(Mesh& mesh, pxPoint center, pxVec2 halfSize, double base, double top, pxColorRgba color) {
    const auto points = Footprint(center, halfSize);
    constexpr std::array<Normal, 4> normals{{{0, -1, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}}};
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto next = (i + 1) % points.size();
        const auto normal = normals[i];
        Quad(mesh, At(points[i], base, normal, color), At(points[next], base, normal, color),
             At(points[next], top, normal, color), At(points[i], top, normal, color));
    }
    Surface(mesh, center, halfSize, top, color);
}

pixie::View RoomView(const pixie::Camera2D& camera) {
    const auto ground = camera.MakeView();
    auto projection = ground.ProjectionMatrix();
    const double tilt = camera.TiltDegrees() * std::numbers::pi / 180.0;
    const double tangent = std::tan(tilt);
    if (tangent > 0.0) {
        projection[2][1] = -projection[1][1] * tangent;
        projection[2][3] = projection[1][3] / tangent;
    } else {
        // The floor stays at a uniform distance when looking straight down. Height still changes W.
        static const double halfFieldScale = std::tan(20.0 * std::numbers::pi / 180.0);
        projection[2][3] = projection[1][1] * halfFieldScale;
    }
    constexpr double nearDepth = 0.05;
    constexpr double farDepth = 8.0;
    // Derive the depth test from the same homogeneous distance as the X/Y projection.
    for (int column = 0; column < 4; ++column)
        projection[column][2] = projection[column][3] * (farDepth + nearDepth) / (farDepth - nearDepth);
    projection[3][2] -= 2.0 * nearDepth * farDepth / (farDepth - nearDepth);
    return {ground.ViewMatrix(), projection, ground.Viewport()};
}

pixie::View LiftPlane(const pixie::View& view, double height) {
    auto matrix = view.ViewMatrix();
    matrix[3][2] = height;
    return {matrix, view.ProjectionMatrix(), view.Viewport()};
}

bool RoomMeshRenderer::Create() {
    if (!shader_.Create("Projection room geometry", kVertex, kFragment)) return false;
    vertices_.Create();
    lights_.Create();
    attributes_.Create();
    attributes_.BindBuffer(0, vertices_.Id(), sizeof(Vertex), false);
    attributes_.Attribute(0, 0, 3, GL_FLOAT, offsetof(Vertex, position));
    attributes_.Attribute(1, 0, 4, GL_UNSIGNED_BYTE, offsetof(Vertex, color), true);
    attributes_.Attribute(2, 0, 3, GL_FLOAT, offsetof(Vertex, normal));
    glCreateRenderbuffers(1, &depth_);
    return true;
}

void RoomMeshRenderer::Destroy() {
    if (depth_ != 0) glDeleteRenderbuffers(1, &depth_);
    depth_ = 0;
    depthSize_ = {};
    attributes_.Destroy();
    vertices_.Destroy();
    lights_.Destroy();
    shader_.Destroy();
}

void RoomMeshRenderer::BeginDepth(pixie::FramebufferSize size) {
    if (size.width != depthSize_.width || size.height != depthSize_.height) {
        glNamedRenderbufferStorage(depth_, GL_DEPTH_COMPONENT24, size.width, size.height);
        depthSize_ = size;
    }
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    constexpr float clearDepth = 1.0f;
    glClearBufferfv(GL_DEPTH, 0, &clearDepth);
}

void RoomMeshRenderer::EndDepth() {
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
}

void RoomMeshRenderer::SetLights(std::span<const pixie::LightInstance> lights) {
    lights_.Upload(lights);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, lights_.Id());
    lightCount_ = static_cast<GLint>(lights.size());
}

void RoomMeshRenderer::Draw(const Mesh& mesh, const pixie::View& view, MeshPass pass) {
    vertices_.Upload(std::span<const Vertex>(mesh));
    const pxMat4f matrix(view.ViewProjection());
    glProgramUniformMatrix4fv(shader_.Id(), 0, 1, GL_FALSE, glm::value_ptr(matrix));
    glProgramUniform1i(shader_.Id(), 1, static_cast<GLint>(pass));
    glProgramUniform1i(shader_.Id(), 2, lightCount_);
    glDisable(GL_BLEND);
    glUseProgram(shader_.Id());
    glBindVertexArray(attributes_.Id());
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(mesh.size()));
}

} // namespace projection_room
