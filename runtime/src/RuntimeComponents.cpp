#include "pixie/runtime/InputControl.hpp"
#include "pixie/runtime/InputTriggers.hpp"
#include "pixie/runtime/Acceleration2D.hpp"
#include "pixie/runtime/Attractor.hpp"
#include "pixie/runtime/AttractorAffector.hpp"
#include "pixie/runtime/ComponentTypes.hpp"
#include "pixie/render/2d/Camera2D.hpp"
#include "pixie/runtime/CameraBounds2D.hpp"
#include "pixie/runtime/InteractionAffector.hpp"
#include "pixie/runtime/Lighting2D.hpp"
#include "pixie/runtime/ParticleSpawner.hpp"
#include "pixie/runtime/ParticleSystem.hpp"
#include "pixie/runtime/ParticlePhysics2D.hpp"
#include "pixie/runtime/Path.hpp"
#include "pixie/runtime/Shape.hpp"
#include "pixie/runtime/Sprite.hpp"
#include "pixie/runtime/Text.hpp"
#include "pixie/runtime/Transform2D.hpp"
#include "pixie/runtime/Velocity2D.hpp"
#include "pixie/runtime/SceneMovement2D.hpp"
#include "pixie/runtime/StaticModel3D.hpp"

namespace pixie {
struct RuntimeComponentRegistration {
    static void Admit(ComponentTypes& types, std::size_t first) {
        for (std::size_t index = first; index < types.types_.size(); ++index) {
            types.runtimeV2Import_[index] = true;
        }
    }
};
namespace {

// Version 1 saved the motor's own downward acceleration as `gravity`. Version 2 takes the World's
// gravity, which is 1100 down without PhysicsSettings2D: the old acceleration over 1100 keeps a motor
// falling as it did without settings, and as the version 1 bridge made it fall with them.
void UpgradeCharacterMotor(CharacterMotor2D& motor, int savedVersion, LegacyFields& legacy) {
    const auto gravity = legacy.find("gravity");
    if (savedVersion < 2 && gravity != legacy.end()) {
        motor.gravityScale = gravity->second.x / 1100.0;
        legacy.erase(gravity);
    }
}

// The particle affectors act on the particles of a system on the same entity.
std::string NeedsParticleSystem(const World& world, entt::entity entity) {
    return world.Registry().all_of<ParticleSystem>(entity)
        ? ""
        : "Add a ParticleSystem first: this acts on the particles of a system on the same entity.";
}

} // namespace

void DescribeRuntimeComponents(ComponentTypes& types) {
    const std::size_t firstRuntimeType = types.All().size();
    types.Add<Transform2D>("Transform2D")
        .Field<&Transform2D::position>("position")
        .Tooltip("Where the entity is, in world units; Y points down.")
        .Scrub(1.0)
        .Field<&Transform2D::rotation>("rotation")
        .Tooltip("Turn from +X toward +Y, clockwise on screen, in degrees.")
        .Degrees()
        .Range(-360.0, 360.0)
        .Scrub(1.0)
        .Field<&Transform2D::scale>("scale")
        .Tooltip("Multiplies the shape's size on each axis.")
        .Range(0.0, 100.0, 0.01)
        .Scrub(0.01);
    types.Add<CameraComponent2D>("Camera2D")
        .Field<&CameraComponent2D::zoom>("zoom").Range(0.0001, 10000).Scrub(0.01)
        .Tooltip("Projection zoom of this authored camera. Invalid values use the next viewport camera fallback.")
        .Field<&CameraComponent2D::enabled>("enabled")
        .Tooltip("Whether this authored camera can be selected by a viewport or default camera reference.");
    types.Add<CameraTilt2D>("CameraTilt2D")
        .Field<&CameraTilt2D::degrees>("degrees").Range(0.0, Camera2D::kMaxTiltDegrees).Scrub(1.0)
        .Tooltip("Tilt from straight down in degrees. Zero uses an orthographic view.");
    types.Add<CameraBounds2D>("CameraBounds2D")
        .Field<&CameraBounds2D::minimum>("minimum")
        .Tooltip("Top-left corner of the allowed camera area in world units.").Scrub(1.0)
        .Field<&CameraBounds2D::maximum>("maximum")
        .Tooltip("Bottom-right corner in world units. Both coordinates must exceed the minimum to apply the limits.").Scrub(1.0);
    types.Add<Velocity2D>("Velocity2D")
        .Field<&Velocity2D::linear>("linear")
        .Tooltip("How fast the entity moves, in world units per second. The World adds it to the position "
                 "after every Behaviour has run.")
        .Scrub(1.0)
        .Field<&Velocity2D::angular>("angular")
        .Tooltip("How fast the entity turns, in degrees per second.")
        .Degrees("°/s")
        .Scrub(1.0);
    types.Add<Acceleration2D>("Acceleration2D")
        .Field<&Acceleration2D::linear>("linear")
        .Tooltip("How fast the velocity changes, in world units per second squared. A steering Behaviour "
                 "rewrites it every step, so an edit there lasts one step.")
        .Scrub(1.0);
    types.Add<Shape>("Shape")
        .Field<&Shape::kind>("kind", {"Triangle", "Circle", "Ring", "Quad"})
        .Tooltip("Which shape the renderer draws.")
        .Field<&Shape::size>("size")
        .Tooltip("Half width and half height, in world units, before the transform's scale.")
        .Range(0.0, 10000.0)
        .Scrub(0.5)
        .Field<&Shape::color>("color")
        .Tooltip("Red, green, blue, and alpha.")
        .Field<&Shape::visible>("visible")
        .Tooltip("Whether it is drawn and picked; a hidden one keeps its place and is still saved.");
    types.Add<Sprite>("Sprite")
        .Version(3)
        .Field<&Sprite::image>("image")
        .Asset("png")
        .Tooltip("The PNG drawn, relative to the project folder. One image pixel is one world unit, times "
                 "the transform's scale.")
        .Field<&Sprite::region>("region")
        .Tooltip("The part of the image drawn, in pixels from its top-left: x, y, width, height. Zero width "
                 "or height draws the whole image.")
        .Scrub(1.0)
        .Field<&Sprite::pivot>("pivot")
        .Tooltip("Where the position falls in the sprite, and what it turns around: (0, 0) is its top-left, "
                 "(1, 1) its bottom-right, (0.5, 0.5) its center.")
        .Range(0.0, 1.0)
        .Scrub(0.01)
        .Field<&Sprite::color>("color")
        .Tooltip("Multiplies the image: red, green, blue, and alpha. White draws it as it is.")
        .Field<&Sprite::layer>("layer")
        .Tooltip("Drawing order: higher layers are drawn on top; within a layer, older entities first. "
                 "Sprites are drawn under particles and shapes.")
        .Scrub(0.1)
        .Field<&Sprite::filter>("filter", {"Smooth", "Pixel"})
        .Tooltip("Smooth blends texels, and stays clean when drawn small; Pixel keeps pixel art crisp.")
        .Field<&Sprite::visible>("visible")
        .Tooltip("Whether it is drawn and picked; a hidden one keeps its place and is still saved.")
        .Field<&Sprite::atlasFrame, &SpriteAtlasFrameRef::atlas>("atlas")
        .Tooltip("Project-relative .atlas.json descriptor.")
        .Field<&Sprite::atlasFrame, &SpriteAtlasFrameRef::frameId>("frameId")
        .Tooltip("Stable frame ID in the atlas. Used for a still sprite or as an animation fallback.")
        .Field<&Sprite::atlasFrame, &SpriteAtlasFrameRef::animation>("animation")
        .Tooltip("Optional animation name in the atlas. It plays in a loop in Play mode.")
        .Field<&Sprite::animationFps>("animationFps")
        .Tooltip("Playback FPS for this sprite. Zero uses the atlas clip's FPS.")
        .Range(0, SpriteAtlasAnimation::kMaxFps)
        .Field<&Sprite::material>("material").Label("render material").References("RenderMaterial2D")
        .Tooltip("Optional shared tint, opacity and glass highlight.");
    types.Add<Text>("Text")
        .Field<&Text::text>("text")
        .Tooltip("What it says; a line break starts a new line.")
        .Field<&Text::font>("font")
        .Asset("ttf")
        .Tooltip("A TrueType font (.ttf), relative to the project folder. Without a readable one, nothing is drawn.")
        .Field<&Text::size>("size")
        .Tooltip("The em size, in world units, before the transform's scale.")
        .Range(0.0, 10000.0)
        .Scrub(0.5)
        .Field<&Text::color>("color")
        .Tooltip("Red, green, blue, and alpha.")
        .Field<&Text::align>("align", {"Left", "Center", "Right"})
        .Tooltip("How the lines line up within the widest.")
        .Field<&Text::pivot>("pivot")
        .Tooltip("Where the position falls on the block of lines, and what it turns around: (0, 0) is its "
                 "top-left, (1, 1) its bottom-right, (0.5, 0.5) its center.")
        .Range(0.0, 1.0)
        .Scrub(0.01)
        .Field<&Text::layer>("layer")
        .Tooltip("Drawing order among sprites: higher layers on top; within a layer, older entities first. "
                 "A negative layer lies under paths.")
        .Scrub(0.1)
        .Field<&Text::visible>("visible")
        .Tooltip("Whether it is drawn and picked; a hidden one keeps its place and is still saved.");
    types.Add<Path>("Path")
        .Field<&Path::points>("points")
        .Tooltip("The line's points, in the entity's space: moved, turned, and scaled with its transform.")
        .Field<&Path::width>("width")
        .Tooltip("Width of the line, in world units; never thinner than a pixel on screen.")
        .Range(0.0, 1000.0)
        .Scrub(0.25)
        .Field<&Path::cornerRadius>("cornerRadius")
        .Label("corner radius")
        .Tooltip("Radius of the arc that rounds each inner corner, in world units; less where the segments "
                 "beside it are too short. 0 keeps sharp corners.")
        .Range(0.0, 1000.0)
        .Scrub(0.5)
        .Field<&Path::color>("color")
        .Tooltip("The line's color after the fill.")
        .Field<&Path::fillColor>("fillColor")
        .Label("fill color")
        .Tooltip("The line's color from its first point up to the fill.")
        .Field<&Path::fill>("fill")
        .Tooltip("How much of the line, from its first point, is drawn in the fill color: 0 none, 1 all.")
        .Range(0.0, 1.0, 0.01)
        .Scrub(0.005)
        .Field<&Path::visible>("visible")
        .Tooltip("Whether it is drawn and picked; a hidden one keeps its place and is still saved.");
    types.Add<Attractor>("Attractor")
        .Field<&Attractor::strength>("strength")
        .Tooltip("How hard it pulls, in world units cubed per second squared; negative pushes away. A "
                 "circular orbit at distance r has speed sqrt(strength / r).")
        .Scrub(10000.0)
        .Field<&Attractor::softening>("softening")
        .Tooltip("Distance below which the pull stops growing, in world units.")
        .Range(0.0, 500.0)
        .Scrub(0.5)
        .Field<&Attractor::size>("size")
        .Tooltip("Radius of the body, in world units, before the transform's scale. It does not change "
                 "the pull; with die on contact, particles that come within it are removed.")
        .Range(0.0, 10000.0)
        .Scrub(0.5)
        .Field<&Attractor::reach>("reach")
        .Tooltip("Particles farther than this, in world units, feel nothing; 0 means no limit.")
        .Range(0.0, 100000.0)
        .Scrub(1.0)
        .Field<&Attractor::killOnContact>("killOnContact")
        .Label("die on contact")
        .Tooltip("Remove a particle that comes within the body. Off, particles pass through it.");
    types.Add<ParticleSystem>("ParticleSystem")
        .Field<&ParticleSystem::capacity>("capacity")
        .Tooltip("Most particles the pool holds; spawners stop emitting while it is full.")
        .Range(0.0, 1000000.0, 1.0)
        .Scrub(10.0)
        .Field<&ParticleSystem::style, &ParticleStyle::color>("color")
        .Tooltip("The color new particles take unless their spawner has its own look; a lower "
                 "alpha makes them fainter.")
        .Field<&ParticleSystem::style, &ParticleStyle::size>("size")
        .Tooltip("The radius new particles take, in world units, unless their spawner has its own "
                 "look; none is drawn smaller than a pixel.")
        .Range(0.0, 1000.0)
        .Scrub(0.05)
        .Field<&ParticleSystem::style, &ParticleStyle::additive>("additive")
        .Tooltip("Adds the light of overlapping particles, so dense places glow; otherwise they "
                 "cover each other.")
        .Field<&ParticleSystem::style, &ParticleStyle::fade>("fade")
        .Tooltip("Fades each particle out over its lifetime; particles that live forever do not fade.")
        .Field<&ParticleSystem::style, &ParticleStyle::shape>("shape", {"Disc", "Square", "Ring", "Streak"})
        .Tooltip("What new particles are drawn as, unless their spawner has its own look: a disc, a "
                 "square, a hollow ring, or a streak stretched behind each along its motion.");
    types.Add<ParticleAttraction>("ParticleAttraction")
        .CanAdd(NeedsParticleSystem)
        .Field<&ParticleAttraction::enabled>("enabled")
        .Tooltip("Whether this system's particles are pulled toward the attractors.")
        .Field<&ParticleAttraction::scale>("scale")
        .Tooltip("How strongly they are pulled: 1 is each attractor's own strength, 0 nothing, and a "
                 "negative scale pushes them away.")
        .Range(-10.0, 10.0)
        .Scrub(0.01);
    types.Add<ParticleInteraction>("ParticleInteraction")
        .CanAdd(NeedsParticleSystem)
        .Field<&ParticleInteraction::enabled>("enabled")
        .Tooltip("Whether this system's particles closer than the radius push each other apart.")
        .Field<&ParticleInteraction::radius>("radius")
        .Tooltip("Contact distance between two particles' centers, in world units.")
        .Range(0.5, 50.0)
        .Scrub(0.05)
        .Field<&ParticleInteraction::stiffness>("stiffness")
        .Tooltip("Push at full overlap, in world units per second squared.")
        .Range(0.0, 20000.0)
        .Scrub(10.0)
        .Field<&ParticleInteraction::damping>("damping")
        .Tooltip("How much of the relative velocity contact removes per second, so piles settle.")
        .Range(0.0, 50.0)
        .Scrub(0.05);
    types.Add<ParticlePhysics2D>("ParticlePhysics2D")
        .CanAdd(NeedsParticleSystem)
        .Field<&ParticlePhysics2D::gravityScale>("gravityScale").Label("gravity scale").Tooltip("Multiplies the shared world's gravity for dynamic particles.").Range(0, 100).Scrub(0.05)
        .Field<&ParticlePhysics2D::collisionRadius>("collisionRadius").Label("collision radius").Tooltip("Circle radius in world units; must exceed the native world-scale mover minimum.").Range(0.01, 100).Scrub(0.05)
        .Field<&ParticlePhysics2D::restitution>("restitution").Tooltip("Bounce from 0 to 1; contacts use the greater particle/surface value.").Range(0, 1).Scrub(0.01)
        .Field<&ParticlePhysics2D::friction>("friction").Tooltip("Contact friction; combines with surface friction through the geometric mean.").Range(0, 10).Scrub(0.01)
        .Field<&ParticlePhysics2D::bounceThreshold>("bounceThreshold").Label("bounce threshold").Tooltip("Below this incoming normal speed, bounce is suppressed so particles settle.").Range(0, 1000).Scrub(1)
        .Field<&ParticlePhysics2D::category>("category").Tooltip("Collision category bits used by dynamic particle queries.").Range(1, 2147483647)
        .Field<&ParticlePhysics2D::mask>("mask").Tooltip("Collision categories that block dynamic particles; zero passes through everything.").Range(0, 2147483647);
    types.Add<ParticleSpawner>("ParticleSpawner")
        .Field<&ParticleSpawner::system>("system")
        .References("ParticleSystem")
        .Tooltip("The particle system this spawner feeds.")
        .Field<&ParticleSpawner::rate>("rate")
        .Tooltip("Particles emitted per second; 0 emits nothing.")
        .Range(0.0, 100000.0)
        .Scrub(1.0)
        .Field<&ParticleSpawner::lifetime>("lifetime")
        .Tooltip("How long an emitted particle lives, in seconds; 0 means forever.")
        .Unit(" s")
        .Range(0.0, 600.0)
        .Scrub(0.05)
        .Field<&ParticleSpawner::speedMin>("speedMin")
        .Label("speed min")
        .Tooltip("Slowest emission speed, in world units per second.")
        .Range(0.0, 10000.0)
        .Scrub(1.0)
        .Field<&ParticleSpawner::speedMax>("speedMax")
        .Label("speed max")
        .Tooltip("Fastest emission speed, in world units per second.")
        .Range(0.0, 10000.0)
        .Scrub(1.0)
        .Field<&ParticleSpawner::shape>("shape", {"Point", "Circle", "Ring", "Rectangle", "Segment"})
        .Tooltip("Where particles start: the spawner's point, inside a disc, on a circle, inside a "
                 "rectangle, or on a segment.")
        .Field<&ParticleSpawner::radius>("radius")
        .Tooltip("Radius of the circle or the ring, in world units.")
        .Range(0.0, 10000.0)
        .Scrub(0.5)
        .Field<&ParticleSpawner::size>("size")
        .Tooltip("Half width and half height of the rectangle, in world units.")
        .Range(0.0, 10000.0)
        .Scrub(0.5)
        .Field<&ParticleSpawner::segmentEnd>("segmentEnd")
        .Label("segment end")
        .Tooltip("Where the segment ends, as an offset from the spawner, in world units.")
        .Scrub(0.5)
        .Field<&ParticleSpawner::jitter>("jitter")
        .Tooltip("Scatters each start around the point the shape chose, in world units: most "
                 "particles land within this distance. At high rates, about the interaction radius "
                 "keeps them from starting on top of each other.")
        .Range(0.0, 10000.0)
        .Scrub(0.1)
        .Field<&ParticleSpawner::directionMode>("directionMode", {"Fixed", "ShapeNormal", "TowardTarget"})
        .Label("direction mode")
        .Tooltip("What the direction is measured from: the spawner's rotation, the shape's outward "
                 "normal where the particle starts, or the target.")
        .Field<&ParticleSpawner::direction>("direction")
        .Tooltip("Center of the emission cone, in degrees, added to the direction mode's angle. Drag "
                 "the dial to turn it; Shift + drag to open or close the cone.")
        .Degrees()
        .Range(-360.0, 360.0)
        .Scrub(1.0)
        .Arc("spread")
        .Field<&ParticleSpawner::spread>("spread")
        .Tooltip("Width of the emission cone, in degrees.")
        .Degrees()
        .Range(0.0, 360.0)
        .Scrub(1.0)
        .Field<&ParticleSpawner::target>("target")
        .References("Transform2D")
        .Tooltip("The entity particles leave toward, in the TowardTarget mode.")
        .Field<&ParticleSpawner::dynamic>("dynamic").Tooltip("New particles use gravity/bounce when the receiving system has ParticlePhysics2D; existing particles keep their birth kind.")
        .Field<&ParticleSpawner::ownLook>("ownLook")
        .Label("own look")
        .Tooltip("Gives the particles this spawner's color, size and shape; off, they take their "
                 "system's, so spawners of different looks can share one system.")
        .Field<&ParticleSpawner::particleColor>("particleColor")
        .Label("particle color")
        .Tooltip("The particles' color, with own look; a lower alpha makes them fainter.")
        .Field<&ParticleSpawner::particleSize>("particleSize")
        .Label("particle size")
        .Tooltip("A particle's radius in world units, with own look.")
        .Range(0.0, 1000.0)
        .Scrub(0.05)
        .Field<&ParticleSpawner::particleShape>("particleShape", {"Disc", "Square", "Ring", "Streak"})
        .Label("particle shape")
        .Tooltip("What the particles are drawn as, with own look: a disc, a square, a hollow ring, or a "
                 "streak stretched behind each along its motion.");

    types.Add<Collider2D>("Collider2D")
        .CanAdd([](const World& world, entt::entity entity) -> std::string {
            if (world.Registry().all_of<CompoundCollider2D>(entity)) return "CompoundCollider2D already supplies geometry. Edit its shapes or remove it first.";
            return world.Registry().all_of<CharacterMotor2D>(entity)
                ? "CharacterMotor2D already owns a capsule. Remove the motor before adding Collider2D." : "";
        })
        .Field<&Collider2D::kind>("kind", {"Box", "Circle", "Polygon"}).Tooltip("Collision geometry: box, circle or convex polygon; separate from the visible Shape.")
        .Field<&Collider2D::halfSize>("halfSize").Tooltip("Full box width (X) and height (Y), before Transform2D scale. Saved half extents stay compatible.").Label("size").Unit("", 2).Range(0.02, 200000).Scrub(1)
        .Field<&Collider2D::radius>("radius").Tooltip("Circle radius in local world units, before uniform scale.").Range(0.01, 100000).Scrub(1)
        .Field<&Collider2D::offset>("offset").Tooltip("Local offset, transformed with the collider.").Scrub(1)
        .Field<&Collider2D::points>("points").Tooltip("3 to 8 convex hull points for Polygon.")
        .Field<&Collider2D::category>("category").Label("belongs to").Tooltip("Membership layers. At least one is required. Both sides must allow a collision.").Editor(FieldEditor::LayerMask).References("CollisionLayers2D").Range(1, 2147483647)
        .Field<&Collider2D::mask>("mask").Label("collides with").Tooltip("Allowed membership layers of other colliders; none ignores all layers. Both sides must allow the pair.").Editor(FieldEditor::LayerMask).References("CollisionLayers2D").Range(0, 2147483647)
        .Field<&Collider2D::enabled>("enabled").Tooltip("Whether this collider participates in queries and simulation.")
        .Field<&Collider2D::sensor>("sensor").Tooltip("Detects overlap without blocking motion. Sensors contribute no mass; dynamic bodies need a solid shape.")
        .Field<&Collider2D::density>("density").Tooltip("Mass per square meter; positive density is required for dynamic geometry.").Unit("kg/m^2").Range(0, 1000000).Scrub(0.1)
        .Field<&Collider2D::friction>("friction").Tooltip("Local fallback when no physics material is available. Pairs use the geometric mean.").Range(0, 1000000).Scrub(0.01)
        .Field<&Collider2D::restitution>("restitution").Tooltip("Local fallback when no physics material is available. Pairs use the greater value.").Range(0, 1).Scrub(0.01)
        .Field<&Collider2D::rotation>("rotation").Tooltip("Local shape angle, applied before the entity's scale and placement.").Degrees().Scrub(1)
        .Field<&Collider2D::material>("material").Label("physics material").References("PhysicsMaterial2D")
        .Tooltip("Optional shared friction and restitution. Density belongs to this shape.");
    types.Add<CompoundCollider2D>("CompoundCollider2D")
        .CanAdd([](const World& world, entt::entity entity) -> std::string {
            if (world.Registry().all_of<CharacterMotor2D>(entity)) return "CharacterMotor2D supplies its own capsule. Remove the motor first.";
            if (world.Registry().all_of<Collider2D>(entity)) return "Convert Collider2D with Make compound, or remove it first.";
            return {};
        })
        .Field<&CompoundCollider2D::enabled>("enabled").Tooltip("Enable all active shapes on this body.")
        .Field<&CompoundCollider2D::shapes>("shapes").Tooltip("Up to 256 shapes sharing one body. Each has its own local pose, material and filter.");
    types.Add<PhysicsSettings2D>("PhysicsSettings2D")
        .Singleton()
        .Field<&PhysicsSettings2D::gravity>("gravity").Tooltip("World gravity in world units/s^2; Y points down. One settings entity per scene.").Scrub(10)
        .Field<&PhysicsSettings2D::unitsPerMeter>("unitsPerMeter").Label("units per meter").Tooltip("World units per physical meter. Change only while editing; default 32.").Range(0.001, 1000000)
        .Field<&PhysicsSettings2D::substeps>("substeps").Tooltip("Solver subdivisions per fixed World step, from 1 to 32.").Range(1, 32);
    types.Add<LightingSettings2D>("LightingSettings2D")
        .Version(2)
        .Singleton()
        .Field<&LightingSettings2D::enabled>("enabled").Tooltip("Turn the lighting pass on or off without discarding its authored settings.")
        .Field<&LightingSettings2D::ambient>("ambient").Tooltip("Light every receiver gets, whatever its layers. White at intensity 1 with exposure 1 looks as the scene does unlit; lower it for darkness.")
        .Field<&LightingSettings2D::ambientIntensity>("ambientIntensity").Label("ambient intensity").Tooltip("Linear multiplier of the ambient color.").Range(0, 100).Scrub(0.01)
        .Field<&LightingSettings2D::exposure>("exposure").Tooltip("Linear multiplier of all light, before tone mapping.").Range(0, 100).Scrub(0.01)
        .Field<&LightingSettings2D::toneMapping>("toneMapping", {"None", "Aces"}).Label("tone mapping").Tooltip("None clamps light above 1; Aces rolls bright light off with a filmic curve.")
        .Field<&LightingSettings2D::maxParticleLights>("maxParticleLights").Label("max particle lights").Tooltip("At most this many particle light splats a frame, over all pools.").Range(0, 65536)
        .Field<&LightingSettings2D::quality>("quality", {"Low", "Medium", "High"}).Tooltip("The most shadow-casting lights a frame draws: 8, 32 or 64; Low also computes shadows at half resolution. Over the cap, the weakest are left out and counted in telemetry.")
        .Field<&LightingSettings2D::ambientOcclusion>("ambientOcclusion").Label("ambient occlusion").Tooltip("Darkens the ambient light near the outer side of occluder edges, where floors meet walls and boxes.")
        .Field<&LightingSettings2D::occlusionRadius>("occlusionRadius").Label("occlusion radius").Tooltip("How far from an occluder edge, in world units, the ambient light is darkened.").Range(0.001, 10000).Scrub(0.5)
        .Field<&LightingSettings2D::occlusionStrength>("occlusionStrength").Label("occlusion strength").Tooltip("The share of the ambient light removed right at an edge, 0 to 1.").Range(0, 1).Scrub(0.01)
        .Field<&LightingSettings2D::fog>("fog").Tooltip("Blends the lit image toward a fog color, more toward the bottom of the world.")
        .Field<&LightingSettings2D::fogColor>("fogColor").Label("fog color").Tooltip("The fog's color.")
        .Field<&LightingSettings2D::fogDensity>("fogDensity").Label("fog density").Tooltip("How much of the fog color shows at the fog's bottom and below, 0 to 1.").Range(0, 1).Scrub(0.01)
        .Field<&LightingSettings2D::fogTop>("fogTop").Label("fog top").Tooltip("World y where the fog starts (Y points down).").Scrub(1)
        .Field<&LightingSettings2D::fogBottom>("fogBottom").Label("fog bottom").Tooltip("World y where the fog reaches its density; below the top.").Scrub(1)
        .Field<&LightingSettings2D::bloom>("bloom").Tooltip("Spreads light brighter than the threshold into a soft glow.")
        .Field<&LightingSettings2D::bloomThreshold>("bloomThreshold").Label("bloom threshold").Tooltip("Linear brightness above which light glows; 1 is the brightest an unlit surface shows.").Range(0, 100).Scrub(0.01)
        .Field<&LightingSettings2D::bloomIntensity>("bloomIntensity").Label("bloom intensity").Tooltip("How strongly the glow is added.").Range(0, 16).Scrub(0.01)
        .Field<&LightingSettings2D::normalMaps>("normalMaps").Label("normal maps").Tooltip("Shades sprites with a NormalMap2D by their relief.")
        .Field<&LightingSettings2D::normalHeight>("normalHeight").Label("normal height").Tooltip("How high lights stand above the plane for normal maps, in world units: lower is more raking light.").Range(0.001, 100000).Scrub(1);
    types.Add<NormalMap2D>("NormalMap2D")
        .Field<&NormalMap2D::image>("image").Asset("png").Tooltip("The normal map PNG, the sprite's size, relative to the project folder; green points to the image's top.")
        .Field<&NormalMap2D::strength>("strength").Tooltip("0 ignores the map, 1 applies it fully.").Range(0, 1).Scrub(0.01);
    types.Add<Emission2D>("Emission2D")
        .Field<&Emission2D::color>("color").Tooltip("The glow's tint: the sprite's image, or the shape, times this color shows unlit, even in darkness.")
        .Field<&Emission2D::intensity>("intensity").Tooltip("Linear multiplier from 0 to 16; game code fades it to show a state change.").Range(0, 16).Scrub(0.01);
    types.Add<ParticleLight2D>("ParticleLight2D")
        .CanAdd(NeedsParticleSystem)
        .Field<&ParticleLight2D::emissive>("emissive").Tooltip("Draws the particles unlit, at their own color, so they glow in darkness.")
        .Field<&ParticleLight2D::illuminates>("illuminates").Tooltip("Each live particle lights its surroundings with an unshadowed light of its color.")
        .Field<&ParticleLight2D::lightRadius>("lightRadius").Label("light radius").Tooltip("Reach of each particle's light, in world units.").Range(0, 10000).Scrub(0.5)
        .Field<&ParticleLight2D::lightIntensity>("lightIntensity").Label("light intensity").Tooltip("Linear multiplier of each particle's light.").Range(0, 100).Scrub(0.01)
        .Field<&ParticleLight2D::lightCap>("lightCap").Label("light cap").Tooltip("At most this many of the pool's particles cast light, the first in the pool's order.").Range(0, 65536);
    types.Add<Light2D>("Light2D")
        .Field<&Light2D::type>("type", {"Point", "Spot", "Directional"}).Tooltip("Point shines all around to its range; spot within a cone along the entity's rotation; directional over the whole view.")
        .Field<&Light2D::color>("color").Tooltip("The light's color.")
        .Field<&Light2D::intensity>("intensity").Tooltip("Linear multiplier: 1 shows a surface at its own brightness where the light is strongest.").Range(0, 1000).Scrub(0.01)
        .Field<&Light2D::range>("range").Tooltip("World units; the light falls to exactly 0 there (point and spot).").Range(0, 1000000).Scrub(1)
        .Field<&Light2D::falloff>("falloff").Tooltip("How fast it fades toward its range: 0 is flat to the edge, 2 smooth, higher tighter.").Range(0, 16).Scrub(0.05)
        .Field<&Light2D::coneAngle>("coneAngle").Label("cone angle").Tooltip("The spot's full cone, in degrees.").Degrees().Range(0, 360).Scrub(1)
        .Field<&Light2D::coneSoftness>("coneSoftness").Label("cone softness").Tooltip("The part of the cone, from its edge inward, over which the spot fades in: 0 hard, 1 from the center.").Range(0, 1).Scrub(0.01)
        .Field<&Light2D::lightLayers>("lightLayers").Label("light layers").Tooltip("The receivers' light layers this light reaches.").Editor(FieldEditor::LayerMask).References("LightLayers2D").Range(0, 255)
        .Field<&Light2D::enabled>("enabled").Tooltip("Whether the light shines.")
        .Field<&Light2D::castsShadows>("castsShadows").Label("casts shadows").Tooltip("Whether occluders of its shadow layers cast shadows from it.")
        .Field<&Light2D::shadowLayers>("shadowLayers").Label("shadow layers").Tooltip("The occluder layers that shadow it.").Editor(FieldEditor::LayerMask).References("LightLayers2D").Range(0, 255)
        .Field<&Light2D::sourceRadius>("sourceRadius").Label("source radius").Tooltip("The light's size in world units, which sets how soft its shadows are (point and spot); 0 is hard.").Range(0, 10000).Scrub(0.5)
        .Field<&Light2D::sourceAngle>("sourceAngle").Label("source angle").Tooltip("The directional light's angular radius, in degrees, which sets how soft its shadows are; 0 is hard.").Degrees().Range(0, 45).Scrub(0.05);
    types.Add<Occluder2D>("Occluder2D")
        .Field<&Occluder2D::source>("source", {"Collider", "Polygon", "SpriteAlpha"}).Tooltip("Collider casts from the entity's collider or compound shapes, or a character's capsule, so shadows match physics; Polygon from the points below; SpriteAlpha from the outline of the entity's sprite.")
        .Field<&Occluder2D::polygon>("polygon").Tooltip("A convex polygon in the entity's local units, for the Polygon source.")
        .Field<&Occluder2D::alphaThreshold>("alphaThreshold").Label("alpha threshold").Tooltip("For SpriteAlpha: the alpha, 0 to 1, from which the image counts as solid.").Range(0, 1).Scrub(0.01)
        .Field<&Occluder2D::layers>("layers").Tooltip("The light layers it belongs to as an occluder; a light's shadow layers decide whether it blocks that light.").Editor(FieldEditor::LayerMask).References("LightLayers2D").Range(0, 255)
        .Field<&Occluder2D::selfShadow>("selfShadow").Label("self shadow").Tooltip("Off, its own sprite is lit as if it were not there; on, it shadows its own interior and only a rim on the light's side is lit.")
        .Field<&Occluder2D::enabled>("enabled").Tooltip("Whether it casts shadows.");
    types.Add<LightReceiver2D>("LightReceiver2D")
        .Field<&LightReceiver2D::lightLayers>("lightLayers").Label("light layers").Tooltip("The light layers this sprite, text or shape belongs to; a light reaches it when they share one. Ambient reaches it anyway.").Editor(FieldEditor::LayerMask).References("LightLayers2D").Range(0, 255)
        .Field<&LightReceiver2D::unlit>("unlit").Tooltip("Shown at its own color, ignoring light, exposure and tone mapping.");
    types.Add<LightLayer2D>("LightLayer2D").ValueType()
        .Field<&LightLayer2D::slot>("slot").Range(1, 8).Tooltip("Stable 1-based bit position; never an index into the name list.")
        .Field<&LightLayer2D::name>("name").Tooltip("Display name only; empty means unnamed. Renaming changes no light, occluder or receiver mask.");
    types.Add<LightLayers2D>("LightLayers2D").Singleton()
        .Field<&LightLayers2D::layers>("layers").Label("light layer names")
        .Editor(FieldEditor::LayerNames).Tooltip("Scene-wide names for 8 fixed light layer slots, used by lights, occluders and receivers.");
    types.Add<CollisionLayer2D>("CollisionLayer2D").ValueType()
        .Field<&CollisionLayer2D::slot>("slot").Range(1, 31).Tooltip("Stable 1-based bit position; never an index into the name list.")
        .Field<&CollisionLayer2D::name>("name").Tooltip("Display name only; empty means unnamed. Renaming does not change collision filters.");
    types.Add<CollisionLayers2D>("CollisionLayers2D").Singleton()
        .Field<&CollisionLayers2D::layers>("layers").Label("collision layer names")
        .Editor(FieldEditor::LayerNames).Tooltip("Scene-wide names for 31 fixed slots. Empty names keep their collision bits. This component does not change world gravity.");
    types.Add<RigidBody2D>("RigidBody2D")
        .CanAdd([](const World& world, entt::entity entity) -> std::string {
            return world.Registry().all_of<CharacterMotor2D>(entity)
                ? "CharacterMotor2D owns movement. Remove the motor before adding RigidBody2D; use a dynamic box for a tumbling object." : "";
        })
        .Field<&RigidBody2D::type>("type", {"Static", "Kinematic", "Dynamic"}).Tooltip("Static stays fixed; kinematic follows velocity; dynamic responds to gravity and contacts.")
        .Field<&RigidBody2D::initialVelocity>("initialVelocity").Label("initial velocity").Tooltip("Authored starting velocity in world units/s. Live velocity is runtime state.").Scrub(1)
        .Field<&RigidBody2D::initialAngularVelocity>("initialAngularVelocity").Label("initial angular velocity").Tooltip("Authored starting rotation speed, displayed in degrees/s.").Degrees().Scrub(1)
        .Field<&RigidBody2D::gravityScale>("gravityScale").Label("gravity scale").Tooltip("Multiplier of world gravity; zero ignores gravity.").Range(-100, 100).Scrub(0.01)
        .Field<&RigidBody2D::linearDamping>("linearDamping").Label("linear damping").Tooltip("Nonnegative velocity damping in inverse seconds.").Range(0, 10000).Scrub(0.01)
        .Field<&RigidBody2D::angularDamping>("angularDamping").Label("angular damping").Tooltip("Nonnegative angular velocity damping in inverse seconds.").Range(0, 10000).Scrub(0.01)
        .Field<&RigidBody2D::massOverride>("massOverride").Label("mass override").Tooltip("Kilograms. Zero computes mass from shape density; positive scales the computed distribution.").Unit("kg").Range(0, 1000000).Scrub(0.1)
        .Field<&RigidBody2D::fixedRotation>("fixedRotation").Label("lock rotation").Tooltip("Prevents solver-driven angular movement.")
        .Field<&RigidBody2D::continuous>("continuous").Label("fast body").Tooltip("Enables additional backend continuous collision handling; supported speeds still need qualification.");
    types.Add<CharacterMotor2D>("CharacterMotor2D")
        .Version(3)
        .Upgrade<&UpgradeCharacterMotor>()
        .CanAdd([](const World& world, entt::entity entity) -> std::string {
            if (world.Registry().all_of<RigidBody2D>(entity))
                return "RigidBody2D owns movement. Remove it before adding CharacterMotor2D.";
            if (world.Registry().all_of<Collider2D>(entity))
                return "CharacterMotor2D supplies its own capsule. Remove Collider2D first.";
            if (world.Registry().all_of<CompoundCollider2D>(entity))
                return "CharacterMotor2D supplies its own capsule. Remove CompoundCollider2D first.";
            return {};
        })
        .Field<&CharacterMotor2D::radius>("radius").Tooltip("Motor capsule radius in world units; must exceed 0.01 times the world's units per meter (0.32 at the default scale).").Range(0.01, 10000).Scrub(0.5)
        .Field<&CharacterMotor2D::halfSegment>("halfSegment").Tooltip("Half the upright capsule segment length in world units.").Label("half segment").Range(0, 10000).Scrub(0.5)
        .Field<&CharacterMotor2D::maxSpeed>("maxSpeed").Tooltip("Maximum commanded horizontal speed in world units/s.").Label("max speed").Range(0, 100000).Scrub(1)
        .Field<&CharacterMotor2D::acceleration>("acceleration").Tooltip("Horizontal acceleration in world units/s^2.").Range(0, 100000).Scrub(10)
        .Field<&CharacterMotor2D::braking>("braking").Tooltip("Horizontal braking acceleration in world units/s^2.").Range(0, 100000).Scrub(10)
        .Field<&CharacterMotor2D::gravityScale>("gravityScale").Label("gravity scale").Tooltip("Multiplier of world gravity (PhysicsSettings2D; 1100 down without one); zero ignores gravity.").Range(0, 100).Scrub(0.01)
        .Field<&CharacterMotor2D::terminalSpeed>("terminalSpeed").Tooltip("Maximum downward speed in world units/s.").Label("terminal speed").Range(0, 100000).Scrub(10)
        .Field<&CharacterMotor2D::jumpSpeed>("jumpSpeed").Tooltip("Upward takeoff speed in world units/s.").Label("jump speed").Range(0, 100000).Scrub(1)
        .Field<&CharacterMotor2D::maxSlopeDegrees>("maxSlopeDegrees").Tooltip("Maximum angle of walkable ground in degrees.").Label("max slope").Range(0, 89).Scrub(1)
        .Field<&CharacterMotor2D::coyoteSeconds>("coyoteSeconds").Tooltip("Grace interval for jumping after leaving support.").Label("ledge grace").Unit("s").Range(0, 1).Scrub(0.01)
        .Field<&CharacterMotor2D::jumpBufferSeconds>("jumpBufferSeconds").Tooltip("Time an early jump command remains pending.").Label("jump buffer").Unit("s").Range(0, 1).Scrub(0.01)
        .Field<&CharacterMotor2D::effectiveMass>("effectiveMass").Label("effective push mass").Tooltip("Coupling mass in kg; no second simulated character body.").Unit("kg").Range(0, 1000000).Scrub(0.1)
        .Field<&CharacterMotor2D::maxPushForce>("maxPushForce").Label("push force limit").Tooltip("Total horizontal push budget per tick: this force times dt, in kg*worldUnits/s^2.").Range(0, 100000000).Scrub(10)
        .Field<&CharacterMotor2D::maxPushSpeed>("maxPushSpeed").Label("push speed limit").Tooltip("Maximum targeted contact-point speed from a motor impulse, in world units/s.").Range(0, 100000).Scrub(1)
        .Field<&CharacterMotor2D::maxSupportForce>("maxSupportForce").Label("support load limit").Tooltip("Caps effective downward weight on dynamic support, in kg*worldUnits/s^2.").Range(0, 100000000).Scrub(10)
        .Field<&CharacterMotor2D::maxInheritedSpeed>("maxInheritedSpeed").Label("inherited speed limit").Tooltip("Caps support-point velocity added once at jump takeoff, in world units/s.").Range(0, 100000).Scrub(1)
        .Field<&CharacterMotor2D::maxCarryStep>("maxCarryStep").Label("carry step limit").Tooltip("Maximum qualified support-point displacement per fixed tick, in world units.").Range(0, 100000).Scrub(0.1)
        .Field<&CharacterMotor2D::maxRecoveryDistance>("maxRecoveryDistance").Label("recovery limit").Tooltip("Maximum extra overlap correction before reporting unsafe placement, in world units.").Range(0, 100000).Scrub(0.1)
        .Field<&CharacterMotor2D::impactVelocityHalfLife>("impactVelocityHalfLife").Label("impact velocity half-life").Tooltip("Seconds for received impact velocity to halve. Zero applies the impulse during one tick.").Unit("s").Range(0, 10).Scrub(0.01)
        .Field<&CharacterMotor2D::category>("category").Label("belongs to").Tooltip("The character's membership layers. Bodies and particle pools whose collision layers exclude these pass through it; at least one is required.").Editor(FieldEditor::LayerMask).References("CollisionLayers2D").Range(1, 2147483647)
        .Field<&CharacterMotor2D::mask>("mask").Label("collides with").Tooltip("Membership layers of the colliders this character collides with and of the bodies it stops; both sides must allow the pair.").Editor(FieldEditor::LayerMask).References("CollisionLayers2D").Range(0, 2147483647);
    types.Add<KeyboardControl>("KeyboardControl")
        .Field<&KeyboardControl::enabled>("enabled").Tooltip("Receive generic keyboard callbacks and enabled-aware state queries. Game code decides their meaning.");
    types.Add<MouseControl>("MouseControl")
        .Field<&MouseControl::enabled>("enabled").Tooltip("Receive generic mouse callbacks and enabled-aware viewport-pixel state queries. No movement or physics mapping.");
    types.Add<KeyboardControl2D>("KeyboardControl2D")
        .Field<&KeyboardControl2D::enabled>("enabled").Tooltip("Legacy WASD/arrows/Space character adapter retained for existing scenes. New game code should use KeyboardControl and supply its own commands.");
    types.Add<TriggerDefinition>("InputTrigger").ValueType()
        .Field<&TriggerDefinition::enabled>("enabled").Label("Enabled").Tooltip("Evaluate this trigger when an event arrives.")
        .Field<&TriggerDefinition::type>("type", {"Key", "Mouse button", "Mouse move", "Scroll", "Text", "Focus", "Framebuffer resize", "Joystick connection"})
        .Label("Event").Tooltip("Which input event can activate this trigger.")
        .Field<&TriggerDefinition::code>("code").Label("Code").Range(-1, 0x10FFFF, 1)
        .Tooltip("-1 matches any code. Use GLFW key codes (F1 is 290), mouse buttons (0 left, 1 right, 2 middle), Unicode code points for text, or a zero-based joystick slot.")
        .Field<&TriggerDefinition::edge>("edge", {"Any", "Release", "Press", "Repeat"}).Label("Edge")
        .Tooltip("Focus and joystick connection use Press for gain/connect and Release for loss/disconnect. Repeat applies to keys.")
        .Field<&TriggerDefinition::requiredModifiers>("requiredModifiers").Label("Required modifiers").Range(0, 63, 1)
        .Tooltip("Add the required bits: Shift 1, Ctrl 2, Alt 4, Super 8, Caps Lock 16, Num Lock 32. Zero accepts any modifiers. Applies to keyboard and pointer events.")
        .TextField("action", [](const void* value) { return static_cast<const TriggerDefinition*>(value)->action.Encode(); },
            [](void* value, std::string_view text) { static_cast<TriggerDefinition*>(value)->action = TriggerActionRef(text); })
        .Label("Action")
        .Tooltip("Case-sensitive action name registered by game code on this World.");
    types.Add<InputTriggers>("InputTriggers")
        .Field<&InputTriggers::bindings>("bindings").Label("Triggers")
        .Tooltip("Evaluate these bindings in order for each input event during play.");
    types.Add<PhysicsMaterial2D>("PhysicsMaterial2D")
        .Field<&PhysicsMaterial2D::friction>("friction").Range(0, 1000000).Scrub(0.01)
        .Tooltip("Nonnegative contact friction. Pairs use the geometric mean.")
        .Field<&PhysicsMaterial2D::restitution>("restitution").Range(0, 1).Scrub(0.01)
        .Tooltip("Bounce from zero to one. Pairs use the greater value.");
    types.Add<RenderMaterial2D>("RenderMaterial2D")
        .Field<&RenderMaterial2D::tint>("tint").Label("tint and opacity")
        .Tooltip("Multiplies the sprite's red, green, blue and alpha. White at full alpha is neutral.")
        .Field<&RenderMaterial2D::glassHighlight>("glassHighlight").Label("glass highlight").Range(0, 1).Scrub(0.01)
        .Tooltip("Strength of the stylized reflection across the sprite. Zero disables it.");

    types.Add<StaticModelInstance3D>("StaticModel3D")
        .Field<&StaticModelInstance3D::model>("model").Asset("glb")
        .Tooltip("The static model, relative to the project folder.")
        .Field<&StaticModelInstance3D::visible>("visible")
        .Tooltip("Whether this placement is drawn.")
        .Field<&StaticModelInstance3D::x>("x").Label("Position X").Scrub(0.1)
        .Tooltip("Position along the world X axis.")
        .Field<&StaticModelInstance3D::y>("y").Label("Position Y").Scrub(0.1)
        .Tooltip("Height along the world Y axis.")
        .Field<&StaticModelInstance3D::z>("z").Label("Position Z").Scrub(0.1)
        .Tooltip("Position along the world Z axis.")
        .Field<&StaticModelInstance3D::rotationX>("rotationX").Label("Rotation X").Degrees().Scrub(1.0)
        .Tooltip("First rotation, around X.")
        .Field<&StaticModelInstance3D::rotationY>("rotationY").Label("Rotation Y").Degrees().Scrub(1.0)
        .Tooltip("Second rotation, around Y.")
        .Field<&StaticModelInstance3D::rotationZ>("rotationZ").Label("Rotation Z").Degrees().Scrub(1.0)
        .Tooltip("Third rotation, around Z.")
        .Field<&StaticModelInstance3D::scaleX>("scaleX").Label("Scale X").Scrub(0.01)
        .Tooltip("Scale along the model X axis.")
        .Field<&StaticModelInstance3D::scaleY>("scaleY").Label("Scale Y").Scrub(0.01)
        .Tooltip("Scale along the model Y axis.")
        .Field<&StaticModelInstance3D::scaleZ>("scaleZ").Label("Scale Z").Scrub(0.01)
        .Tooltip("Scale along the model Z axis.")
        .Field<&StaticModelInstance3D::buttonRound>("buttonRound").Label("Round button").Asset("glb")
        .Tooltip("Reusable button model for round sockets.")
        .Field<&StaticModelInstance3D::buttonSquare>("buttonSquare").Label("Square button").Asset("glb")
        .Tooltip("Reusable button model for square sockets.")
        .Field<&StaticModelInstance3D::buttonRect>("buttonRect").Label("Rectangular button").Asset("glb")
        .Tooltip("Reusable button model for rectangular sockets.")
        .Field<&StaticModelInstance3D::slotOverrides>("slotOverrides").ReadOnly()
        .Tooltip("Saved socket settings. Edit these through the assembly controls.");
    RuntimeComponentRegistration::Admit(types, firstRuntimeType);
}

} // namespace pixie
