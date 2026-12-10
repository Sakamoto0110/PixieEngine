#pragma once

#include "pixie/render/Export.hpp"

#include "pixie/render/gl/Gl.hpp"
#include "pixie/core/FramebufferSize.hpp"

namespace pixie {

// Operations on the current context and currently bound framebuffer.
PIXIE_RENDER_API void ClearColor(float red, float green, float blue, float alpha = 1.0f);
PIXIE_RENDER_API void SetViewport(FramebufferSize size);
PIXIE_RENDER_API void ClearDepth();


// An offscreen framebuffer with one RGBA8 color texture, for drawing into a texture that something
// else displays: an editor's viewport, a capture, a test. The texture's first row is the bottom of
// the image, as OpenGL has it; a host that draws with Y down (Dear ImGui, for example) flips it
// with its texture coordinates.
//
// Owns its GL objects: Destroy it while the context is still current.
class RenderTarget {
public:
    RenderTarget() = default;
    RenderTarget(const RenderTarget&) = delete;
    RenderTarget& operator=(const RenderTarget&) = delete;
    PIXIE_RENDER_API ~RenderTarget();

    /// Replaces the framebuffer at size. A nonpositive size or incomplete target leaves it empty.
    PIXIE_RENDER_API bool Create(FramebufferSize size);
    /// Creates a color target with a 24-bit depth attachment for 3D passes.
    PIXIE_RENDER_API bool CreateWithDepth(FramebufferSize size);
    /// Reuses a valid same-size target and preserves the selected depth mode.
    PIXIE_RENDER_API bool Resize(FramebufferSize size);
    PIXIE_RENDER_API void Destroy();

    // Draws into the target from now on, with the viewport covering it.
    PIXIE_RENDER_API void Bind() const;
    /// Binds framebuffer zero for reading and drawing, leaving the viewport unchanged.
    PIXIE_RENDER_API static void BindDefault();

    GLuint ColorTexture() const { return texture_; }
    GLuint Framebuffer() const { return framebuffer_; }
    FramebufferSize Size() const { return size_; }
    bool HasDepth() const { return depth_ != 0; }
    bool IsValid() const { return framebuffer_ != 0; }

private:
    bool CreateAttachments(FramebufferSize size, bool withDepth);

    GLuint framebuffer_ = 0;
    GLuint texture_ = 0;
    GLuint depth_ = 0;
    bool depthRequested_ = false;
    FramebufferSize size_;
};

} // namespace pixie
