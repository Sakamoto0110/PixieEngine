#include "pixie/render/3d/ParticleRenderer3D.hpp"

#include "DrawState3D.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <limits>

namespace pixie {
namespace {

constexpr auto kVertex = R"glsl(#version 450 core
layout(location = 0) in vec4 centerSize;
layout(location = 1) in vec4 tint;
layout(location = 2) in vec3 streak;
layout(location = 0) uniform mat4 viewProjection;
layout(location = 4) uniform vec3 right;
layout(location = 5) uniform vec3 up;
out vec2 shapePosition;
flat out float bodyHalfLength;
out vec4 particleColor;
void main() {
    const vec2 corners[6] = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1),
                                    vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    vec2 corner = corners[gl_VertexID];
    particleColor = tint;
    vec2 planar = vec2(dot(streak, right), dot(streak, up));
    float projectedLength = length(planar);
    float radius = centerSize.w * 0.5;
    vec3 offset = (right * corner.x + up * corner.y) * radius;
    bodyHalfLength = 0.0;
    if (projectedLength > 0.00001) {
        vec2 direction = planar / projectedLength;
        vec3 along = right * direction.x + up * direction.y;
        vec3 across = up * direction.x - right * direction.y;
        offset = (streak * 0.5 + along * radius) * corner.x + across * radius * corner.y;
        bodyHalfLength = projectedLength / centerSize.w;
    }
    shapePosition = vec2(corner.x * (bodyHalfLength + 1.0), corner.y);
    gl_Position = viewProjection * vec4(centerSize.xyz + offset, 1.0);
}
)glsl";

constexpr auto kFragment = R"glsl(#version 450 core
in vec2 shapePosition;
flat in float bodyHalfLength;
in vec4 particleColor;
out vec4 color;
void main() {
    vec2 edge = vec2(max(abs(shapePosition.x) - bodyHalfLength, 0.0), shapePosition.y);
    float coverage = 1.0 - smoothstep(0.4, 1.0, length(edge));
    color = vec4(particleColor.rgb, particleColor.a * coverage);
}
)glsl";

bool IsVisible(const Particle3D& particle) {
    return IsFinite3D(particle.position) && IsFinite3D(pxVec3(particle.color)) &&
        particle.color.a > 0 && particle.color.a <= 1 &&
        std::isfinite(particle.diameter) && particle.diameter > 0;
}

pxVec3f Illuminate(const Particle3D& particle, pxVec3f ambient, std::span<const Light3D> lights) {
    for (const auto& light : lights) {
        if (light.intensity <= 0 || !std::isfinite(light.intensity) || !IsFinite3D(pxVec3(light.color))) continue;
        float attenuation = 1.0f;
        if (light.kind != LightKind3D::Directional) {
            const auto toParticle = particle.position - light.position;
            const auto distance = glm::length(toParticle);
            if (!(distance < light.range) || !std::isfinite(light.range)) continue;
            attenuation = 1.0f - static_cast<float>(distance) / light.range;
            attenuation *= attenuation;
            if (light.kind == LightKind3D::Spot && distance > 0) {
                const auto directionLength = glm::length(light.direction);
                if (!std::isfinite(directionLength) || directionLength <= 0) continue;
                const auto cosine = glm::dot(toParticle / distance, light.direction / directionLength);
                const auto inner = std::cos(glm::radians(light.innerAngleDegrees));
                const auto outer = std::cos(glm::radians(light.outerAngleDegrees));
                if (!(inner > outer)) continue;
                attenuation *= glm::smoothstep(outer, inner, static_cast<float>(cosine));
            }
        }
        ambient += light.color * (light.intensity * attenuation);
    }
    const float emission = std::isfinite(particle.emission) ? std::max(particle.emission, 0.0f) : 0.0f;
    return pxVec3f(particle.color) * (ambient + pxVec3f(emission));
}

} // namespace

std::size_t CollectParticleLights3D(std::span<const Particle3D> particles, std::span<Light3D> output) {
    std::size_t count = 0;
    for (const auto& particle : particles) {
        if (count == output.size()) break;
        if (!IsVisible(particle) || !std::isfinite(particle.lightRadius) || particle.lightRadius <= 0 ||
            !std::isfinite(particle.lightIntensity) || particle.lightIntensity <= 0 ||
            glm::any(glm::lessThan(pxVec3f(particle.color), pxVec3f(0)))) continue;
        Light3D light;
        light.position = particle.position;
        light.color = pxVec3f(particle.color);
        light.range = particle.lightRadius;
        light.intensity = particle.lightIntensity * particle.color.a;
        output[count++] = light;
    }
    return count;
}

bool ParticleRenderer3D::Create() {
    Destroy();
    if (!program_.Create("Particles3D", kVertex, kFragment)) return false;
    array_.Create();
    instances_.Create();
    glVertexArrayVertexBuffer(array_.Id(), 0, instances_.Id(), 0, sizeof(Billboard));
    glVertexArrayAttribFormat(array_.Id(), 0, 4, GL_FLOAT, GL_FALSE, offsetof(Billboard, centerSize));
    glVertexArrayAttribFormat(array_.Id(), 1, 4, GL_FLOAT, GL_FALSE, offsetof(Billboard, color));
    glVertexArrayAttribFormat(array_.Id(), 2, 3, GL_FLOAT, GL_FALSE, offsetof(Billboard, streak));
    for (GLuint attribute = 0; attribute < 3; ++attribute) {
        glEnableVertexArrayAttrib(array_.Id(), attribute);
        glVertexArrayAttribBinding(array_.Id(), attribute, 0);
    }
    glVertexArrayBindingDivisor(array_.Id(), 0, 1);
    return true;
}

void ParticleRenderer3D::Destroy() {
    sorted_.clear();
    billboards_.clear();
    array_.Destroy();
    instances_.Destroy();
    program_.Destroy();
}

bool ParticleRenderer3D::Draw(const View& view, std::span<const Particle3D> particles,
                              pxVec3f ambient, std::span<const Light3D> lights) {
    const auto size = view.Viewport();
    if (!program_.IsValid() || size.width <= 0 || size.height <= 0 ||
        particles.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) ||
        !IsFinite3D(pxVec3(ambient))) return false;

    sorted_.clear();
    sorted_.reserve(particles.size());
    for (const auto& particle : particles) {
        if (IsVisible(particle)) sorted_.push_back(&particle);
    }
    if (sorted_.empty()) return true;
    const auto& matrix = view.ViewMatrix();
    const auto depth = [&matrix](const Particle3D& particle) {
        return matrix[0].z * particle.position.x + matrix[1].z * particle.position.y +
            matrix[2].z * particle.position.z;
    };
    std::stable_sort(sorted_.begin(), sorted_.end(), [&](const Particle3D* first, const Particle3D* second) {
        if (first->additive != second->additive) return !first->additive;
        return !first->additive && depth(*first) < depth(*second);
    });

    const detail::DrawState3D state;
    glViewport(0, 0, size.width, size.height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnablei(GL_BLEND, 0);
    glBlendEquationi(0, GL_FUNC_ADD);
    glUseProgram(program_.Id());
    const pxMat4f projection(view.ViewProjection());
    const pxVec3f right(matrix[0].x, matrix[1].x, matrix[2].x);
    const pxVec3f up(matrix[0].y, matrix[1].y, matrix[2].y);
    glProgramUniformMatrix4fv(program_.Id(), 0, 1, GL_FALSE, glm::value_ptr(projection));
    glProgramUniform3fv(program_.Id(), 4, 1, glm::value_ptr(right));
    glProgramUniform3fv(program_.Id(), 5, 1, glm::value_ptr(up));
    glBindVertexArray(array_.Id());

    for (const bool additive : {false, true}) {
        billboards_.clear();
        for (const auto* particle : sorted_) {
            if (particle->additive != additive) continue;
            const auto streak = pxVec3f(particle->streak);
            billboards_.push_back({
                pxVec4f(pxVec3f(particle->position), particle->diameter),
                pxVec4f(Illuminate(*particle, ambient, lights), particle->color.a),
                IsFinite3D(pxVec3(streak)) ? streak : pxVec3f(0)
            });
        }
        if (billboards_.empty()) continue;
        instances_.Upload(std::span<const Billboard>(billboards_));
        glBlendFuncSeparatei(0, GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(billboards_.size()));
    }
    sorted_.clear();
    return true;
}

} // namespace pixie
