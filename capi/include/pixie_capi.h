/**
 * The C API of PixieEngine: one shared engine whose interface is C only, so any
 * language that calls C (the C# editor through P/Invoke, tools, tests) can run the game, draw it
 * into a texture, feed it input, and read and write its components. A development host selects a
 * game module before creating a session; without one, projects use only their scenes.
 *
 * Use a session on its host thread. Keep the session's OpenGL 4.5 core context current for
 * creation, rendering, image access and teardown. Identity queries need no session or context.
 * Functions returning PixieResult report errors through the result and pixie_last_error.
 * Read the error on the calling thread. A later failure can replace it.
 * Strings use UTF-8 and caller-owned NUL-terminated buffers. Check each measured query for
 * its length convention and each scalar query for its error sentinel.
 * Entity handles are scoped to the current World. Re-resolve saved entity Scene IDs after
 * storage replacement, even when an old numeric handle still appears live.
 */
#ifndef PIXIE_CAPI_H
#define PIXIE_CAPI_H

#include <stdint.h>

#if defined(_WIN32)
#if defined(PIXIE_CAPI_BUILD)
#define PIXIE_API __declspec(dllexport)
#else
#define PIXIE_API __declspec(dllimport)
#endif
#else
#define PIXIE_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/// C ABI revision. Compare it independently of the native SDK tuple and optional module contracts.
#define PIXIE_CAPI_VERSION 29

/// Schema for the typed SDK compatibility tuple. Candidate authoring has a separate opt-in.
#define PIXIE_SDK_IDENTITY_SCHEMA 1
#define PIXIE_MODULE_IDENTITY_CONTRACT 1
#define PIXIE_SDK_IDENTITY_MAX_LENGTH 65535
#define PIXIE_CAPABILITY_MODULE_LOADING UINT64_C(1)
#define PIXIE_CAPABILITY_NATIVE_AUTOMATION UINT64_C(2)
#define PIXIE_CAPABILITY_CANDIDATE_AUTHORING UINT64_C(4)

/// Opaque session owned by the caller from successful create/open through pixie_session_destroy.
typedef struct PixieSession PixieSession;

/* Version20: ordered device events. Action0=release,1=press,2=repeat (keys only).
 * Modifiers use GLFW bits. Cursor/scroll x,y are viewport pixels/scroll offsets.
 * kind4 cancels captured input, discarding pending presses and releasing held controls. */
typedef struct PixieInputEvent {
    int32_t kind; /*0key,1button,2cursor,3scroll,4cancel*/
    int32_t code;
    int32_t action;
    int32_t scan_code;
    uint32_t modifiers;
    double x;
    double y;
} PixieInputEvent;


/* Session-only debug bits: collider outlines, origins, centers of mass, velocities,
 * sensors, awake/asleep markers, and current contact normals. No scene mutation. */
#define PIXIE_PHYSICS_DEBUG_ALL 127u
#define PIXIE_PHYSICS_DEBUG_COLLIDERS 1u
#define PIXIE_PHYSICS_DEBUG_ORIGINS 2u
#define PIXIE_PHYSICS_DEBUG_CENTERS 4u
#define PIXIE_PHYSICS_DEBUG_VELOCITIES 8u
#define PIXIE_PHYSICS_DEBUG_SENSORS 16u
#define PIXIE_PHYSICS_DEBUG_AWAKE 32u
#define PIXIE_PHYSICS_DEBUG_CONTACTS 64u
/* Lighting debug in lit scenes (version 19): light bounds and occluder edges drawn over the frame;
   the light buffer alone or the lights shading each pixel in place of it (overdraw wins over both). */
#define PIXIE_LIGHTING_DEBUG_ALL 15u
#define PIXIE_LIGHTING_DEBUG_LIGHTS 1u
#define PIXIE_LIGHTING_DEBUG_OCCLUDERS 2u
#define PIXIE_LIGHTING_DEBUG_LIGHT_BUFFER 4u
#define PIXIE_LIGHTING_DEBUG_OVERDRAW 8u

typedef enum PixieResult {
    PIXIE_OK = 0,
    PIXIE_ERROR_ARGUMENT = 1,  /* a null pointer, an index out of range, a bad size */
    PIXIE_ERROR_NOT_FOUND = 2, /* the entity is gone, or lacks the component */
    PIXIE_ERROR_GL = 3,        /* OpenGL could not be loaded, or a GL object could not be made */
    PIXIE_ERROR_BUFFER = 4,    /* the string did not fit; it was truncated */
    PIXIE_ERROR_INTERNAL = 5,  /* an unexpected failure inside the engine */
    PIXIE_ERROR_IO = 6         /* a project or scene could not be read or written */
} PixieResult;

#ifdef PIXIE_DEV_CHANNEL
/* Owner-thread JSON-RPC World dispatch; no listener or capture host is created.
 * request is at most 64 KiB. The response buffer must have at least 4 MiB capacity;
 * smaller buffers are rejected BEFORE execution, so a write is never repeated to measure it.
 * Method failures are JSON-RPC errors carrying PixieResult and pixie_last_error text.
 * The function result describes ABI/framing failures; valid notifications yield empty text. */
PIXIE_API PixieResult pixie_dev_dispatch(PixieSession* session, const char* request, char* buffer, int32_t capacity);
#endif

#ifdef PIXIE_DEVELOPMENT
/** Select the development module for subsequent sessions, or pass null for scene-only projects.
 * Serialize selection changes and session creation. Loading the OS image may run initializers.
 * The C ABI and SDK tuple are checked before any Project factory runs. On failure the prior
 * selection remains active. Existing sessions retain their own module lease through teardown. */
PIXIE_API PixieResult pixie_module_load(const char* path);
/// Opens a project using a module scoped to this session. Leaves the process default unchanged.
PIXIE_API PixieResult pixie_session_open_project_module(int32_t width, int32_t height, const char* folder,
    const char* path, PixieSession** session);
#endif

/* What a session does with time, for pixie_session_mode. */
typedef enum PixieMode {
    PIXIE_MODE_PLAY = 0, /* the World steps */
    PIXIE_MODE_EDIT = 1  /* the World stays as built while its scene is edited */
} PixieMode;

/* What a field holds, and which members of PixieValue carry it. */
typedef enum PixieFieldKind {
    PIXIE_FIELD_BOOL = 0,   /* x: 0 or 1 */
    PIXIE_FIELD_INT = 1,    /* x */
    PIXIE_FIELD_FLOAT = 2,  /* x */
    PIXIE_FIELD_DOUBLE = 3, /* x */
    PIXIE_FIELD_ENUM = 4,   /* x: the value; pixie_field_enum_name names 0, 1, ... */
    PIXIE_FIELD_POINT = 5,  /* x, y */
    PIXIE_FIELD_VECTOR = 6, /* x, y */
    PIXIE_FIELD_RECT = 7,   /* x, y, z: width, w: height */
    PIXIE_FIELD_COLOR = 8,  /* x, y, z, w: red, green, blue, alpha, 0 to 255 */
    PIXIE_FIELD_ENTITY = 9, /* x: an entity handle; 4294967295 is none */
    PIXIE_FIELD_TEXT = 10,  /* none: UTF-8 text, through pixie_field_get_text and pixie_field_set_text */
    PIXIE_FIELD_POINT_LIST = 11, /* none: points, through pixie_field_get_points and pixie_field_set_points */
    PIXIE_FIELD_RECORD_LIST = 12 /* none: bounded native records, through pixie_record_* */
} PixieFieldKind;

/* The editor a tool should use for a field; AUTO lets it choose from the kind. */
typedef enum PixieEditorKind {
    PIXIE_EDITOR_AUTO = 0,
    PIXIE_EDITOR_NUMBER = 1,
    PIXIE_EDITOR_SLIDER = 2,
    PIXIE_EDITOR_TOGGLE = 3,
    PIXIE_EDITOR_CHOICE = 4,
    PIXIE_EDITOR_COLOR = 5,
    PIXIE_EDITOR_ARC = 6, /* an angle and the width around it; PIXIE_TEXT_ARC_SPREAD names the width */
    PIXIE_EDITOR_LAYER_MASK = 7, /* checkboxes, one per slot of the names type PIXIE_TEXT_REFERENCES gives
                                  * (31 for CollisionLayers2D, 8 for LightLayers2D); numeric Int storage */
    PIXIE_EDITOR_LAYER_NAMES = 8 /* RecordList of CollisionLayer2D or LightLayer2D values, edited by stable slot */
} PixieEditorKind;

/* PixieFieldInfo.flags */
#define PIXIE_FIELD_READ_ONLY 1u
#define PIXIE_FIELD_HAS_RANGE 2u
#define PIXIE_FIELD_HAS_UNIT 4u
#define PIXIE_FIELD_DERIVED 8u
#define PIXIE_FIELD_RUNTIME 16u

/* How a tool shows and edits a field. Range, step, and scrub are in the displayed unit: shown =
 * held * unitFactor + unitOffset. */
typedef struct PixieFieldInfo {
    int32_t kind;      /* PixieFieldKind */
    int32_t editor;    /* PixieEditorKind */
    uint32_t flags;    /* PIXIE_FIELD_* */
    int32_t order;     /* fields are shown by order */
    int32_t scrubAxis; /* 0: horizontal, 1: vertical */
    int32_t enumCount; /* names of an enum's values; pixie_field_enum_name */
    double rangeMin;
    double rangeMax;
    double rangeStep;  /* 0: no step */
    double scrub;      /* change per pixel dragged; 0: no scrubbing */
    double unitFactor;
    double unitOffset;
} PixieFieldInfo;

/* The texts of a field, for pixie_field_text. */
typedef enum PixieFieldText {
    PIXIE_TEXT_LABEL = 0,       /* the name shown; the field's name when none was set */
    PIXIE_TEXT_TOOLTIP = 1,
    PIXIE_TEXT_HELP = 2,
    PIXIE_TEXT_UNIT_SUFFIX = 3,
    PIXIE_TEXT_ARC_SPREAD = 4,  /* for an ARC field, the name of the field with the arc's width */
    PIXIE_TEXT_REFERENCES = 5,  /* for an ENTITY field, the component type a valid entity has */
    PIXIE_TEXT_ASSET = 6        /* for a TEXT field naming a file, its kind as an extension ("png");
                                 * the path is relative to the project folder */
} PixieFieldText;

typedef struct PixieValue {
    double x;
    double y;
    double z;
    double w;
} PixieValue;

typedef struct PixieStats {
    uint64_t steps;              /* steps the World has run */
    double elapsed;              /* simulated seconds */
    double lastStepMilliseconds; /* wall time of the last step */
    int32_t entities;
    int32_t paused;
    double timeScale;            /* simulated seconds per wall second */
} PixieStats;

/* Effective backend mass properties. Static/kinematic mass, center and inertia are zero.
 * area sums solid shapes (including zero density), excludes sensors, and counts overlaps twice. */
typedef struct PixieBodyMass2D {
    double mass;         /* kg */
    double area;         /* m^2, using the world's unitsPerMeter */
    double localCenterX; /* world units, relative to the body origin */
    double localCenterY;
    double inertia;      /* kg * world units^2, about the center of mass */
} PixieBodyMass2D;

/* Read-only; synchronizes authored physics in Edit without advancing time or marking unsaved.
 * In Play, reads the latest synchronized state. No output on failure: NOT_FOUND for missing,
 * disabled or invalid rigid bodies (see movement_status for configuration errors). */
PIXIE_API PixieResult pixie_body_mass_2d(PixieSession* session, uint32_t entity, PixieBodyMass2D* mass);

typedef struct PixieColliderHandles2D {
    double centerX, centerY, resizeX, resizeY, rotateX, rotateY, heightX, heightY; /* world units */
    uint32_t canRotate;
    uint32_t canHeight; /* upright CharacterMotor2D: resize is radius, height is the top cap */
} PixieColliderHandles2D;
/* shape=-1: root Collider2D or CharacterMotor2D; 0..255: compound item. Edit-only geometry tools, independent
 * of drawable size. Missing/unsupported geometry returns NOT_FOUND, output unchanged. */
PIXIE_API PixieResult pixie_collider_handles_2d(PixieSession* session, uint32_t entity, int32_t shape,
                                               PixieColliderHandles2D* handles);
/* Absolute world-space pointer. kind=0 resizes about the shape origin, kind=1 rotates,
 * kind=2 changes capsule height with fixed radius. Character radius resize keeps halfSegment.
 * snapRotation=1 snaps rotation to 15 degrees. A rejected drag writes nothing.
 * Polygons resize uniformly. Characters cannot rotate. No simulation step occurs. */
PIXIE_API PixieResult pixie_collider_drag_2d(PixieSession* session, uint32_t entity, int32_t shape,
                                            int32_t kind, double x, double y, int32_t snapRotation);

/* pixie_type_flags */
#define PIXIE_TYPE_SCENARIO 1u /* values the scene is built from; offer to rebuild after editing */
#define PIXIE_TYPE_SINGLETON 2u /* authoring allows at most one instance in the World */
#define PIXIE_TYPE_VALUE 4u /* reflected record metadata; omit from Add component menus */

/* PIXIE_CAPI_VERSION of the library. */
PIXIE_API int32_t pixie_api_version(void);
/* Immutable UTF-8 SDK/actual C++ tuple JSON; no session or GL context required.
 * Returns full byte length excluding NUL, at most PIXIE_SDK_IDENTITY_MAX_LENGTH.
 * Capacity0 measures without writing (buffer may be null). Positive capacity requires
 * a buffer and NUL-terminates even truncated output. Invalid arguments/oversize return
 * -1 and set pixie_last_error. Native facilities do not grant module/type admission. */
PIXIE_API int32_t pixie_sdk_identity(char* buffer, int32_t capacity);
/// Reports the PIXIE_CAPABILITY_* bits compiled into this DLL without a session or GL context.
PIXIE_API uint64_t pixie_capabilities(void);
/// Copies a presentation catalog with persistent IDs. Capacity 0 measures UTF-8 bytes excluding NUL.
PIXIE_API PixieResult pixie_presentation_snapshot(PixieSession* session, char* buffer, int32_t capacity, int32_t* length);
/** Select viewport camera intent for this session.
 * Kind 0 is free and 3 follows gameplay (both IDs zero for either).
 * Kind 1 uses Scene/World defaults (entity zero) and 2 selects an explicit entity
 * (nonzero entity Scene ID). The scene argument is an optional scope ID for kinds 1 and 2.
 * The choice is session-only. */
PIXIE_API PixieResult pixie_viewport_camera_set(PixieSession* session, int32_t kind, uint64_t entity, uint64_t scene);
/// Copies the camera selection intent, which can refer to an unavailable camera or scope.
PIXIE_API PixieResult pixie_viewport_camera_get(PixieSession* session, int32_t* kind, uint64_t* entity, uint64_t* scene);
/** Copies the resolved center in world units and zoom in pixels per world unit.
 * Source is 0 free, 1 entity, 2 Scene default or 3 World default.
 * Capacity 0 measures diagnostic bytes excluding NUL. */
PIXIE_API PixieResult pixie_viewport_camera_resolve(PixieSession* session, double* x, double* y, double* zoom,
    int32_t* source, char* diagnostic, int32_t capacity, int32_t* length);
/// Reads the session's free camera independently of the resolved camera source.
PIXIE_API PixieResult pixie_viewport_free_camera_get(PixieSession* session, double* x, double* y, double* zoom);
/// Sets the free camera using finite world coordinates and zoom in [0.0001, 10000].
PIXIE_API PixieResult pixie_viewport_free_camera_set(PixieSession* session, double x, double y, double zoom);
/* Visible static model placements in the active world can be framed separately in Edit. */
PIXIE_API int32_t pixie_viewport_has_static_models(PixieSession* session);
PIXIE_API PixieResult pixie_viewport_frame_static_models(PixieSession* session);
/* Edit navigation dimension. 0 is automatic, 1 is 2D, 2 is 3D. */
PIXIE_API PixieResult pixie_viewport_dimension_get(PixieSession* session, int32_t* choice, int32_t* resolved);
PIXIE_API PixieResult pixie_viewport_dimension_set(PixieSession* session, int32_t choice);
/* Whether active 3D gameplay requests relative pointer input from its host. */
PIXIE_API int32_t pixie_viewport_captures_pointer(PixieSession* session);

/// Copies the session's PIXIE_PHYSICS_DEBUG_* presentation bits.
PIXIE_API PixieResult pixie_physics_debug_get(PixieSession* session, uint32_t* flags);
/// Sets presentation bits without editing the scene. Unknown bits return PIXIE_ERROR_ARGUMENT.
PIXIE_API PixieResult pixie_physics_debug_set(PixieSession* session, uint32_t flags);
/* PIXIE_LIGHTING_DEBUG_* bits; until set, light bounds show in Edit and nothing in Play. */
PIXIE_API PixieResult pixie_lighting_debug_get(PixieSession* session, uint32_t* flags);
PIXIE_API PixieResult pixie_lighting_debug_set(PixieSession* session, uint32_t flags);
/// Copies the last failure on this thread. Returns UTF-8 bytes excluding NUL, even if truncated.
PIXIE_API int32_t pixie_last_error(char* buffer, int32_t capacity);
/* Scene movement and particle-physics diagnostics from the latest sync/update. required includes the null
 * terminator. Query with null buffer/capacity 0; no simulation step is performed. */
PIXIE_API PixieResult pixie_movement_status(PixieSession* session, char* buffer, int32_t capacity,
                                           int32_t* required);
/* Display name of scene filter slot 1..31, including undefined/invalid-slot fallback names.
 * No simulation/backend allocation. required includes NUL; capacity 0 measures. */
PIXIE_API PixieResult pixie_collision_layer_name(PixieSession* session, int32_t slot,
    char* buffer, int32_t capacity, int32_t* required);
/* Display name of light layer slot 1..8 (LightLayers2D, else "Default" for slot 1 and
 * "Light layer N"). Version 19. required includes NUL; capacity 0 measures. */
PIXIE_API PixieResult pixie_light_layer_name(PixieSession* session, int32_t slot,
    char* buffer, int32_t capacity, int32_t* required);

/* Session: the game, its World, and its time. Create it with the host's GL context current; the
 * view is width x height pixels. Loads the GL functions for that context. */
PIXIE_API PixieResult pixie_session_create(int32_t width, int32_t height, uint64_t seed,
                                           PixieSession** session);
/* Releases the session and its GL objects; the same context must be current. Null is ignored. */
PIXIE_API void pixie_session_destroy(PixieSession* session);
/* The project's name: the project file's when a project folder is open, else the game's. */
PIXIE_API PixieResult pixie_project_name(PixieSession* session, char* buffer, int32_t capacity);
/// Sets a positive view size in pixels. The next render uses that size.
PIXIE_API PixieResult pixie_session_resize(PixieSession* session, int32_t width, int32_t height);
/* Adds `seconds` of wall time and runs the fixed steps it makes due, unless paused. */
PIXIE_API PixieResult pixie_session_advance(PixieSession* session, double seconds);
/* Runs one fixed step now, paused or not. */
PIXIE_API PixieResult pixie_session_step(PixieSession* session);
/// Sets pause (nonzero) or resumes (zero) and clears fractional accumulated time.
PIXIE_API PixieResult pixie_session_set_paused(PixieSession* session, int32_t paused);
/* How fast simulated time runs against the wall time given to advance, from 0.01 to 8 (clamped). */
PIXIE_API PixieResult pixie_session_set_time_scale(PixieSession* session, double scale);
/* Rebuilds the World from the game, with the same seed; the game first reads back its scenario. With
 * a project open, the World is built again from the scene's entities as they are now. */
PIXIE_API PixieResult pixie_session_reset(PixieSession* session);
/* Draws the World into the session's own texture (RGBA8, view-sized, first row at the bottom) and
 * returns the GL texture name. The texture stays valid until the next render, resize, or destroy. */
PIXIE_API PixieResult pixie_session_render(PixieSession* session, uint32_t* texture);
PIXIE_API PixieResult pixie_session_stats(PixieSession* session, PixieStats* stats);

/* Projects: a folder with one <Name>.pixie file and its scenes. Folders are UTF-8 paths.
 * pixie_project_create makes a new project in `folder`, which must be empty or not exist yet: the
 * project takes the folder's name, and its start scene holds one shape. It needs no session and no
 * GL context.
 * pixie_session_open_project is pixie_session_create for the project in `folder`: the World is
 * built from the start scene (its entities, then the game's code), with the scene's seed, and the
 * session starts in PIXIE_MODE_EDIT. */
PIXIE_API PixieResult pixie_project_create(const char* folder);
/* 1 creates a 2D world. 2 creates an empty 3D world. Existing untyped scenes report 0. */
PIXIE_API PixieResult pixie_project_create_with_dimension(const char* folder, int32_t dimension);
PIXIE_API PixieResult pixie_scene_dimension_get(PixieSession* session, int32_t* dimension);
/* Changes the active authored scene in Edit. Refuses incompatible content without discarding it. */
PIXIE_API PixieResult pixie_scene_dimension_set(PixieSession* session, int32_t dimension);
/* The required world dimension for this component, or 0 when it is not restricted. */
PIXIE_API int32_t pixie_type_scene_dimension(PixieSession* session, int32_t type);
PIXIE_API PixieResult pixie_session_open_project(int32_t width, int32_t height, const char* folder,
                                                 PixieSession** session);
/* Writes the scene's entities to the start scene's file; while playing, the ones kept by play. */
/* A recovered v2 snapshot cannot overwrite an existing v1 scene without explicit backed-up
 * conversion. Refusal is PIXIE_ERROR_IO and preserves the file and unsaved state. */
PIXIE_API PixieResult pixie_project_save(PixieSession* session);

/* Validates the GLB scene, geometry, embedded material images and assembly metadata. No session is required. */
PIXIE_API PixieResult pixie_glb_validate(const char* path);

/* Replaces a project-relative GLB with a staged regular file in the same directory. In Edit mode
 * only, with the session context current. On success the staged file is moved to the model path.
 * On failure the staged file and the last usable model are kept. */
PIXIE_API PixieResult pixie_project_reimport_glb(PixieSession* session, const char* reference, const char* staged);
/* Read assembly JSON. Supply an empty or null socket for the hierarchy and all sockets. */
PIXIE_API PixieResult pixie_model_assembly(PixieSession* session, uint32_t entity, const char* socket,
                                          char* buffer, int32_t capacity, int32_t* length);
/* Apply a JSON socket operation. Press is transient and may run in Edit or Play. */
PIXIE_API PixieResult pixie_model_button_edit(PixieSession* session, uint32_t entity, const char* request);
/* 1 when the scene was edited since it was opened or saved, else 0. Creating an entity, adding or
 * removing a component, writing a field of a scene entity, and destroying one, in edit mode, edit
 * it. */
PIXIE_API int32_t pixie_project_unsaved(PixieSession* session);
/* Complete authored scene in Edit mode, distinct from entity fragments. The null-buffer query
 * writes its UTF-8 byte length to `length` without changing the session. A successful restore
 * replaces the authored World and marks the project unsaved; failure publishes no replacement.
 * Both operations require an open project and reject snapshots over 128 MiB. */
PIXIE_API PixieResult pixie_project_snapshot(PixieSession* session, char* buffer, int32_t capacity,
                                             int32_t* length);
PIXIE_API PixieResult pixie_project_restore(PixieSession* session, const char* snapshot);

/** Bounded serial authoring on the owner thread for an owned fallback or explicitly contracted module in Edit.
 * Status returns the current World storage revision and refuses uncontracted factory/borrowed sessions.
 * Edit requires a matching three-field token and a complete v2 document. Failure publishes no replacement;
 * success commits irreversibly and returns a receipt without fallible postcommit callbacks.
 * The host must refuse unfinished gestures before calling, then invalidate bindings on success.
 * No file is written or converted. Timings are milliseconds; publication includes retired-state teardown.
 * Module contract1 is cooperative: no callbacks/cleanup may mutate published or external state. */
typedef struct PixieSceneEditReceipt {
    uint64_t world_revision;
    double preparation_ms;
    double publication_ms;
} PixieSceneEditReceipt;
typedef struct PixieSceneEditToken {
    uint64_t session_identity;
    uint64_t world_revision;
    uint64_t authored_revision;
} PixieSceneEditToken;
/* Read-only owner-thread token, not editing authority. Content revision is conservative for
 * supported authored API attempts; arbitrary raw native Registry changes are not tracked. */
PIXIE_API PixieResult pixie_project_revision(PixieSession* session, PixieSceneEditToken* token);
PIXIE_API PixieResult pixie_project_edit_status(PixieSession* session, uint64_t* revision);
PIXIE_API PixieResult pixie_project_edit_scene(PixieSession* session, const PixieSceneEditToken* expected,
    const char* snapshot, PixieSceneEditReceipt* receipt);
/* Playable destinations, separate from the v2 scope catalog and entity Scene IDs.
 * World is ID 0 and catalog index 0. The owner thread calls these between frames.
 * Text lengths are UTF-8 bytes excluding NUL. A null buffer and capacity 0 measure.
 * Create and rename persist catalog edits without changing the active authoring World.
 * Select requires Edit and refuses dirty authorship before replacing source storage. */
typedef enum PixieDestinationTransitionStatus {
    PIXIE_DESTINATION_TRANSITION_NONE = 0,
    PIXIE_DESTINATION_TRANSITION_PENDING = 1,
    PIXIE_DESTINATION_TRANSITION_COMPLETED = 2,
    PIXIE_DESTINATION_TRANSITION_REFUSED = 3
} PixieDestinationTransitionStatus;

PIXIE_API PixieResult pixie_project_destination_count(PixieSession* session, int32_t* count);
PIXIE_API PixieResult pixie_project_destination_at(PixieSession* session, int32_t index,
    uint64_t* id, char* name, int32_t capacity, int32_t* length);
PIXIE_API PixieResult pixie_project_destination_active(PixieSession* session, uint64_t* id);
PIXIE_API PixieResult pixie_project_destination_create(PixieSession* session, const char* name, uint64_t* id);
PIXIE_API PixieResult pixie_project_destination_create_with_dimension(PixieSession* session, const char* name,
                                                                     int32_t dimension, uint64_t* id);
PIXIE_API PixieResult pixie_project_destination_rename(PixieSession* session, uint64_t id, const char* name);
PIXIE_API PixieResult pixie_project_destination_select(PixieSession* session, uint64_t id);
/* Query outcome separately from the result of this query. Refused retains the old revision. */
PIXIE_API PixieResult pixie_project_destination_transition(PixieSession* session, int32_t* status,
    uint64_t* requested_id, char* diagnostic, int32_t capacity, int32_t* length);

/* Read-only format/membership. Scope 0 means directly in World; invalid entities fail. */
PIXIE_API PixieResult pixie_project_scene_version(PixieSession* session, int32_t* version);
PIXIE_API PixieResult pixie_entity_scene_scope(PixieSession* session, uint32_t entity, uint64_t* scope);
/* Explicitly saves current authorship and converts the active Edit payload with a .v1-backup.
 * Same admission/token contract as candidate editing; no World replacement or format undo. */
PIXIE_API PixieResult pixie_project_convert_scene_v2(PixieSession* session, const PixieSceneEditToken* expected);

/** Session-only viewport Environment selection. A removed scope remains selected while
 * resolution falls back to World. Scene resolution can inherit World values or use an
 * authored override. Selection never writes lighting settings. */
typedef enum PixieEnvironmentSelectionKind {
    PIXIE_ENVIRONMENT_LEGACY_WORLD = 0,
    PIXIE_ENVIRONMENT_SCENE = 1
} PixieEnvironmentSelectionKind;
typedef enum PixieEnvironmentResolutionKind {
    PIXIE_ENVIRONMENT_RESOLVED_WORLD = 0,
    PIXIE_ENVIRONMENT_SCENE_INHERITS_WORLD = 1,
    PIXIE_ENVIRONMENT_REMOVED_SCENE_FALLBACK = 2,
    PIXIE_ENVIRONMENT_SCENE_OVERRIDE = 3
} PixieEnvironmentResolutionKind;
typedef enum PixieEnvironmentLightingState {
    PIXIE_ENVIRONMENT_LIGHTING_ABSENT = 0,
    PIXIE_ENVIRONMENT_LIGHTING_DISABLED = 1,
    PIXIE_ENVIRONMENT_LIGHTING_CONFIGURED = 2
} PixieEnvironmentLightingState;
PIXIE_API PixieResult pixie_viewport_environment_set(PixieSession* session, int32_t kind, uint64_t scene_id);
PIXIE_API PixieResult pixie_viewport_environment_get(PixieSession* session, int32_t* kind, uint64_t* scene_id);
/* `length` is the diagnostic's UTF-8 byte length, excluding NUL. Capacity 0 measures it; a
 * positive capacity copies with NUL and reports PIXIE_ERROR_BUFFER when too small. */
PIXIE_API PixieResult pixie_viewport_environment_resolve(PixieSession* session, int32_t* resolution,
    int32_t* lighting_state, char* diagnostic, int32_t capacity, int32_t* length);
/* Ordered logical Scene definitions, including empty scopes. The name uses the same length and
 * buffer convention as the diagnostic above. These calls never create or edit scopes. */
PIXIE_API PixieResult pixie_scene_scope_count(PixieSession* session, int32_t* count);
PIXIE_API PixieResult pixie_scene_scope_at(PixieSession* session, int32_t index, uint64_t* id,
    char* name, int32_t capacity, int32_t* length);

/* Modes. A session without a project always plays. In edit mode, advance and step run no step;
 * the middle button and the wheel move the camera. Legacy Play rebuilds the current authorship.
 * With independent destinations, Play starts in saved World and Stop restores the retained Edit
 * destination. Play is unpaused and both mode changes replace World storage. Return to edit
 * mode, so nothing done in play stays. Both need a project. */
PIXIE_API int32_t pixie_session_mode(PixieSession* session);
PIXIE_API PixieResult pixie_session_play(PixieSession* session);
PIXIE_API PixieResult pixie_session_stop(PixieSession* session);

/* Input, in view pixels with the origin at the top-left; key and button codes are GLFW's. */
PIXIE_API PixieResult pixie_input_event(PixieSession* session, const PixieInputEvent* event);
PIXIE_API PixieResult pixie_input_cursor(PixieSession* session, double x, double y);
PIXIE_API PixieResult pixie_input_mouse_button(PixieSession* session, int32_t button, int32_t down);
PIXIE_API PixieResult pixie_input_key(PixieSession* session, int32_t key, int32_t down);
PIXIE_API PixieResult pixie_input_scroll(PixieSession* session, double dx, double dy);

/* Entities, oldest first: fills up to `capacity` handles and sets `count` to how many there are. */
PIXIE_API PixieResult pixie_entities(PixieSession* session, uint32_t* entities, int32_t capacity,
                                     int32_t* count);
/* The entity's Name, or an empty string when it has none. */
PIXIE_API PixieResult pixie_entity_name(PixieSession* session, uint32_t entity, char* buffer,
                                        int32_t capacity);
/* 1 when the entity exists, else 0. */
PIXIE_API int32_t pixie_entity_alive(PixieSession* session, uint32_t entity);
/* Destroys the entity at once. Meant for what a host can pick: destroying an entity the game itself
 * holds on to, such as its controls, is the host's risk. */
PIXIE_API PixieResult pixie_entity_destroy(PixieSession* session, uint32_t entity);

/* The camera, as of now: a point in view pixels (origin at the top-left) in world units, and back. */
PIXIE_API PixieResult pixie_view_to_world(PixieSession* session, double x, double y, double* worldX,
                                          double* worldY);
PIXIE_API PixieResult pixie_world_to_view(PixieSession* session, double worldX, double worldY,
                                          double* x, double* y);

/* Picking, in view pixels. Only entities with a Transform2D and a Shape, a Sprite, a Text, or a Path
 * can be picked; particles are not entities. pixie_pick finds the entity under (x, y), widened by
 * `tolerance` pixels, the one drawn on top first: a shape whose radius covers it, nearest center
 * first; else a sprite or a text of a layer of 0 or more (a text by its block of lines); else a path
 * within half its width; else a sprite or a text of a negative layer; or it returns
 * PIXIE_ERROR_NOT_FOUND. pixie_pick_box lists the entities whose position lies in the box with
 * corners (x0, y0) and (x1, y1), in any order of the corners, and the paths whose whole line does,
 * oldest first, filling and counting as pixie_entities does. */
PIXIE_API PixieResult pixie_pick(PixieSession* session, double x, double y, double tolerance,
                                 uint32_t* entity);
PIXIE_API PixieResult pixie_pick_box(PixieSession* session, double x0, double y0, double x1,
                                     double y1, uint32_t* entities, int32_t capacity,
                                     int32_t* count);
/* Where an entity with a Transform2D and a Shape, a Sprite, a Text, or a Path appears in the view, as
 * of the last render: its center and a radius around it, in view pixels; for a shape, the radius it
 * can be picked within; for a sprite or a text, half its rectangle's or block's diagonal; for a path,
 * half the diagonal of the box around its line. */
PIXIE_API PixieResult pixie_entity_view_bounds(PixieSession* session, uint32_t entity, double* x,
                                               double* y, double* radius);
/* The rectangle an entity's Sprite covers in the view, as of the last render, or, without a sprite,
 * its Text's block of lines: four corners (x, y) in view pixels, in `corners[0..7]`, the top-left,
 * top-right, bottom-right, and bottom-left. PIXIE_ERROR_NOT_FOUND for an entity without a Transform2D
 * and a Sprite or a Text. In Edit mode, a collider/character authoring gizmo may instead
 * return its world-axis-aligned outline bounds transformed into view pixels. */
PIXIE_API PixieResult pixie_entity_view_quad(PixieSession* session, uint32_t entity, double* corners);
/* The line an entity's Path draws in the view, as of the last render, corners rounded: up to
 * `capacity` points (x, y) in view pixels into `xy` (2 * capacity doubles), and `count` set to how
 * many there are, as pixie_entities fills and counts. PIXIE_ERROR_NOT_FOUND for an entity without a
 * Transform2D and a Path. */
PIXIE_API PixieResult pixie_entity_view_path(PixieSession* session, uint32_t entity, double* xy,
                                             int32_t capacity, int32_t* count);
/* Removes the particle nearest (x, y) within `radius` pixels, from any particle system; returns
 * PIXIE_ERROR_NOT_FOUND when none is that close. */
PIXIE_API PixieResult pixie_particle_remove_at(PixieSession* session, double x, double y,
                                               double radius);
/* Asks the game to create something at (x, y), such as a boid or a particle at rest; `created`
 * (which may be null) is set to 1 when it did, 0 when the game creates nothing. */
PIXIE_API PixieResult pixie_spawn_at(PixieSession* session, double x, double y, int32_t* created);

/* Creates an entity that belongs to the scene, named `name` (UTF-8; null or empty for none). */
PIXIE_API PixieResult pixie_entity_create(PixieSession* session, const char* name, uint32_t* entity);
/* Writes the entity's Name (UTF-8); null or empty removes it. */
PIXIE_API PixieResult pixie_entity_set_name(PixieSession* session, uint32_t entity, const char* name);

/* Scene IDs. An entity of the scene keeps its scene ID through play, stop, reset, and restoring; its
 * handle does not. pixie_entity_scene_id gives the ID, or PIXIE_ERROR_NOT_FOUND for an entity that
 * is gone or not in the scene (one the game generates); pixie_entity_find gives the live entity with
 * an ID, or PIXIE_ERROR_NOT_FOUND. */
PIXIE_API PixieResult pixie_entity_scene_id(PixieSession* session, uint32_t entity, uint64_t* id);
PIXIE_API PixieResult pixie_entity_find(PixieSession* session, uint64_t id, uint32_t* entity);

/* Optional parenting extension. UINT32_MAX denotes a root or a detach target.
 * The edit applies to authored selections in a version 3 scene in Edit mode.
 * keep_local is 0 (keep world pose) or 1 (keep local pose). */
PIXIE_API PixieResult pixie_entity_parent_2d(PixieSession* session, uint32_t entity, uint32_t* parent);
PIXIE_API PixieResult pixie_entities_set_parent_2d(PixieSession* session, const uint32_t* entities,
                                                int32_t count, uint32_t parent, int32_t keep_local,
                                                int32_t* changed);

/* Snapshots: scene entities as text in the scene's format (format "pixie-entities"), to bring them
 * back or copy them. pixie_entities_snapshot writes `count` entities into `buffer` with a NUL and
 * sets `length` to the text's full length; a null buffer with capacity 0 asks for the length, and a
 * buffer too small gets PIXIE_ERROR_BUFFER. Entities that are gone or not in the scene are left out.
 * pixie_entities_restore adds a snapshot's entities: PIXIE_RESTORE_SAME_IDS with their IDs, none of
 * which may be in the World (to bring back entities that were destroyed), PIXIE_RESTORE_NEW_IDS
 * with new ones (a copy: a reference to an entity of the snapshot names its copy, one to another
 * entity keeps naming it). It fills up to `capacity` handles of the entities added, in the
 * snapshot's order, and sets `count` to how many; nothing is added when it fails. */
typedef enum PixieRestore {
    PIXIE_RESTORE_SAME_IDS = 0,
    PIXIE_RESTORE_NEW_IDS = 1
} PixieRestore;
/* Read-only structural admission before import/replacement. Replacing IDs are SceneIds,
 * permitted only with SAME_IDS. Does not invoke component callbacks or promise application atomicity. */
PIXIE_API PixieResult pixie_entities_validate(PixieSession* session, const char* snapshot, int32_t ids,
    const uint64_t* replacing, int32_t count);
PIXIE_API PixieResult pixie_entities_snapshot(PixieSession* session, const uint32_t* entities, int32_t count,
                                              char* buffer, int32_t capacity, int32_t* length);
PIXIE_API PixieResult pixie_entities_restore(PixieSession* session, const char* snapshot, int32_t ids,
                                             uint32_t* entities, int32_t capacity, int32_t* count);
/* Prepare a complete candidate document plus ordered persistent IDs, never mutate World.
 * Empty snapshot deletes replacing IDs. Output JSON: {document:scene,ids:[hex,...]}.
 * Publication must use pixie_project_edit_scene with the same expected token. */
PIXIE_API PixieResult pixie_project_prepare_fragment(PixieSession* session, const PixieSceneEditToken* expected,
    const char* snapshot, int32_t ids, const uint64_t* replacing, int32_t replacing_count,
    double offset_x, double offset_y, char* buffer, int32_t capacity, int32_t* length);

/* Component types that can be inspected, by index from 0 to pixie_type_count - 1. */
PIXIE_API int32_t pixie_type_count(PixieSession* session);
/* The index of the type named `name`, or PIXIE_ERROR_NOT_FOUND. */
PIXIE_API PixieResult pixie_type_find(PixieSession* session, const char* name, int32_t* type);
PIXIE_API PixieResult pixie_type_name(PixieSession* session, int32_t type, char* buffer,
                                      int32_t capacity);
/// Copies the descriptor's declared project-relative source path, or empty when unset.
PIXIE_API PixieResult pixie_type_source(PixieSession* session, int32_t type, char* buffer, int32_t capacity, int32_t* length);
/// Optional trigger action source catalog, as JSON records with id, action label, file and one-based line.
/// Zero capacity measures the output including its NUL terminator.
PIXIE_API PixieResult pixie_trigger_action_sources_v2(PixieSession* session, char* buffer, int32_t capacity, int32_t* length);
/// Returns the PIXIE_TYPE_* flags of the descriptor, or zero for an invalid session or index.
PIXIE_API uint32_t pixie_type_flags(PixieSession* session, int32_t type);
/* 1 when the entity has a component of the type, else 0. */
PIXIE_API int32_t pixie_entity_has(PixieSession* session, uint32_t entity, int32_t type);
/* Read-only authoring admission: empty text means allowed; otherwise explains the rejection.
 * required includes NUL; null buffer with capacity 0 measures. Invalid type/entity is an error.
 * Re-adding an existing component is allowed. Loading snapshots remains permissive for repair. */
PIXIE_API PixieResult pixie_component_add_status(PixieSession* session, uint32_t entity, int32_t type,
                                               char* buffer, int32_t capacity, int32_t* required);
/* Adds a component of the type with its default values, or keeps the one the entity has; removes
 * it. Missing defaults or a rejected native admission rule return PIXIE_ERROR_ARGUMENT. */
PIXIE_API PixieResult pixie_component_add(PixieSession* session, uint32_t entity, int32_t type);
PIXIE_API PixieResult pixie_component_remove(PixieSession* session, uint32_t entity, int32_t type);
/* Record lists contain up to 256 items. item_type uses the ordinary component field metadata.
 * Item indices are valid until insert/remove/restore. No native pointers leave the session.
 * List editing is one level; nested records can be serialized but need a future path API.
 * edit inserts a default item (remove=0) or erases one (remove=1); other values are rejected. */
PIXIE_API PixieResult pixie_record_info(PixieSession*, uint32_t entity, int32_t type, int32_t list,
                                      int32_t* item_type, int32_t* count);
PIXIE_API PixieResult pixie_record_edit(PixieSession*, uint32_t entity, int32_t type, int32_t list,
                                      int32_t index, int32_t remove);
PIXIE_API PixieResult pixie_record_get(PixieSession*, uint32_t entity, int32_t type, int32_t list,
                                     int32_t index, int32_t field, PixieValue* value);
PIXIE_API PixieResult pixie_record_set(PixieSession*, uint32_t entity, int32_t type, int32_t list,
                                     int32_t index, int32_t field, const PixieValue* value);
PIXIE_API PixieResult pixie_record_get_points(PixieSession*, uint32_t entity, int32_t type, int32_t list,
                                            int32_t index, int32_t field, double* xy, int32_t capacity, int32_t* count);
PIXIE_API PixieResult pixie_record_set_points(PixieSession*, uint32_t entity, int32_t type, int32_t list,
                                            int32_t index, int32_t field, const double* xy, int32_t count);
PIXIE_API PixieResult pixie_record_get_text(PixieSession*, uint32_t entity, int32_t type, int32_t list,
                                          int32_t index, int32_t field, char* text, int32_t capacity, int32_t* required);
PIXIE_API PixieResult pixie_record_set_text(PixieSession*, uint32_t entity, int32_t type, int32_t list,
                                          int32_t index, int32_t field, const char* text);
PIXIE_API int32_t pixie_field_count(PixieSession* session, int32_t type);
PIXIE_API PixieResult pixie_field_name(PixieSession* session, int32_t type, int32_t field,
                                       char* buffer, int32_t capacity);
PIXIE_API PixieResult pixie_field_kind(PixieSession* session, int32_t type, int32_t field,
                                       int32_t* kind);
/* The field's metadata (sizeof(PixieFieldInfo) is 72), and one of its texts (empty when unset). */
PIXIE_API PixieResult pixie_field_info(PixieSession* session, int32_t type, int32_t field,
                                       PixieFieldInfo* info);
PIXIE_API PixieResult pixie_field_text(PixieSession* session, int32_t type, int32_t field,
                                       int32_t which, char* buffer, int32_t capacity);
/* Optional presentation extension. A slash-separated group path, or empty for a root field. */
PIXIE_API PixieResult pixie_field_group(PixieSession* session, int32_t type, int32_t field,
                                      char* buffer, int32_t capacity);
/// Queries storage and project policy for a field on a live entity. This is not edit admission.
PIXIE_API PixieResult pixie_field_authoring_lock(PixieSession* session, uint32_t entity,
                                                int32_t type, int32_t field, int32_t* locked);
/** Optional Edit-mode guide in world units, with diameter in meters.
 * Successful radius zero means no guide. Invalid geometry returns PIXIE_ERROR_ARGUMENT. */
PIXIE_API PixieResult pixie_authoring_circle(PixieSession* session, uint32_t entity,
                                            double* x, double* y, double* radius, double* diameter_m);
PIXIE_API int32_t pixie_field_enum_count(PixieSession* session, int32_t type, int32_t field);
PIXIE_API PixieResult pixie_field_enum_name(PixieSession* session, int32_t type, int32_t field,
                                            int32_t value, char* buffer, int32_t capacity);
PIXIE_API PixieResult pixie_field_get(PixieSession* session, uint32_t entity, int32_t type,
                                      int32_t field, PixieValue* value);
/* An ENUM field takes a whole x from 0 to pixie_field_enum_count - 1; other values are refused
 * with PIXIE_ERROR_ARGUMENT and leave it unchanged, here and in pixie_record_set. */
PIXIE_API PixieResult pixie_field_set(PixieSession* session, uint32_t entity, int32_t type,
                                      int32_t field, const PixieValue* value);
/* A TEXT field, in UTF-8. pixie_field_get_text writes it into `buffer` with a NUL and sets `length`
 * to its full length, as pixie_entities_snapshot does; pixie_field_set_text replaces it. Other
 * kinds go through pixie_field_get and pixie_field_set, and these refuse them (and those refuse
 * TEXT) with PIXIE_ERROR_ARGUMENT. */
PIXIE_API PixieResult pixie_field_get_text(PixieSession* session, uint32_t entity, int32_t type,
                                           int32_t field, char* buffer, int32_t capacity,
                                           int32_t* length);
PIXIE_API PixieResult pixie_field_set_text(PixieSession* session, uint32_t entity, int32_t type,
                                           int32_t field, const char* text);
/* A POINT_LIST field, such as a path's points: pixie_field_get_points fills up to `capacity` points
 * (x, y) into `xy` (2 * capacity doubles) and sets `count` to how many there are, so a call with
 * capacity 0 asks for the count; pixie_field_set_points replaces them with `count` points from
 * `xy`. They refuse other kinds with PIXIE_ERROR_ARGUMENT, as pixie_field_get and pixie_field_set
 * refuse POINT_LIST. */
PIXIE_API PixieResult pixie_field_get_points(PixieSession* session, uint32_t entity, int32_t type,
                                             int32_t field, double* xy, int32_t capacity, int32_t* count);
PIXIE_API PixieResult pixie_field_set_points(PixieSession* session, uint32_t entity, int32_t type,
                                             int32_t field, const double* xy, int32_t count);

/* An image of the session, as a Sprite names it (relative to the project folder): its GL texture,
 * owned by the session (RGBA8, premultiplied alpha, first row at the top, valid until the image
 * changes on disk or the session stops), and its size in pixels. An image that cannot be read
 * gives PIXIE_ERROR_IO, with the reason in pixie_last_error. Needs the session's GL context. */
PIXIE_API PixieResult pixie_image(PixieSession* session, const char* path, uint32_t* texture,
                                  int32_t* width, int32_t* height);

#ifdef __cplusplus
}
#endif

#endif /* PIXIE_CAPI_H */
