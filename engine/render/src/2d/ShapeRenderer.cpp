#include "pixie/render/2d/ShapeRenderer.hpp"
#include "ViewScale.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace pixie {

namespace {

// Polygons with coverage AA use a padded strip. Legacy triangles use their three exact vertices.
// Only per-instance data lives in a buffer.
constexpr std::string_view kVertexShader = R"(#version 450 core
layout(location = 0) in vec2 aPosition;
layout(location = 1) in float aRotation;
layout(location = 2) in vec2 aScale;
layout(location = 3) in vec4 aColor;

layout(location = 0) uniform mat4 uViewProjection;
layout(location = 1) uniform int uKind;
layout(location = 2) uniform float uPixel;

out vec2 vLocal;
flat out vec2 vHalfSize;
out vec4 vColor;

const vec2 kTriangle[3] = vec2[](vec2(1.0, 0.0), vec2(-0.7, 0.6), vec2(-0.7, -0.6));

void main() {
    vec2 corner = vec2((gl_VertexID & 1) == 0 ? -1.0 : 1.0, (gl_VertexID & 2) == 0 ? -1.0 : 1.0);
    bool polygonAA = uPixel > 0.0 && (uKind == 0 || uKind == 3);
    vec2 local = uKind == 0 && !polygonAA ? kTriangle[gl_VertexID] : corner;
    vec2 scaled = local * aScale;
    vHalfSize = abs(aScale);
    if (polygonAA) {
        local = corner * (vHalfSize + uPixel);
        scaled = local * mix(vec2(-1.0), vec2(1.0), greaterThanEqual(aScale, vec2(0.0)));
    }
    float c = cos(aRotation);
    float s = sin(aRotation);
    vec2 world = aPosition + vec2(c * scaled.x - s * scaled.y, s * scaled.x + c * scaled.y);
    gl_Position = uViewProjection * vec4(world, 0.0, 1.0);
    vLocal = local;
    vColor = aColor;
}
)";

// Coverage is evaluated in the same passes as the lit color, receiver, and emission data.
// Circles and rings keep their existing radial coverage.
constexpr std::string_view kFragmentShader = R"(#version 450 core
in vec2 vLocal;
flat in vec2 vHalfSize;
in vec4 vColor;

layout(location = 1) uniform int uKind;
layout(location = 2) uniform float uPixel;

out vec4 oColor;

const float kRingPixels = 2.0;

float edgeCoverage(vec2 from, vec2 to) {
    vec2 edge = to - from;
    vec2 offset = vLocal - from;
    float distance = edge.x * offset.y - edge.y * offset.x;
    return clamp(0.5 + distance / max(fwidth(distance), 1e-8), 0.0, 1.0);
}

void main() {
    float coverage = 1.0;
    if (uKind == 1 || uKind == 2) {
        float distance = length(vLocal);
        float edge = fwidth(distance);
        coverage = 1.0 - smoothstep(1.0 - edge, 1.0, distance);
        if (uKind == 2) {
            float inner = 1.0 - kRingPixels * edge;
            coverage *= smoothstep(inner - edge, inner, distance);
        }
    } else if (uPixel > 0.0) {
        if (min(vHalfSize.x, vHalfSize.y) <= 0.0) discard;
        if (uKind == 0) {
            vec2 a = vec2(1.0, 0.0) * vHalfSize;
            vec2 b = vec2(-0.7, 0.6) * vHalfSize;
            vec2 c = vec2(-0.7, -0.6) * vHalfSize;
            coverage = edgeCoverage(a, b) * edgeCoverage(b, c) * edgeCoverage(c, a);
        } else {
            vec2 width = max(fwidth(vLocal), vec2(1e-8));
            vec2 axes = clamp(0.5 + (vHalfSize - abs(vLocal)) / width, 0.0, 1.0);
            coverage = axes.x * axes.y;
        }
    }
    if (coverage <= 0.0) discard;
    oColor = vec4(vColor.rgb, vColor.a * coverage);
}
)";

constexpr GLint kViewProjectionLocation = 0;
constexpr GLint kKindLocation = 1;
constexpr GLint kPixelLocation = 2;

// The lighting's receiver pass (LightRenderer): the same coverage, but the instance color carries
// a receiver instead of a color, red its light layers, green whether it is unlit, blue the shape's
// own alpha. A pixel at least half covered replaces the receiver below it; the rest leave it.
std::string ReceiverFragmentShader() {
    std::string source(kFragmentShader);
    const std::string_view color = "oColor = vec4(vColor.rgb, vColor.a * coverage);";
    source.replace(source.find(color), color.size(), "oColor = vec4(vColor.rg, 0.0, step(0.5, vColor.b * coverage));");
    return source;
}

// The lighting's emission pass: the instance color carries an emissive tint in RGB and intensity / 16
// in alpha; the tint glows as linear radiance over the shape's coverage, and a shape that does not
// glow still covers what glows below it.
std::string EmissionFragmentShader() {
    std::string source(kFragmentShader);
    const std::string_view color = "oColor = vec4(vColor.rgb, vColor.a * coverage);";
    source.replace(source.find(color), color.size(),
                   "vec3 c = vColor.rgb;\n"
                   "    oColor = vec4(mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c)) * (vColor.a * 16.0), "
                   "coverage);");
    return source;
}

} // namespace

bool ShapeRenderer::Create() {
    if (!program_.Create("ShapeRenderer", kVertexShader, kFragmentShader) ||
        !receiverProgram_.Create("ShapeRenderer receivers", kVertexShader, ReceiverFragmentShader()) ||
        !emissionProgram_.Create("ShapeRenderer emission", kVertexShader, EmissionFragmentShader())) {
        return false;
    }
    instances_.Create();
    vertexArray_.Create();
    vertexArray_.BindBuffer(0, instances_.Id(), sizeof(ShapeInstance), true);
    vertexArray_.Attribute(0, 0, 2, GL_FLOAT, offsetof(ShapeInstance, position));
    vertexArray_.Attribute(1, 0, 1, GL_FLOAT, offsetof(ShapeInstance, rotation));
    vertexArray_.Attribute(2, 0, 2, GL_FLOAT, offsetof(ShapeInstance, scale));
    vertexArray_.Attribute(3, 0, 4, GL_UNSIGNED_BYTE, offsetof(ShapeInstance, color), true);
    return true;
}

void ShapeRenderer::Destroy() {
    vertexArray_.Destroy();
    instances_.Destroy();
    emissionProgram_.Destroy();
    receiverProgram_.Destroy();
    program_.Destroy();
}

void ShapeRenderer::Draw(ShapeKind kind, std::span<const ShapeInstance> instances,
                         const View& view) {
    if (instances.empty()) {
        return;
    }
    instances_.Upload(instances);

    const GLuint program = pass_ == LightingPass::Receivers ? receiverProgram_.Id()
                          : pass_ == LightingPass::Emission ? emissionProgram_.Id()
                                                            : program_.Id();
    const pxMat4f viewProjection(view.ViewProjection());
    glProgramUniformMatrix4fv(program, kViewProjectionLocation, 1, GL_FALSE,
                              glm::value_ptr(viewProjection));
    glProgramUniform1i(program, kKindLocation, static_cast<GLint>(kind));
    const double density = polygonAntialiasing_ ? PixelsPerWorldUnit(view) : 0.0;
    const float pixel = density > 0.0 ? static_cast<float>(1.0 / density) : 0.0f;
    glProgramUniform1f(program, kPixelLocation, pixel);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(program);
    glBindVertexArray(vertexArray_.Id());
    const bool isTriangle = kind == ShapeKind::Triangle && pixel == 0.0f;
    glDrawArraysInstanced(isTriangle ? GL_TRIANGLES : GL_TRIANGLE_STRIP, 0, isTriangle ? 3 : 4,
                          static_cast<GLsizei>(instances.size()));
}

void ShapeRenderer::Submit(ShapeKind kind, const ShapeInstance& instance) {
    pending_[static_cast<std::size_t>(kind)].push_back(instance);
}

void ShapeRenderer::Flush(const View& view) {
    for (std::size_t kind = 0; kind < pending_.size(); ++kind) {
        Draw(static_cast<ShapeKind>(kind), pending_[kind], view);
        pending_[kind].clear();
    }
}

std::size_t ShapeRenderer::PendingCount() const {
    std::size_t count = 0;
    for (const auto& kind : pending_) {
        count += kind.size();
    }
    return count;
}

} // namespace pixie
