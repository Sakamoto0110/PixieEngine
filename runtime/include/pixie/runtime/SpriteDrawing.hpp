#pragma once

#include "pixie/runtime/Export.hpp"

#include <pixie/pxRect.hpp>

#include "pixie/render/2d/SpriteRenderer.hpp"

#include <entt/entity/entity.hpp>

#include <pixie/math/pxVec.hpp>
#include <pixie/pxPoint.hpp>

#include <array>
#include <functional>
#include <optional>

namespace pixie {

class Fonts;
class SpriteAnimationPlayback;
class SpriteImages;
class TextRenderer;
class World;
struct Sprite;
struct Text;
struct Transform2D;

// Size and pivot of the drawn rectangle after resolving the sprite source.
struct SpriteGeometry {
    pxVec2 pixelSize;
    pxVec2 pivot;
};

PIXIE_RUNTIME_API SpriteGeometry ResolveSpriteGeometry(const Sprite& sprite, SpriteImages& images);
PIXIE_RUNTIME_API SpriteGeometry ResolveSpriteGeometry(const Sprite& sprite, SpriteImages& images,
                                                     const SpriteAnimationPlayback* playback);
// The resolved size in image pixels before the transform's scale.
PIXIE_RUNTIME_API pxVec2 SpritePixelSize(const Sprite& sprite, SpriteImages& images);

// A point of a sprite of `pixelSize` at `transform`, given in the sprite's own units (0 to 1 across
// the drawn rectangle, Y down: (0, 0) its top-left, (1, 1) its bottom-right), in world units. It
// follows the transform's rotation and mirroring, so an anchor drawn on the image (a pin of a logic
// gate) stays on it however the entity is turned.
PIXIE_RUNTIME_API pxPoint SpritePoint(const Sprite& sprite, const Transform2D& transform, pxVec2 pixelSize, pxPoint uv);
PIXIE_RUNTIME_API pxPoint SpritePoint(const SpriteGeometry& geometry, const Transform2D& transform, pxPoint uv);

// The inverse: a world point in the sprite's own units; nothing when the sprite has no area (a
// scale of 0 on an axis).
PIXIE_RUNTIME_API std::optional<pxPoint> SpriteLocal(const Sprite& sprite, const Transform2D& transform, pxVec2 pixelSize,
                                   pxPoint world);
PIXIE_RUNTIME_API std::optional<pxPoint> SpriteLocal(const SpriteGeometry& geometry, const Transform2D& transform,
                                                   pxPoint world);

// The corners of the rectangle a sprite of `pixelSize` covers at `transform`, in world units: the
// image's top-left, top-right, bottom-right, and bottom-left, in that order.
PIXIE_RUNTIME_API std::array<pxPoint, 4> SpriteCorners(const Sprite& sprite, const Transform2D& transform, pxVec2 pixelSize);
PIXIE_RUNTIME_API std::array<pxPoint, 4> SpriteCorners(const SpriteGeometry& geometry, const Transform2D& transform);

// Whether `point` lies in that rectangle, widened by `tolerance` world units on every side.
PIXIE_RUNTIME_API bool SpriteContains(const Sprite& sprite, const Transform2D& transform, pxVec2 pixelSize, pxPoint point,
                    double tolerance);
PIXIE_RUNTIME_API bool SpriteContains(const SpriteGeometry& geometry, const Transform2D& transform, pxPoint point,
                                     double tolerance);

// What the sprite renderer draws for one entity with a Transform2D: its Sprite, its Text, or both
// (the sprite first), on the layer `layer`.
struct Drawn {
    entt::entity id;
    const Transform2D& transform;
    const Sprite* sprite;
    const Text* text;
    int layer;
};

// Calls `visit` for every Sprite and every Text of an entity with a Transform2D, in the order they
// are drawn: lower layers first, and the World's order (oldest first) within a layer, sprites and
// texts mixed. An entity with both is visited once for each, its sprite first.
PIXIE_RUNTIME_API void ForEachDrawnInOrder(World& world, const std::function<void(const Drawn&)>& visit);

// The same, for sprites alone.
PIXIE_RUNTIME_API void ForEachSpriteInDrawOrder(World& world,
                              const std::function<void(entt::entity, const Transform2D&, const Sprite&)>& visit);

// Where a session's texts get their fonts and atlases, and the camera's pixels per world unit, for
// SubmitSprites.
struct TextSources {
    Fonts& fonts;
    TextRenderer& renderer;
    double zoom = 1.0;
};

// Submits every entity with a Transform2D and a Sprite to `renderer`, interpolated `alpha` of the
// way from its previous transform to its current one, with its image from `images`; and, with
// `texts`, every Text, in the same order (ForEachDrawnInOrder). With `view`, an area of the World
// (PaddedView), only those that may show in it (SpriteInView, TextInView), in the same order. Flush
// the renderer afterwards.
PIXIE_RUNTIME_API void SubmitSprites(World& world, SpriteRenderer& renderer, SpriteImages& images, double alpha,
                   const TextSources* texts = nullptr, const pxRect* view = nullptr);
// The same sprites and texts, in the same order, for the lighting's receiver pass: each one's color
// is its LightReceiver2D (ReceiverColor). Flush with the renderer's receiver pass on.
PIXIE_RUNTIME_API void SubmitSpriteReceivers(World& world, SpriteRenderer& renderer, SpriteImages& images,
                                             double alpha, const TextSources* texts = nullptr,
                                             const pxRect* view = nullptr);
// The same for the emission pass: each one's color is its Emission2D (EmissionColor).
PIXIE_RUNTIME_API void SubmitSpriteEmission(World& world, SpriteRenderer& renderer, SpriteImages& images,
                                            double alpha, const TextSources* texts = nullptr,
                                            const pxRect* view = nullptr);
// The same for the normal pass: a sprite with a NormalMap2D draws its map, with its strength.
PIXIE_RUNTIME_API void SubmitSpriteNormals(World& world, SpriteRenderer& renderer, SpriteImages& images,
                                           double alpha, const TextSources* texts = nullptr,
                                           const pxRect* view = nullptr);

} // namespace pixie
