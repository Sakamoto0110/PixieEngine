#pragma once

#include "pixie/render/Export.hpp"

#include "pixie/render/2d/Font.hpp"
#include "pixie/render/2d/SpriteRenderer.hpp"
#include "pixie/render/gl/Texture.hpp"

#include <pixie/pxColorRgba.hpp>
#include <pixie/pxPoint.hpp>

#include <cstdint>
#include <map>
#include <string_view>
#include <tuple>
#include <utility>

namespace pixie {

// Draws text as sprites, one per glyph, through a SpriteRenderer: the glyphs come from a Font's
// atlases, uploaded here as textures on first use. Text is placed by the top-left of its first
// line, Y down, and drawn in a color with straight alpha.
//
// Owns its textures: Destroy it while the GL context is still current.
class TextRenderer {
public:
    TextRenderer() = default;
    TextRenderer(const TextRenderer&) = delete;
    TextRenderer& operator=(const TextRenderer&) = delete;
    PIXIE_RENDER_API ~TextRenderer();

    /// Submits pixel-snapped text using the clamped Font atlas size, for a 1:1 screen camera.
    /// Keep the generated texture alive until sprites have been flushed.
    PIXIE_RENDER_API void SubmitPixels(SpriteRenderer& sprites, Font& font, std::string_view text, pxPoint at, int pixelSize,
                      pxColorRgba color, int layer = 0);
    // Text `size` world units tall (its em size), for a camera of `zoom` pixels per unit. The atlas
    // is the one at LadderSize(size * zoom), scaled to fit, so zooming makes few atlases.
    PIXIE_RENDER_API void SubmitWorld(SpriteRenderer& sprites, Font& font, std::string_view text, pxPoint at, double size, double zoom,
                     pxColorRgba color, int layer = 0);

    // The texture of `font`'s atlas at `pixelSize`, uploaded on first use, for a caller that places
    // the glyphs itself (a text turned with its entity).
    PIXIE_RENDER_API unsigned AtlasTexture(Font& font, int pixelSize);
    /// Uploads the page of a glyph returned by Font::Layout.
    PIXIE_RENDER_API unsigned AtlasTexture(Font& font, const FontAtlas& atlas);

    // The smallest of 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, and 256 not below `pixels`; 256 above.
    PIXIE_RENDER_API static int LadderSize(double pixels);

    /// Releases the textures for font after all sprite batches that borrow them are flushed.
    PIXIE_RENDER_API void Forget(const Font& font);
    // Releases every texture; they are uploaded again when next used.
    PIXIE_RENDER_API void Destroy();

private:
    PIXIE_RENDER_API const Texture& TextureOf(Font& font, const FontAtlas& atlas);

    std::map<std::tuple<std::uint64_t, int, char32_t>, Texture> textures_;
};

} // namespace pixie
