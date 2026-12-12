#include "pixie/render/3d/MeshRenderer3D.hpp"

#include "DrawState3D.hpp"
#include "MeshShaders3D.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <cassert>

namespace pixie {
namespace {

struct ShaderLights {
    std::array<pxVec4f, MeshRenderer3D::kMaxLights> positions;
    std::array<pxVec4f, MeshRenderer3D::kMaxLights> directions;
    std::array<pxVec4f, MeshRenderer3D::kMaxLights> colors;
    std::array<pxVec2f, MeshRenderer3D::kMaxLights> cones;
};

bool EncodeLight(const Light3D& light, std::size_t index, ShaderLights& result) {
    if (!IsFinite3D(light.position) || !IsFinite3D(pxVec3(light.color)) ||
        glm::any(glm::lessThan(light.color, pxVec3f(0))) ||
        !std::isfinite(light.intensity) || light.intensity < 0) return false;
    if (light.kind != LightKind3D::Directional && (!std::isfinite(light.range) || light.range <= 0)) return false;
    pxVec3 direction(0.0);
    if (light.kind != LightKind3D::Point) {
        const auto length = glm::length(light.direction);
        if (!std::isfinite(length) || length <= 0) return false;
        direction = light.direction / length;
    }
    result.cones[index] = pxVec2f(0.0f);
    if (light.kind == LightKind3D::Spot) {
        if (!std::isfinite(light.innerAngleDegrees) || !std::isfinite(light.outerAngleDegrees) ||
            light.innerAngleDegrees < 0 || light.outerAngleDegrees <= light.innerAngleDegrees ||
            light.outerAngleDegrees >= 90) return false;
        result.cones[index] = {std::cos(glm::radians(light.outerAngleDegrees)), std::cos(glm::radians(light.innerAngleDegrees))};
    }
    result.positions[index] = pxVec4f(pxVec3f(light.position), static_cast<float>(light.kind));
    result.directions[index] = pxVec4f(pxVec3f(direction), light.range);
    result.colors[index] = pxVec4f(light.color, light.intensity);
    return true;
}

bool ValidMaterial(const VisualMaterial3D& material) {
    const auto unitRange = [](float value) { return value >= 0 && value <= 1; };
    return IsFinite3D(pxVec3(material.baseColor)) && unitRange(material.baseColor.a) &&
        IsFinite3D(pxVec3(material.emissive)) && unitRange(material.roughness) &&
        unitRange(material.metallic) && unitRange(material.alphaCutoff) &&
        unitRange(material.glassEdgeStrength) &&
        (!material.albedo || material.albedo->IsValid());
}

void SetMaterial(GLuint program, const VisualMaterial3D& material) {
    glProgramUniform4fv(program, 11, 1, glm::value_ptr(material.baseColor));
    glProgramUniform4f(program, 13, material.roughness, material.metallic, material.alphaCutoff,
                       static_cast<float>(material.alpha));
    glProgramUniform1i(program, 14, material.albedo ? 1 : 0);
    if (material.albedo) glBindTextureUnit(0, material.albedo->Id());
}

void SetMatrix(GLuint program, GLint location, const pxMat4& matrix) {
    const pxMat4f value(matrix);
    glProgramUniformMatrix4fv(program, location, 1, GL_FALSE, glm::value_ptr(value));
}

} // namespace

MeshRenderer3D::~MeshRenderer3D() {
    assert(shadowFramebuffer_ == 0 && "Destroy the 3D renderer while the GL context is current");
}

bool MeshRenderer3D::Create(int shadowMapSize) {
    if (shadowMapSize <= 0) return false;
    GLint maxSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    if (shadowMapSize > maxSize) return false;

    Destroy();
    if (!color_.Create("Mesh3D", detail::kMeshVertex3D, detail::kMeshColor3D) ||
        !depth_.Create("Mesh3D shadows", detail::kShadowVertex3D, detail::kShadowDepth3D)) {
        Destroy();
        return false;
    }
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &shadowTexture_);
    glTextureStorage3D(shadowTexture_, 1, GL_DEPTH_COMPONENT24, shadowMapSize, shadowMapSize, 2);
    glTextureParameteri(shadowTexture_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(shadowTexture_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(shadowTexture_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTextureParameteri(shadowTexture_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const std::array<float, 4> border{1, 1, 1, 1};
    glTextureParameterfv(shadowTexture_, GL_TEXTURE_BORDER_COLOR, border.data());

    glCreateFramebuffers(1, &shadowFramebuffer_);
    glNamedFramebufferTextureLayer(shadowFramebuffer_, GL_DEPTH_ATTACHMENT, shadowTexture_, 0, 0);
    glNamedFramebufferDrawBuffer(shadowFramebuffer_, GL_NONE);
    glNamedFramebufferReadBuffer(shadowFramebuffer_, GL_NONE);
    if (glCheckNamedFramebufferStatus(shadowFramebuffer_, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        Destroy();
        return false;
    }
    shadowSize_ = shadowMapSize;
    return true;
}

void MeshRenderer3D::Destroy() {
    draws_.clear();
    color_.Destroy();
    depth_.Destroy();
    if (shadowFramebuffer_) glDeleteFramebuffers(1, &shadowFramebuffer_);
    if (shadowTexture_) glDeleteTextures(1, &shadowTexture_);
    shadowFramebuffer_ = 0;
    shadowTexture_ = 0;
    shadowSize_ = 0;
}

bool MeshRenderer3D::Draw(const View& view, std::span<const MeshDraw3D> meshes, const Lighting3D& lighting) {
    std::vector<MeshPlacement3D> placements;
    placements.reserve(meshes.size());
    for (const auto& item : meshes) {
        if (!item.transform.IsValid()) return false;
        MeshPlacement3D placement;
        placement.mesh = item.mesh;
        placement.matrix = item.transform.Matrix();
        placement.material = item.sharedMaterial ? item.sharedMaterial : &item.material;
        placement.castsShadow = item.castsShadow;
        placement.receivesShadow = item.receivesShadow;
        placements.push_back(placement);
    }
    return DrawPlacements(view, placements, lighting);
}

bool MeshRenderer3D::DrawPlacements(const View& view, std::span<const MeshPlacement3D> meshes,
                                    const Lighting3D& lighting) {
    const auto viewport = view.Viewport();
    if (!color_.IsValid() || viewport.width <= 0 || viewport.height <= 0 ||
        !IsFinite3D(pxVec3(lighting.ambient)) || lighting.lights.size() > kMaxLights) return false;
    const std::array shadows{
        lighting.shadow ? &*lighting.shadow : nullptr,
        lighting.secondaryShadow ? &*lighting.secondaryShadow : nullptr
    };
    for (const auto* shadow : shadows) {
        if (shadow && (shadow->lightIndex >= lighting.lights.size() ||
            lighting.lights[shadow->lightIndex].kind == LightKind3D::Point ||
            !std::isfinite(shadow->bias) || shadow->bias < 0)) return false;
    }
    if (shadows[0] && shadows[1] && shadows[0]->lightIndex == shadows[1]->lightIndex) return false;

    ShaderLights lights;
    for (std::size_t index = 0; index < lighting.lights.size(); ++index) {
        if (!EncodeLight(lighting.lights[index], index, lights)) return false;
    }

    draws_.clear();
    draws_.reserve(meshes.size());
    for (const auto& item : meshes) {
        if (!item.mesh || !item.mesh->IsValid() || !item.material || !ValidMaterial(*item.material)) return false;
        const double depth = -(view.ViewMatrix() * item.matrix * pxVec4(item.mesh->center_, 1.0)).z;
        const auto det = glm::determinant(glm::dmat3(item.matrix));
        if (!std::isfinite(depth) || !std::isfinite(det) || det == 0.0) return false;
        draws_.push_back({item, depth, det < 0});
    }
    std::stable_sort(draws_.begin(), draws_.end(), [](const PreparedDraw& first, const PreparedDraw& second) {
        const bool firstBlend = first.placement.material->alpha == MaterialAlpha3D::Blend;
        const bool secondBlend = second.placement.material->alpha == MaterialAlpha3D::Blend;
        if (firstBlend != secondBlend) return !firstBlend;
        return firstBlend && first.viewDepth > second.viewDepth;
    });

    const detail::DrawState3D state(6);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisablei(GL_BLEND, 0);

    if (shadows[0] || shadows[1]) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, shadowFramebuffer_);
        glViewport(0, 0, shadowSize_, shadowSize_);
        const auto scissor = glIsEnabled(GL_SCISSOR_TEST);
        const auto polygonOffset = glIsEnabled(GL_POLYGON_OFFSET_FILL);
        GLfloat oldOffsetFactor = 0.0f, oldOffsetUnits = 0.0f;
        glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &oldOffsetFactor);
        glGetFloatv(GL_POLYGON_OFFSET_UNITS, &oldOffsetUnits);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_CULL_FACE);
        // Move the stored depth behind the caster by an amount proportional to its slope.
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.0f, 4.0f);
        glUseProgram(depth_.Id());
        for (std::size_t slot = 0; slot < shadows.size(); ++slot) {
            const auto* shadow = shadows[slot];
            if (!shadow) continue;
            const auto layer = static_cast<GLint>(slot);
            glNamedFramebufferTextureLayer(shadowFramebuffer_, GL_DEPTH_ATTACHMENT, shadowTexture_, 0, layer);
            const float fullDepth = 1.0f;
            glClearBufferfv(GL_DEPTH, 0, &fullDepth);
            const auto& projection = shadow->view.ViewProjection();
            SetMatrix(depth_.Id(), 0, projection);
            SetMatrix(color_.Id(), slot == 0 ? 20 : 153, projection);
            for (const auto& item : draws_) {
                if (!item.placement.castsShadow || item.placement.material->alpha == MaterialAlpha3D::Blend) continue;
                SetMatrix(depth_.Id(), 4, item.placement.matrix);
                SetMaterial(depth_.Id(), *item.placement.material);
                glBindVertexArray(item.placement.mesh->array_.Id());
                glDrawElements(GL_TRIANGLES, item.placement.mesh->indexCount_, GL_UNSIGNED_INT, nullptr);
            }
        }
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(state.framebuffer));
        detail::DrawState3D::SetEnabled(GL_SCISSOR_TEST, scissor);
        detail::DrawState3D::SetEnabled(GL_POLYGON_OFFSET_FILL, polygonOffset);
        glPolygonOffset(oldOffsetFactor, oldOffsetUnits);
        glBindTextureUnit(1, shadowTexture_);
        glProgramUniform2f(color_.Id(), 19, shadows[0] ? shadows[0]->bias : 0, shadows[1] ? shadows[1]->bias : 0);
    }

    glViewport(0, 0, viewport.width, viewport.height);
    glUseProgram(color_.Id());
    glCullFace(GL_BACK);
    glBlendEquationi(0, GL_FUNC_ADD);
    glBlendFuncSeparatei(0, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    SetMatrix(color_.Id(), 0, view.ViewProjection());
    const auto eye = pxVec3f(glm::inverse(view.ViewMatrix())[3]);
    glProgramUniform3fv(color_.Id(), 15, 1, glm::value_ptr(lighting.ambient));
    glProgramUniform3fv(color_.Id(), 16, 1, glm::value_ptr(eye));
    const auto count = static_cast<GLsizei>(lighting.lights.size());
    glProgramUniform1i(color_.Id(), 17, count);
    if (count) {
        glProgramUniform4fv(color_.Id(), 24, count, glm::value_ptr(lights.positions.front()));
        glProgramUniform4fv(color_.Id(), 56, count, glm::value_ptr(lights.directions.front()));
        glProgramUniform4fv(color_.Id(), 88, count, glm::value_ptr(lights.colors.front()));
        glProgramUniform2fv(color_.Id(), 120, count, glm::value_ptr(lights.cones.front()));
    }
    bool blending = false;
    for (const auto& item : draws_) {
        const auto& placement = item.placement;
        const auto& material = *placement.material;
        if (material.alpha == MaterialAlpha3D::Blend && !blending) {
            glEnablei(GL_BLEND, 0);
            glDepthMask(GL_FALSE);
            blending = true;
        }
        detail::DrawState3D::SetEnabled(GL_CULL_FACE, material.doubleSided ? GL_FALSE : GL_TRUE);
        glFrontFace(item.mirrored ? GL_CW : GL_CCW);
        SetMatrix(color_.Id(), 4, placement.matrix);
        const auto normalMatrix = glm::mat3(glm::transpose(glm::inverse(glm::dmat3(placement.matrix))));
        glProgramUniformMatrix3fv(color_.Id(), 8, 1, GL_FALSE, glm::value_ptr(normalMatrix));
        SetMaterial(color_.Id(), material);
        glProgramUniform2i(color_.Id(), 152, material.albedoPremultiplied ? 1 : 0, material.albedoSrgb ? 1 : 0);
        glProgramUniform1f(color_.Id(), 157, material.glassEdgeStrength);
        const std::array maps{placement.maps.normal, placement.maps.metallicRoughness, placement.maps.occlusion, placement.label};
        int mapMask = 0;
        for (GLuint i = 0; i < maps.size(); ++i) {
            if (!maps[i]) continue;
            glBindTextureUnit(i + 2, maps[i]->Id());
            mapMask |= 1 << i;
        }
        glProgramUniform1i(color_.Id(), 158, mapMask);
        glProgramUniform2f(color_.Id(), 159, placement.maps.normalScale, placement.maps.occlusionStrength);
        glProgramUniform3fv(color_.Id(), 160, 1, glm::value_ptr(placement.tint));
        glProgramUniform1f(color_.Id(), 161, item.mirrored ? -1.f : 1.f);
        glProgramUniform3fv(color_.Id(), 12, 1, glm::value_ptr(material.emissive));
        const auto shadowIndex = [&](std::size_t slot) {
            return shadows[slot] && placement.receivesShadow ? static_cast<int>(shadows[slot]->lightIndex) : -1;
        };
        glProgramUniform2i(color_.Id(), 18, shadowIndex(0), shadowIndex(1));
        glBindVertexArray(placement.mesh->array_.Id());
        glDrawElements(GL_TRIANGLES, placement.mesh->indexCount_, GL_UNSIGNED_INT, nullptr);
    }
    draws_.clear();
    return true;
}

} // namespace pixie
