#pragma once

#include "pixie/render/gl/Gl.hpp"

namespace pixie::detail {

// The 3D and existing 2D passes can share the same framebuffer.
class DrawState3D {
public:
    explicit DrawState3D(GLuint textureCount = 0) : textureCount_(textureCount) {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &array_);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunction_);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite_);
        glGetIntegerv(GL_FRONT_FACE, &frontFace_);
        glGetIntegerv(GL_CULL_FACE_MODE, &cullFace_);
        glGetIntegeri_v(GL_BLEND_SRC_RGB, 0, &srcRgb_);
        glGetIntegeri_v(GL_BLEND_DST_RGB, 0, &dstRgb_);
        glGetIntegeri_v(GL_BLEND_SRC_ALPHA, 0, &srcAlpha_);
        glGetIntegeri_v(GL_BLEND_DST_ALPHA, 0, &dstAlpha_);
        glGetIntegeri_v(GL_BLEND_EQUATION_RGB, 0, &blendRgb_);
        glGetIntegeri_v(GL_BLEND_EQUATION_ALPHA, 0, &blendAlpha_);
        if (textureCount_ == 0) return;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture_);
        for (GLuint unit = 0; unit < textureCount_; ++unit) {
            glActiveTexture(GL_TEXTURE0 + unit);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &textures_[unit]);
            glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &textureArrays_[unit]);
            glGetIntegeri_v(GL_SAMPLER_BINDING, unit, &samplers_[unit]);
            glBindSampler(unit, 0);
        }
        glActiveTexture(static_cast<GLenum>(activeTexture_));
    }

    DrawState3D(const DrawState3D&) = delete;
    DrawState3D& operator=(const DrawState3D&) = delete;

    ~DrawState3D() {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(framebuffer));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glUseProgram(static_cast<GLuint>(program_));
        glBindVertexArray(static_cast<GLuint>(array_));
        glDepthFunc(static_cast<GLenum>(depthFunction_));
        glDepthMask(depthWrite_);
        glFrontFace(static_cast<GLenum>(frontFace_));
        glCullFace(static_cast<GLenum>(cullFace_));
        glBlendFuncSeparatei(0, static_cast<GLenum>(srcRgb_), static_cast<GLenum>(dstRgb_),
                            static_cast<GLenum>(srcAlpha_), static_cast<GLenum>(dstAlpha_));
        glBlendEquationSeparatei(0, static_cast<GLenum>(blendRgb_), static_cast<GLenum>(blendAlpha_));
        if (textureCount_ != 0) {
            for (GLuint unit = 0; unit < textureCount_; ++unit) {
                glActiveTexture(GL_TEXTURE0 + unit);
                glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(textures_[unit]));
                glBindTexture(GL_TEXTURE_2D_ARRAY, static_cast<GLuint>(textureArrays_[unit]));
                glBindSampler(unit, static_cast<GLuint>(samplers_[unit]));
            }
            glActiveTexture(static_cast<GLenum>(activeTexture_));
        }
        SetEnabled(GL_DEPTH_TEST, depthTest_);
        SetEnabled(GL_CULL_FACE, cull_);
        if (blend_) glEnablei(GL_BLEND, 0);
        else glDisablei(GL_BLEND, 0);
        SetEnabled(GL_SCISSOR_TEST, scissor_);
    }

    GLint framebuffer = 0;
    GLint viewport[4]{};

    static void SetEnabled(GLenum state, GLboolean enabled) {
        if (enabled) glEnable(state);
        else glDisable(state);
    }

private:
    GLint program_ = 0, array_ = 0, depthFunction_ = 0, frontFace_ = 0, cullFace_ = 0;
    GLint srcRgb_ = 0, dstRgb_ = 0, srcAlpha_ = 0, dstAlpha_ = 0, blendRgb_ = 0, blendAlpha_ = 0;
    GLint activeTexture_ = 0;
    GLint textures_[6]{};
    GLint textureArrays_[6]{};
    GLint samplers_[6]{};
    GLboolean depthWrite_ = GL_TRUE;
    GLboolean depthTest_ = glIsEnabled(GL_DEPTH_TEST);
    GLboolean cull_ = glIsEnabled(GL_CULL_FACE);
    GLboolean blend_ = glIsEnabledi(GL_BLEND, 0);
    GLuint textureCount_;
    GLboolean scissor_ = glIsEnabled(GL_SCISSOR_TEST);
};

} // namespace pixie::detail
