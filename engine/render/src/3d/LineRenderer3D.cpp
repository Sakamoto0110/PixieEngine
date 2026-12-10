#include "pixie/render/3d/LineRenderer3D.hpp"

#include "DrawState3D.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <limits>

namespace pixie {
namespace {

constexpr auto kVertex = R"glsl(#version 450 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 tint;
layout(location = 0) uniform mat4 viewProjection;
out vec3 lineColor;
void main() {
    gl_Position = viewProjection * vec4(position, 1.0);
    lineColor = tint;
}
)glsl";

constexpr auto kFragment = R"glsl(#version 450 core
layout(location = 4) uniform float depthBias;
layout(depth_less) out float gl_FragDepth;
in vec3 lineColor;
out vec4 color;
void main() {
    gl_FragDepth = max(0.0, gl_FragCoord.z - depthBias);
    color = vec4(lineColor, 1.0);
}
)glsl";

static_assert(sizeof(LineSegment3D) == 2 * sizeof(LineVertex3D));
static_assert(offsetof(LineSegment3D, last) == sizeof(LineVertex3D));

} // namespace

bool LineRenderer3D::Create() {
    Destroy();
    if (!program_.Create("Lines3D", kVertex, kFragment)) return false;
    array_.Create();
    vertices_.Create();
    glVertexArrayVertexBuffer(array_.Id(), 0, vertices_.Id(), 0, sizeof(LineVertex3D));
    glVertexArrayAttribFormat(array_.Id(), 0, 3, GL_FLOAT, GL_FALSE, offsetof(LineVertex3D, position));
    glVertexArrayAttribFormat(array_.Id(), 1, 3, GL_FLOAT, GL_FALSE, offsetof(LineVertex3D, color));
    for (GLuint attribute = 0; attribute < 2; ++attribute) {
        glEnableVertexArrayAttrib(array_.Id(), attribute);
        glVertexArrayAttribBinding(array_.Id(), attribute, 0);
    }
    return true;
}

void LineRenderer3D::Destroy() {
    array_.Destroy();
    vertices_.Destroy();
    program_.Destroy();
}

bool LineRenderer3D::Draw(const View& view, std::span<const LineSegment3D> segments) {
    return Draw(view, segments, 0.0f);
}

bool LineRenderer3D::Draw(const View& view, std::span<const LineSegment3D> segments, float depthBias) {
    const auto size = view.Viewport();
    if (!program_.IsValid() || size.width <= 0 || size.height <= 0 ||
        !std::isfinite(depthBias) || depthBias < 0.0f || depthBias > 1.0f ||
        segments.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max() / 2)) return false;
    if (segments.empty()) return true;

    const detail::DrawState3D saved;
    GLfloat width = 1.0f;
    glGetFloatv(GL_LINE_WIDTH, &width);
    glLineWidth(1.0f);
    glViewport(0, 0, size.width, size.height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisablei(GL_BLEND, 0);
    glUseProgram(program_.Id());
    const pxMat4f matrix(view.ViewProjection());
    glUniformMatrix4fv(0, 1, GL_FALSE, glm::value_ptr(matrix));
    glUniform1f(4, depthBias);
    glBindVertexArray(array_.Id());
    vertices_.Upload(segments);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(segments.size() * 2));
    glLineWidth(width);
    return true;
}

} // namespace pixie
