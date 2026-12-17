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
    glCreateFramebuffers(1, &shadowFramebuffer_);
    glNamedFramebufferDrawBuffer(shadowFramebuffer_, GL_NONE);
    glNamedFramebufferReadBuffer(shadowFramebuffer_, GL_NONE);
    shadowSize_ = shadowMapSize;
    if (!AllocateShadowLayers(2)) {
        Destroy();
        return false;
    }
    return true;
}

bool MeshRenderer3D::AllocateShadowLayers(GLsizei count) {
    GLuint texture = 0;
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &texture);
    glTextureStorage3D(texture, 1, GL_DEPTH_COMPONENT24, shadowSize_, shadowSize_, count);
    glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const std::array<float, 4> border{1, 1, 1, 1};
    glTextureParameterfv(texture, GL_TEXTURE_BORDER_COLOR, border.data());
    glNamedFramebufferTextureLayer(shadowFramebuffer_, GL_DEPTH_ATTACHMENT, texture, 0, 0);
    if (glCheckNamedFramebufferStatus(shadowFramebuffer_, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glNamedFramebufferTextureLayer(shadowFramebuffer_, GL_DEPTH_ATTACHMENT, shadowTexture_, 0, 0);
        glDeleteTextures(1, &texture);
        return false;
    }
    if (shadowTexture_) glDeleteTextures(1, &shadowTexture_);
    shadowTexture_ = texture;
    shadowLayers_ = count;
    return true;
}

void MeshRenderer3D::Destroy() {
    draws_.clear();
    color_.Destroy();
    depth_.Destroy();
    if (indirectQueries_.front())
        glDeleteQueries(static_cast<GLsizei>(indirectQueries_.size()), indirectQueries_.data());
    indirectQueries_.fill(0);
    indirectPending_.fill(false);
    indirectRead_ = indirectWrite_ = 0;
    if (shadowFramebuffer_) glDeleteFramebuffers(1, &shadowFramebuffer_);
    if (shadowTexture_) glDeleteTextures(1, &shadowTexture_);
    shadowFramebuffer_ = 0;
    shadowTexture_ = 0;
    shadowSize_ = 0;
    shadowLayers_ = 0;
}

std::size_t MeshRenderer3D::BeginIndirectTimer(GIStatistics3D& statistics) {
    if (!indirectQueries_.front())
        glCreateQueries(GL_TIMESTAMP, static_cast<GLsizei>(indirectQueries_.size()), indirectQueries_.data());
    while (indirectPending_[indirectRead_]) {
        GLint available = GL_FALSE;
        glGetQueryObjectiv(indirectQueries_[indirectRead_ * 2 + 1], GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available) break;
        GLuint64 start = 0, end = 0;
        glGetQueryObjectui64v(indirectQueries_[indirectRead_ * 2], GL_QUERY_RESULT, &start);
        glGetQueryObjectui64v(indirectQueries_[indirectRead_ * 2 + 1], GL_QUERY_RESULT, &end);
        statistics.GIResolveTimeMs = end >= start ? double(end - start) / 1'000'000.0 : 0.0;
        statistics.resolveSampleAvailable = end >= start;
        statistics.resolvedThisFrame = end >= start;
        indirectPending_[indirectRead_] = false;
        indirectRead_ = (indirectRead_ + 1) % indirectPending_.size();
    }
    if (indirectPending_[indirectWrite_]) return indirectPending_.size();
    glQueryCounter(indirectQueries_[indirectWrite_ * 2], GL_TIMESTAMP);
    return indirectWrite_;
}

void MeshRenderer3D::EndIndirectTimer(std::size_t slot) {
    if (slot == indirectPending_.size()) return;
    glQueryCounter(indirectQueries_[slot * 2 + 1], GL_TIMESTAMP);
    indirectPending_[slot] = true;
    indirectWrite_ = (indirectWrite_ + 1) % indirectPending_.size();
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
    if (const auto& sky = lighting.exteriorSky) {
        if (!IsFinite3D(pxVec3(sky->interiorMin)) || !IsFinite3D(pxVec3(sky->interiorMax)) ||
            !IsFinite3D(pxVec3(sky->sky)) || !IsFinite3D(pxVec3(sky->ground)) ||
            glm::any(glm::greaterThanEqual(sky->interiorMin, sky->interiorMax)) ||
            glm::any(glm::lessThan(sky->sky, pxVec3f(0))) ||
            glm::any(glm::lessThan(sky->ground, pxVec3f(0)))) return false;
    }
    const std::size_t requestedShadows = lighting.additionalShadows.size() +
        lighting.shadow.has_value() + lighting.secondaryShadow.has_value();
    if (requestedShadows > kMaxShadows) return false;
    std::array<const ShadowView3D*, kMaxShadows> shadows{};
    std::size_t shadowCount = 0;
    if (lighting.shadow) shadows[shadowCount++] = &*lighting.shadow;
    if (lighting.secondaryShadow) shadows[shadowCount++] = &*lighting.secondaryShadow;
    for (const auto& shadow : lighting.additionalShadows) shadows[shadowCount++] = &shadow;
    std::array<GLint, kMaxLights> shadowSlots;
    shadowSlots.fill(-1);
    for (std::size_t slot = 0; slot < shadowCount; ++slot) {
        const auto* shadow = shadows[slot];
        if (shadow->lightIndex >= lighting.lights.size() ||
            lighting.lights[shadow->lightIndex].kind == LightKind3D::Point ||
            !std::isfinite(shadow->bias) || shadow->bias < 0 ||
            shadowSlots[shadow->lightIndex] >= 0) return false;
        shadowSlots[shadow->lightIndex] = static_cast<GLint>(slot);
    }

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

    const auto layers = static_cast<GLsizei>(shadowCount);
    if (layers > shadowLayers_ && !AllocateShadowLayers(layers)) return false;
    const detail::DrawState3D state(lighting.indirect.texture ? 7 : 6);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisablei(GL_BLEND, 0);

    if (shadowCount > 0) {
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
        for (std::size_t slot = 0; slot < shadowCount; ++slot) {
            const auto* shadow = shadows[slot];
            const auto layer = static_cast<GLint>(slot);
            glNamedFramebufferTextureLayer(shadowFramebuffer_, GL_DEPTH_ATTACHMENT, shadowTexture_, 0, layer);
            const float fullDepth = 1.0f;
            glClearBufferfv(GL_DEPTH, 0, &fullDepth);
            const auto& projection = shadow->view.ViewProjection();
            SetMatrix(depth_.Id(), 0, projection);
            SetMatrix(color_.Id(), 167 + layer, projection);
            glProgramUniform1f(color_.Id(), 295 + layer, shadow->bias);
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
    glProgramUniform1i(color_.Id(), 162, lighting.exteriorSky.has_value());
    if (const auto& sky = lighting.exteriorSky) {
        glProgramUniform3fv(color_.Id(), 163, 1, glm::value_ptr(sky->interiorMin));
        glProgramUniform3fv(color_.Id(), 164, 1, glm::value_ptr(sky->interiorMax));
        glProgramUniform3fv(color_.Id(), 165, 1, glm::value_ptr(sky->sky));
        glProgramUniform3fv(color_.Id(), 166, 1, glm::value_ptr(sky->ground));
    }
    const auto count = static_cast<GLsizei>(lighting.lights.size());
    glProgramUniform1i(color_.Id(), 17, count);
    if (count) {
        glProgramUniform4fv(color_.Id(), 24, count, glm::value_ptr(lights.positions.front()));
        glProgramUniform4fv(color_.Id(), 56, count, glm::value_ptr(lights.directions.front()));
        glProgramUniform4fv(color_.Id(), 88, count, glm::value_ptr(lights.colors.front()));
        glProgramUniform2fv(color_.Id(), 120, count, glm::value_ptr(lights.cones.front()));
        glProgramUniform1iv(color_.Id(), 263, count, shadowSlots.data());
    }
    glProgramUniform1i(color_.Id(), 320, GL_FALSE);
    const auto drawItem = [&](const PreparedDraw& item) {
        const auto& placement = item.placement;
        const auto& material = *placement.material;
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
        glProgramUniform1i(color_.Id(), 319, placement.receivesShadow);
        glBindVertexArray(placement.mesh->array_.Id());
        glDrawElements(GL_TRIANGLES, placement.mesh->indexCount_, GL_UNSIGNED_INT, nullptr);
    };
    const auto blended = std::ranges::find_if(draws_, [](const PreparedDraw& item) {
        return item.placement.material->alpha == MaterialAlpha3D::Blend;
    });
    for (auto item = draws_.begin(); item != blended; ++item) drawItem(*item);

    if (const auto& gi = lighting.indirect; gi.texture && gi.intensity > 0.0f) {
        const auto slot = gi.statistics ? BeginIndirectTimer(*gi.statistics) : indirectPending_.size();
        glBindTextureUnit(6, gi.texture);
        glProgramUniform1i(color_.Id(), 320, GL_TRUE);
        glProgramUniform4f(color_.Id(), 321, gi.origin.x, gi.origin.y, gi.origin.z, gi.spacing);
        glProgramUniform2f(color_.Id(), 322, gi.intensity, gi.visibility);
        glEnablei(GL_BLEND, 0);
        glBlendFuncSeparatei(0, GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
        glDepthFunc(GL_EQUAL);
        glDepthMask(GL_FALSE);
        for (auto item = draws_.begin(); item != blended; ++item) drawItem(*item);
        glDepthFunc(GL_LEQUAL);
        glProgramUniform1i(color_.Id(), 320, GL_FALSE);
        EndIndirectTimer(slot);
    } else {
        indirectPending_.fill(false);
        indirectRead_ = indirectWrite_ = 0;
    }
    if (blended != draws_.end()) {
        glEnablei(GL_BLEND, 0);
        glDepthMask(GL_FALSE);
        glBlendFuncSeparatei(0, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        for (auto item = blended; item != draws_.end(); ++item) drawItem(*item);
    }
    draws_.clear();
    return true;
}

} // namespace pixie
