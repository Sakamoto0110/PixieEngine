#include "pixie/render/3d/Mesh3D.hpp"

#include "pixie/core/Spatial3D.hpp"

#include <cstddef>
#include <limits>
#include <span>

namespace pixie {
namespace {

static_assert(sizeof(Triangle3D) == 3 * sizeof(std::uint32_t));

void AddFace(Mesh3D& mesh, pxVec3f center, pxVec3f right, pxVec3f up) {
    const auto normal = glm::normalize(glm::cross(right, up));
    const auto start = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({center - right - up, normal, {0, 1}});
    mesh.vertices.push_back({center + right - up, normal, {1, 1}});
    mesh.vertices.push_back({center + right + up, normal, {1, 0}});
    mesh.vertices.push_back({center - right + up, normal, {0, 0}});
    mesh.triangles.push_back({start, start + 1, start + 2});
    mesh.triangles.push_back({start, start + 2, start + 3});
}

} // namespace

bool Mesh3D::IsValid() const {
    if (vertices.empty() || triangles.empty() || vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
        triangles.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) / 3) return false;
    for (const auto& vertex : vertices) {
        if (!IsFinite3D(pxVec3(vertex.position)) || !IsFinite3D(pxVec3(vertex.normal)) ||
            glm::dot(pxVec3(vertex.normal), pxVec3(vertex.normal)) <= 0 ||
            !std::isfinite(vertex.uv.x) || !std::isfinite(vertex.uv.y)) return false;
    }
    for (const auto& [a, b, c] : triangles) {
        if (a >= vertices.size() || b >= vertices.size() || c >= vertices.size()) return false;
        const pxVec3 first = pxVec3(vertices[b].position) - pxVec3(vertices[a].position);
        const pxVec3 second = pxVec3(vertices[c].position) - pxVec3(vertices[a].position);
        const auto cross = glm::cross(first, second);
        if (glm::dot(cross, cross) <= 0) return false;
    }
    return true;
}

Mesh3D MakeBoxMesh3D(pxVec3f halfSize) {
    if (!IsFinite3D(pxVec3(halfSize)) || halfSize.x <= 0 || halfSize.y <= 0 || halfSize.z <= 0) return {};
    Mesh3D mesh;
    mesh.vertices.reserve(24);
    mesh.triangles.reserve(12);
    const pxVec3f x(halfSize.x, 0, 0);
    const pxVec3f y(0, halfSize.y, 0);
    const pxVec3f z(0, 0, halfSize.z);
    AddFace(mesh, x, -z, y);
    AddFace(mesh, -x, z, y);
    AddFace(mesh, y, x, -z);
    AddFace(mesh, -y, x, z);
    AddFace(mesh, z, x, y);
    AddFace(mesh, -z, -x, y);
    return mesh;
}

Mesh3D MakePlaneMesh3D(pxVec2f halfSize) {
    if (!std::isfinite(halfSize.x) || !std::isfinite(halfSize.y) || halfSize.x <= 0 || halfSize.y <= 0) return {};
    Mesh3D mesh;
    AddFace(mesh, pxVec3f(0.0f), {halfSize.x, 0, 0}, {0, 0, -halfSize.y});
    return mesh;
}

bool MeshBuffer3D::Create(const Mesh3D& mesh) {
    return Create(mesh, {});
}

bool MeshBuffer3D::Create(const Mesh3D& mesh, std::span<const pxVec4f> tangents) {
    if (!mesh.IsValid() || (!tangents.empty() && tangents.size() != mesh.vertices.size())) return false;
    struct VertexWithTangent {
        MeshVertex3D vertex;
        pxVec4f tangent;
    };
    Destroy();
    array_.Create();
    vertices_.Create();
    indices_.Create();
    indices_.Upload(std::span<const Triangle3D>(mesh.triangles));
    const auto array = array_.Id();
    if (tangents.empty()) {
        vertices_.Upload(std::span<const MeshVertex3D>(mesh.vertices));
        glVertexArrayVertexBuffer(array, 0, vertices_.Id(), 0, sizeof(MeshVertex3D));
    } else {
        std::vector<VertexWithTangent> packed;
        packed.reserve(mesh.vertices.size());
        for (std::size_t i = 0; i < mesh.vertices.size(); ++i) packed.push_back({mesh.vertices[i], tangents[i]});
        vertices_.Upload(std::span<const VertexWithTangent>(packed));
        glVertexArrayVertexBuffer(array, 0, vertices_.Id(), 0, sizeof(VertexWithTangent));
        glVertexArrayAttribFormat(array, 3, 4, GL_FLOAT, GL_FALSE, offsetof(VertexWithTangent, tangent));
        glEnableVertexArrayAttrib(array, 3);
        glVertexArrayAttribBinding(array, 3, 0);
    }
    glVertexArrayElementBuffer(array, indices_.Id());

    glVertexArrayAttribFormat(array, 0, 3, GL_FLOAT, GL_FALSE, offsetof(MeshVertex3D, position));
    glVertexArrayAttribFormat(array, 1, 3, GL_FLOAT, GL_FALSE, offsetof(MeshVertex3D, normal));
    glVertexArrayAttribFormat(array, 2, 2, GL_FLOAT, GL_FALSE, offsetof(MeshVertex3D, uv));
    for (GLuint attribute = 0; attribute < 3; ++attribute) {
        glEnableVertexArrayAttrib(array, attribute);
        glVertexArrayAttribBinding(array, attribute, 0);
    }
    auto minimum = pxVec3(mesh.vertices.front().position);
    auto maximum = minimum;
    for (const auto& vertex : mesh.vertices) {
        minimum = glm::min(minimum, pxVec3(vertex.position));
        maximum = glm::max(maximum, pxVec3(vertex.position));
    }
    center_ = (minimum + maximum) * 0.5;
    indexCount_ = static_cast<GLsizei>(mesh.triangles.size() * 3);
    return true;
}

void MeshBuffer3D::Destroy() {
    array_.Destroy();
    indices_.Destroy();
    vertices_.Destroy();
    indexCount_ = 0;
    center_ = pxVec3(0.0);
}

} // namespace pixie
