#pragma once

namespace pixie::detail {

inline constexpr auto kMeshVertex3D = R"glsl(#version 450 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 tangent;
layout(location = 0) uniform mat4 viewProjection;
layout(location = 4) uniform mat4 model;
layout(location = 8) uniform mat3 normalMatrix;
layout(location = 161) uniform float winding;
out vec3 worldPosition;
out vec3 worldNormal;
out vec4 worldTangent;
out vec2 texCoord;
void main() {
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = normalMatrix * normal;
    worldTangent = vec4(mat3(model) * tangent.xyz, tangent.w * winding);
    texCoord = uv;
    gl_Position = viewProjection * world;
}
)glsl";

inline constexpr auto kMeshColor3D = R"glsl(#version 450 core
layout(binding = 0) uniform sampler2D albedo;
layout(binding = 1) uniform sampler2DArray shadowMap;
layout(binding = 2) uniform sampler2D normalMap;
layout(binding = 3) uniform sampler2D metallicRoughnessMap;
layout(binding = 4) uniform sampler2D occlusionMap;
layout(binding = 5) uniform sampler2D labelMap;
layout(location = 11) uniform vec4 baseColor;
layout(location = 12) uniform vec3 emissive;
layout(location = 13) uniform vec4 material;
layout(location = 14) uniform int hasAlbedo;
layout(location = 15) uniform vec3 ambient;
layout(location = 16) uniform vec3 eye;
layout(location = 17) uniform int lightCount;
layout(location = 18) uniform ivec2 shadowIndices;
layout(location = 19) uniform vec2 shadowBias;
layout(location = 20) uniform mat4 shadowProjection;
layout(location = 24) uniform vec4 lightPositionKind[32];
layout(location = 56) uniform vec4 lightDirectionRange[32];
layout(location = 88) uniform vec4 lightColorIntensity[32];
layout(location = 120) uniform vec2 lightCone[32];
layout(location = 152) uniform ivec2 albedoEncoding;
layout(location = 153) uniform mat4 secondaryShadowProjection;
layout(location = 157) uniform float glassEdgeStrength;
layout(location = 158) uniform int mapMask;
layout(location = 159) uniform vec2 mapFactors;
layout(location = 160) uniform vec3 tint;
in vec3 worldPosition;
in vec3 worldNormal;
in vec4 worldTangent;
in vec2 texCoord;
out vec4 color;

float visibility(vec3 normal, vec3 light, int slot) {
    mat4 projection = slot == 0 ? shadowProjection : secondaryShadowProjection;
    vec4 clip = projection * vec4(worldPosition, 1.0);
    if (clip.w <= 0.0) return 1.0;
    vec3 coord = clip.xyz / clip.w * 0.5 + 0.5;
    if (any(lessThan(coord, vec3(0.0))) || any(greaterThan(coord, vec3(1.0)))) return 1.0;
    float compare = coord.z - shadowBias[slot] * (1.0 + 2.0 * (1.0 - max(dot(normal, light), 0.0)));
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0).xy);
    float visible = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            visible += compare <= texture(shadowMap, vec3(coord.xy + vec2(x, y) * texel, slot)).r ? 1.0 : 0.0;
        }
    }
    return visible / 9.0;
}

void main() {
    vec4 surface = baseColor;
    if (hasAlbedo != 0) {
        vec4 texel = texture(albedo, texCoord);
        if (albedoEncoding.x != 0 && texel.a > 0.0) texel.rgb /= texel.a;
        if (albedoEncoding.y != 0) {
            texel.rgb = mix(texel.rgb / 12.92, pow((texel.rgb + 0.055) / 1.055, vec3(2.4)),
                            greaterThan(texel.rgb, vec3(0.04045)));
        }
        surface *= texel;
    }
    surface.rgb *= tint;
    if ((mapMask & 8) != 0) {
        float ink = dot(surface.rgb, vec3(0.2126, 0.7152, 0.0722)) > 0.36 ? 0.015 : 0.95;
        surface.rgb = mix(surface.rgb, vec3(ink), texture(labelMap, texCoord).a);
    }
    if (material.w == 1.0 && surface.a < material.z) discard;
    vec3 normal = normalize(gl_FrontFacing ? worldNormal : -worldNormal);
    if ((mapMask & 1) != 0) {
        vec3 tangent = worldTangent.xyz - normal * dot(normal, worldTangent.xyz);
        if (dot(tangent, tangent) > 0.00000001) {
            tangent = normalize(tangent);
            vec3 bitangent = cross(normal, tangent) * worldTangent.w;
            vec3 detail = texture(normalMap, texCoord).xyz * 2.0 - 1.0;
            detail.xy *= mapFactors.x;
            normal = normalize(mat3(tangent, bitangent, normal) * detail);
        }
    }
    vec2 factors = material.xy;
    if ((mapMask & 2) != 0) factors *= texture(metallicRoughnessMap, texCoord).gb;
    float ao = (mapMask & 4) != 0 ? mix(1.0, texture(occlusionMap, texCoord).r, mapFactors.y) : 1.0;
    vec3 view = normalize(eye - worldPosition);
    vec3 result = surface.rgb * ambient * ao + emissive;
    for (int index = 0; index < lightCount; ++index) {
        vec4 source = lightPositionKind[index];
        vec4 aim = lightDirectionRange[index];
        vec3 light = -aim.xyz;
        float attenuation = 1.0;
        if (source.w != 0.0) {
            vec3 difference = source.xyz - worldPosition;
            float distance = length(difference);
            if (distance >= aim.w || distance <= 0.00001) continue;
            light = difference / distance;
            attenuation = 1.0 - distance / aim.w;
            attenuation *= attenuation;
            if (source.w == 2.0) {
                vec2 cone = lightCone[index];
                attenuation *= smoothstep(cone.x, cone.y, dot(-light, aim.xyz));
            }
        }
        float diffuse = max(dot(normal, light), 0.0);
        if (diffuse <= 0.0) continue;
        vec3 halfDirection = light + view;
        float specular = dot(halfDirection, halfDirection) > 0.000001
            ? pow(max(dot(normal, normalize(halfDirection)), 0.0), mix(100.0, 3.0, factors.x))
            : 0.0;
        int slot = index == shadowIndices.x ? 0 : (index == shadowIndices.y ? 1 : -1);
        float shadow = slot >= 0 ? visibility(normal, light, slot) : 1.0;
        vec3 reflection = mix(vec3(0.04), surface.rgb, factors.y);
        vec3 incoming = lightColorIntensity[index].rgb * lightColorIntensity[index].a * attenuation * shadow;
        result += incoming * (surface.rgb * (1.0 - factors.y) * diffuse + reflection * specular);
    }
    float opacity = 1.0;
    if (material.w == 2.0) {
        float grazing = 1.0 - clamp(dot(normal, view), 0.0, 1.0);
        float reflection = glassEdgeStrength * grazing * grazing * grazing;
        result = mix(result, max(result, vec3(0.64, 0.78, 0.90)), reflection);
        opacity = surface.a + surface.a * (1.0 - surface.a) * reflection;
    }
    color = vec4(result, opacity);
}
)glsl";

inline constexpr auto kShadowVertex3D = R"glsl(#version 450 core
layout(location = 0) in vec3 position;
layout(location = 2) in vec2 uv;
layout(location = 0) uniform mat4 viewProjection;
layout(location = 4) uniform mat4 model;
out vec2 texCoord;
void main() {
    texCoord = uv;
    gl_Position = viewProjection * model * vec4(position, 1.0);
}
)glsl";

inline constexpr auto kShadowDepth3D = R"glsl(#version 450 core
layout(binding = 0) uniform sampler2D albedo;
layout(location = 11) uniform vec4 baseColor;
layout(location = 13) uniform vec4 material;
layout(location = 14) uniform int hasAlbedo;
in vec2 texCoord;
void main() {
    float alpha = baseColor.a;
    if (material.w == 1.0) {
        if (hasAlbedo != 0) alpha *= texture(albedo, texCoord).a;
        if (alpha < material.z) discard;
    }
}
)glsl";

} // namespace pixie::detail
