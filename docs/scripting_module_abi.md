# C# Module ABI

Status: implemented for the `scene`, `ui`, `audio` and `rml_ui` modules; managed ABI v43.

Baseline: `feature/csharp-scene-tree`. Native code owns rendering, the Vulkan runtime, the
module resolver, and primitive/scene import. Managed code owns scene construction, asset
selection and decoding, scene activation, scripts, and the frame/shutdown callbacks. The
native preview path is gone: `[[scene.objects]]` is parsed for tooling only and the host
imports nothing from it.

## 1. Ownership boundary

The host has no fallback scene for a scripted project. Startup is split so the project owns
every startup decision before the window and the Vulkan runtime exist:

1. Load `scripts_base.dll` and the project assembly.
2. Find exactly one concrete `game_entry` in the project assembly.
3. Call `game_entry.preinit(startup_options*, int argc, byte** argv)` with the original command
   line. The project fills `startup_options`; it must not touch the scene or the renderer.
4. The host creates the window and the Vulkan runtime from those options.
5. Call `game_entry.initialize(native_api*, managed_api*)`.
6. Validate that the project registered `managed_api.update` and `managed_api.stop`; the
   managed bootstrap installs the `managed_api.before_frame` and `managed_api.after_frame`
   entries used for the frame boundaries.

The project entry:

1. Resolves `scene_api` from `native_api.get_module` during `initialize`.
2. Creates a standalone `scene_tree`.
3. Selects and loads assets through `asset_manager`.
4. Creates every root and child node.
5. Calls `scene_tree.try_activate()`.
6. Binds renderable assets with `scene_tree.try_bind_asset`.
7. Attaches scripts.
8. Writes its `update` and `stop` function pointers into `managed_api`; the bootstrap installs
   the two frame boundary entries.

There is no `start_scene`, `scene_builder`, object count, binding array, or native object-root
allocation. `[scripts]` selects the project assembly (the managed path); `[[scene.objects]]`
remains parsed project metadata for tooling only, and a managed project decides its own object
graph.

## 2. Core structures

```cpp
struct native_api {
    void(* log)(char const* utf8, std::uint32_t length) = nullptr;
    script_status(* get_module)(std::uint32_t module, void const** table,
                                std::uint32_t* byte_size) = nullptr;
    script_status(* request_screenshot)() = nullptr;
    void(* set_input_event_callback)(void(* callback)(void* context, input_event const* event),
                                     void* context) = nullptr;
    script_status(* abi_layout)(abi_layout_entry* out, std::uint32_t capacity) = nullptr;
    script_status(* notify_rendering)() = nullptr;
    script_status(* set_frame_boundary_timeout)(std::uint32_t milliseconds) = nullptr;
    script_status(* panic)(utf8_view message, utf8_view source_file, std::uint32_t line,
                          utf8_view managed_stack) = nullptr;
};

enum class abi_type : std::uint32_t {
    native_api = 1, managed_api, frame_info, transform_value, input_event,
    point_light_desc, material_override_desc, startup_options, head_basis_desc, face_frame_desc,
    animation_state, diagnostic_counters, toon_rig_desc,
    // ABI 42: the rml_ui table passes this payload by pointer, so its size is mirrored here too.
    rml_ui_event,
};

struct abi_layout_entry {
    abi_type type;
    std::uint32_t size;
};

struct animation_state {
    std::uint32_t playable_count = 0;  // clips the player holds
    std::uint32_t current = 0;         // index of the selected clip
    std::uint8_t has_active = 0;       // a clip is selected
    std::uint8_t playing = 0;          // the clock advances on each frame
    std::uint8_t available = 0;        // the host has a player at all
    std::uint8_t padding = 0;
    float time = 0.0F;      // seconds into the clip
    float duration = 0.0F;  // the clip's looping length in seconds
    float speed = 0.0F;     // playback-rate multiplier
};

enum class input_event_type : std::uint32_t {
    mouse_move = 1,
    mouse_button,
    scroll,
    key,
    character,
    focus_lost,
};

struct input_event {
    input_event_type type;
    std::int32_t button;
    std::uint8_t down;
    std::uint8_t padding[3];
    std::int32_t key;
    float x, y, dx, dy, wheel;
    std::uint32_t codepoint;
};

// The orbit pose the managed game owns, passed by pointer through get_camera / set_camera.
// It carries no abi_layout entry, so this size is guarded only by the sender's own static_assert.
struct camera_state {
    float yaw_degrees = 0.0F;
    float pitch_degrees = 0.0F;
    float distance = 2.2F;
    vector_3 target{};
};

struct managed_api {
    script_status(* update)(frame_info const* frame) = nullptr;
    script_status(* stop)() = nullptr;
    void(* before_frame)() = nullptr;
    void(* after_frame)() = nullptr;
};

struct startup_options {
    std::int32_t capture_frames = 0;
    std::int32_t capture_windowed = 0;
    std::int32_t camera_set = 0;
    float camera_yaw_degrees = 0.0F;
    float camera_pitch_degrees = 0.0F;
    float camera_distance = 2.2F;
    std::int32_t target_set = 0;
    vector_3 target{};
    float sweep_yaw_deg_per_frame = 0.0F;
    float animation_seconds_per_frame = 0.0F;
    std::int32_t check_project = 0;
    std::int32_t reserved = 0; // Keeps the startup record layout stable.
};

struct frame_info {
    std::uint64_t scene = 0;
    float delta_time = 0.0F;
    std::uint32_t input_count = 0;
    std::uint8_t const* input = nullptr;
};
```

`frame_info` is 24 bytes and fixed for the ABI version. `scene` is the native script-scene id
(`script_scene::scene_id`), not the managed tree id; `get_active_scene` reports the tree id. The
input bytes are borrowed for one update call.

The managed bridge exposes the `preinit`/`initialize` lifecycle entries plus the frame signal.
It does not publish the scene table itself; the project loads and initializes `scene_api`.

`native_api.set_input_event_callback` carries the WINDOW'S EVENT STREAM to managed code: key,
mouse button, cursor move (with the delta since the previous move), scroll, typed character, and
focus loss. The callback arrives on the render thread, in the order the window produced the events,
and `context` is handed back untouched. The host keeps no input state of its own - what a wheel
notch or an escape key means is the game's decision - and this stream is separate from the
named-action bytes in `frame_info`, which the host fills from the project's `[input.actions]`
bindings. A null callback stops the forwarding.

`native_api.request_screenshot` is the scripted counterpart of the F12 key: it asks the renderer
to capture the next frame recorded after the request, which is then saved under
`[paths] screenshot_dir` with a timestamped file name. C# projects call
`deren.screen_snapshot.try_request()`; there is no path argument and the call is a request, not a
synchronous save.

`scene_api.set_environment_hdr(path, slot)` replaces ONE image-based-lighting slot. The path names
a baked `.ibl` or an equirectangular `.hdr`; a relative path is resolved against the executable
directory, and an empty path loads the procedural sky into that slot. The call only validates and
queues the request: the host prepares and uploads the IBL between frames, so a success means the
slot and the path were accepted, and a later decode failure keeps that slot's current environment.

Slot 0 is the scene-wide environment every rendered scene shares, and it is the only slot with a
BRDF LUT (the LUT is shared, so the custom slots upload none). Slots 1..15 are the per-material
lanes: a material record carries the slot number in its flags (`material_override.environment_slot`
on the C# side), and the shaders sample that slot's cubemap pair out of the descriptor heap. The
engine's `layout::heap_environment_capacity` (sixteen) is the bound; a larger slot is rejected with
`invalid_argument`. A node's lane is selected through `set_material_override` per subtree, which is
what the editor turns into a per-object environment dropdown; one request is in flight at a time: a
newer call replaces a queued one, whatever slot it names.
C# projects call `deren.render_settings.environment.set_hdr(string? path)` for slot 0 and
`deren.render_settings.environment.set_slot_hdr(int slot, string? path)` for any slot.

Each asset's `asset.toml` may declare the renderer pipelines it supports and the one a bind starts
on (`default_pipeline`, `pipelines`). `bind_asset` applies the declared default to the imported
subtree, and `set_pipeline` switches every imported primitive under a bind root to another declared
name. The pipeline names are the ones the project registers with the renderer (`pbr`, `unlit`,
`game_toon`); a gaussian asset declares none. C# projects read the declarations through
`asset_manager.supported_pipelines` / `asset_manager.try_get_default_pipeline` and switch with
`scene_tree.try_set_pipeline`.

An `asset.toml` may also declare the up axis its model was authored in (`up_axis = "y"` or `"z"`,
default `"y"`). The engine, its shaders and the captured game-toon profiles all assume a Y-up world,
while Blender writes Z-up by default, so a `"z"` asset is turned upright by the loader: the -90 degree
about X correction is pre-multiplied into every SCENE ROOT node's local transform, and the world
matrices are rebuilt. The vertices, the inverse bind matrices, the joints and every animation channel
are left untouched, so the whole asset stays in one frame - joint worlds, inverse bind matrices, the
mesh node and the clips keep agreeing with each other - and the correction arrives on screen exactly
once, through the mesh node's world transform. The captured hair shader reads its root frame as the
world axes for the same reason: normalising the up axis at load is what makes the asset frame and the
world frame coincide, and reading the per-draw model matrix there would re-introduce the authored
axes. The one caveat is an animation channel that targets a scene root node, which would overwrite the
prepended rotation; no current asset does that. `asset/laevatain` declares `up_axis = "z"`.

The `[render]` and `[lighting]` post-processing settings are runtime state too: exposure, tone
mapping, IBL calibration (`set_environment`), sun intensity, bloom, FXAA, TAA, SSAO, and the
G-buffer debug view can change between frames. Each setter validates its arguments against the
renderer's documented range and rejects an out-of-range value with `invalid_argument` instead of
clamping it; a host that publishes no owner for the global state, or no setter, reports
`scene_not_found`, and a host that cannot apply the accepted value reports `script_failure`. C#
projects call the `render_settings` domains (`render_settings.post.*`, `render_settings.environment.*`, `render_settings.lighting.*`, `render_settings.frame.*`).

The `[lighting]` sun direction, the square area emitter, and the clustered-light switch are runtime
state too. `set_sun_direction` takes the direction FROM the surface TOWARD the sun (finite and
non-zero); `set_area_light` takes the emitter centre, its half side length (`half <= 0` clears it,
in which case the axis and penumbra are ignored), the irradiance energy mode, the emitter's normal
axis (non-zero for a live emitter), and a `penumbra >= 0`; `set_clustered_lights` flips the
clustered path. A relight drops the accumulated TAA history, and the status model matches the
post-processing knobs. C# projects call the `render_settings.lighting` domain.

The punctual light set is runtime state as well, and it is the one lighting entry that carries data
rather than a knob: `set_point_lights` replaces the WHOLE set from an array of `point_light_desc`
records (a count of zero clears it), and the managed side pushes a rig -- a project file, in the
demo's case -- with `render_settings.lighting.set_point_lights`. A record is validated field by field, so a
non-finite value, a non-positive range, or a spot with a zero direction rejects the call and leaves
the previous set applied; a count above the engine's `max_punctual_lights` (128) is rejected rather
than truncated, because a silently dropped light is a picture that no longer matches its data.

## 3. Scene module table

The table is static, typed, and versioned by the global `managed_abi_version`; since v33 the
host also reports its `sizeof` from `get_module`, and the managed side refuses a table whose size
does not match its own layout:

```cpp
struct scene_api {
    get_transform;
    set_transform;
    try_spawn;
    try_despawn;
    create_scene_tree;
    activate_scene;
    get_active_scene;
    deactivate_scene;
    destroy_scene_tree;
    create_node;
    destroy_node;
    get_node_transform;
    set_node_transform;
    set_node_visible;
    list_asset;
    load_asset;
    release_asset;
    bind_asset;
    get_camera;             // (camera_state* value)
    set_camera;             // (camera_state const* value)
    set_environment_hdr;
    asset_pipeline_count;
    asset_pipeline;
    asset_default_pipeline;
    set_pipeline;
    set_exposure;
    set_tone_mapping;
    set_environment;
    set_sun_intensity;
    set_bloom;
    set_fxaa;
    set_taa;
    set_ssao;
    set_gbuffer_debug;
    set_sun_direction;
    set_area_light;
    set_clustered_lights;
    set_point_lights;   // (point_light_desc const* lights, uint32 count)
    set_material_override;   // (uint64 tree, node_handle node, material_override_desc const* value)
    set_max_fps;            // (double fps)
    set_toon_shading;       // (float steps, float softness)
    set_shadow_enabled;     // (uint8 enabled)
    asset_face_frame;       // (asset_handle asset, face_frame_desc* value)
    set_head_basis;         // (uint32 index, head_basis_desc const* value)
    set_capture_camera;     // (uint8 enabled, float const position[3], uint32 face, float near, float far)
    request_radiance_capture;
    acquire_radiance_image; // (uint32* width, uint32* height, float* rgba, uint32 float_count)
    reset_temporal_history;
    write_radiance_cube;    // (utf8_view path, uint32 size, float const* pixels, uint32 float_count)
    // ABI 46: the animation player is addressed by the scene tree and the PLACEMENT node.
    get_animation_state;    // (uint64 tree, node_handle node, animation_state* value)
    animation_playable_count;   // (uint64 tree, node_handle node, uint32* count)
    animation_playable_name;    // (uint64 tree, node_handle node, uint32 index, utf8_view* name)
    select_animation;       // (uint64 tree, node_handle node, uint32 index)
    set_animation_playing;  // (uint64 tree, node_handle node, uint8 playing)
    set_animation_speed;    // (uint64 tree, node_handle node, float speed)
    set_animation_time;     // (uint64 tree, node_handle node, float seconds)
    // ABI 38: reading the graph back, world <-> screen, and frame counters.
    node_child_count;       // (uint64 tree, node_handle node, uint32* count)
    node_child;             // (uint64 tree, node_handle node, uint32 index, node_handle* child)
    node_name;              // (uint64 tree, node_handle node, utf8_view* name)
    get_node_flags;         // (uint64 tree, node_handle node, uint32* flags)
    set_node_flags;         // (uint64 tree, node_handle node, uint32 flags, uint32 mask)
    reparent_node;          // (uint64 tree, node_handle node, node_handle parent, uint8 keep_transform)
    viewport_size;          // (uint32* width, uint32* height)
    project_point;          // (float const world[3], float screen[3])
    screen_ray;             // (float x, float y, float origin[3], float direction[3])
    query_counters;         // (diagnostic_counters* out)
    gpu_timing_summary;     // (utf8_view* text)
    // ABI 39: the toon light rig, queued and published between frames.
    set_toon_rig;           // (toon_rig_desc const* rig)
    get_toon_rig;           // (toon_rig_desc* rig)
    // ABI 40: renaming a node in place.
    set_node_name;          // (uint64 tree, node_handle node, utf8_view name)
    // ABI 41: the projection aspect the scene is rendered with; 0 follows the window again.
    set_scene_aspect;       // (float aspect)
    // ABI 43: the application window, for a project that draws its own caption.
    window_minimize;        // ()
    window_toggle_maximize; // ()
    window_is_maximized;    // (uint8* maximized)
    window_close;           // ()
    window_begin_drag;      // ()
    // ABI 48: cross-fade to a clip over seconds on the player addressed by tree and node.
    cross_fade_animation;   // (uint64 tree, node_handle node, uint32 index, float seconds)
    // ABI 48: batch removal of children and roots. A zero parent handle is invalid_argument
    // (unlike the query entries it does not name the root list); a stale or foreign parent is
    // invalid_node and an out-of-bounds range is invalid_argument.
    destroy_children;       // (uint64 tree, node_handle parent)
    destroy_children_range; // (uint64 tree, node_handle parent, uint32 first, uint32 count)
    destroy_roots;          // (uint64 tree, uint32 first, uint32 count)
};
```

The order is part of the ABI. C# mirrors it with one layout and validates every pointer before
publishing the table. The camera, environment, pipeline, post-processing, lighting, graph read-back,
screen-space, diagnostic, toon-rig, rename, aspect and batch-removal entries are optional: a host that predates them
leaves the pointer null, and the C# wrapper reports `module_unavailable`.

- `create_scene_tree` creates an empty independent tree and returns a process-wide tree id.
- `activate_scene` attaches the tree to the current project scene and calls the native
  `runtime.set_scene` host callback. It succeeds at most once per tree and only during
  `game_entry.initialize`.
- `get_active_scene` returns the currently active tree id, or 0.
- `deactivate_scene` detaches the active tree before `destroy_scene_tree`; the renderer must not
  begin another frame with that tree after the call returns.
- `destroy_scene_tree` rejects an active tree.
- Node handles are 64-bit process-wide ids. A zero parent creates a root.
- `set_node_visible` writes the node's visible flag; the renderer hides the whole subtree.
- `destroy_children` removes every child of `parent` and destroys each child's subtree; the parent
  keeps its handle and its place in the tree. `destroy_children_range` removes the children in
  `[first, first + count)` and keeps the surviving children in their original order; `destroy_roots`
  does the same for the tree's root list. A zero parent handle is `invalid_argument`, a stale or
  foreign parent is `invalid_node`, an unknown tree is `scene_not_found`, and an out-of-bounds range
  is `invalid_argument`; a zero count succeeds without touching the tree. Before the nodes are
  removed the host clears the host state scoped to each removed child or root, exactly as a
  per-node removal does. The C# wrappers are `scene_tree.destroy_children(parent)` and
  `scene_tree.destroy_children(parent, first, count)`, plus `scene_tree.destroy_roots(first, count)`,
  each with an `out script_status` twin.
- `load_asset` decodes the file named by the library id, resolves its materials, and stores the
  resulting source model in the managed asset registry. It does not consult `[[scene.objects]]`.
- `bind_asset` is the only path that turns a loaded asset into renderable primitives. It imports
  the registry's scene and resolved material slice under the requested parent and returns the
  instance root. Native object slots and their preloaded models are not involved. When the asset's
  manifest declares a default pipeline, the bind applies it before returning.
- `asset_pipeline_count` / `asset_pipeline` enumerate the pipelines one loaded asset declares, in
  manifest order. The names are borrowed from the managed asset registry and stay valid while the
  handle is loaded; a gaussian asset reports zero.
- `asset_default_pipeline` reports the pipeline a bind starts on. It fails with `asset_invalid`
  for an asset that declares none.
- `set_pipeline` switches every imported primitive under a `bind_asset` root to one declared
  pipeline. The root must be the handle `bind_asset` returned on the active tree; an undeclared
  name is `invalid_argument`, a stale or foreign node is `invalid_node`, and a tree that is not
  the active scene is `scene_not_found`. Hidden subtrees switch too.
- `set_exposure` (0.05..20), `set_tone_mapping` (0..2), `set_environment` (rotation in degrees,
  strength 0..64, background 0..3, colour channels 0..1, blur 0..1), `set_sun_intensity` (0..3),
  `set_bloom` (intensity 0..4, threshold 0..0.75), `set_fxaa` (subpixel and edge threshold 0..1),
  `set_taa` (`blend_static` 0..0.99 and `0 <= blend_min <= blend_static`), `set_ssao` (radius >= 0,
  intensity 0..1, samples <= 16), and `set_gbuffer_debug` write the global runtime state the
  `[render]`/`[lighting]` startup settings used to own. They are not per tree; an out-of-range value
  is `invalid_argument`.
- `set_sun_direction` (finite, non-zero), `set_area_light` (finite centre/half/penumbra, `half <= 0`
  clears, a live emitter needs a non-zero axis), and `set_clustered_lights` write the global lighting
  state the `[lighting]` startup settings used to own. A direction or emitter change drops the TAA
  history.
- `set_point_lights` replaces the whole punctual set from `point_light_desc` records: position,
  direction and colour triples, intensity, range, the spot flag, the cone's outer/inner half-angle
  cosines (`has_inner_cos` says whether the inner one is used), and the toon stages' `npr_mode` /
  `npr_data`. A count of zero clears every light. A count above 128, a null array with a non-zero
  count, a non-finite field, a non-positive range, or a spot with a zero direction is
  `invalid_argument`, and the previous set stays.
- `set_max_fps` sets the frame rate cap: zero runs uncapped, a positive value paces the loop. A
  negative or non-finite value is `invalid_argument` (the runtime clamps what it is given, so the
  caller's mistake must not silently become "uncapped"). `set_toon_shading` sets the toon stages'
  diffuse band count (0 keeps them smooth, 32 is the ceiling) and the step softness (0..1);
  `set_shadow_enabled` turns the directional shadow pass on or off, and turning it off clears the
  maps rather than only hiding their contribution.
- `set_material_override` writes per-object material factors for a node and its whole subtree: a
  tint, metallic/roughness/emissive scales, an environment lane (0..15), and the unlit flag. The
  factors replace the imported material rather than accumulating on it, and the host keeps one
  cloned row per leaf, so repeated calls rebuild that clone from the imported row. An `enabled` of
  zero hands the subtree back to its imported materials. A non-finite factor or a lane above 15 is
  `invalid_argument`; a node outside the active tree is `invalid_node`. Hidden subtrees are
  rewritten too, so they come back with the same factors.
- `asset_face_frame` returns the face frame the glTF loader measured while decoding the asset: the
  local `forward`/`right` axes, their world-space counterparts, the world head centre, and the head
  joint/skin index plus a `head_relative` flag. An asset the loader could not measure reports
  `asset_invalid` rather than a made-up frame, and an unknown handle is `asset_not_found`.
- `set_head_basis` publishes the frame one character slot is shaded against, in world space: a
  front/right/up basis, the head centre, and the `captured`/`has_center` flags that tell the shader
  whether the basis came from the measured face and whether the centre is known at all. The index
  must be below the engine's `max_game_toon_characters` (16); a non-finite value, a degenerate
  front/right axis, or a flag above 1 is `invalid_argument`. A slot that is never published keeps
  the glTF basis, so a project that ignores the feature gets the same picture as one that does not.
- `get_camera` copies the renderer's orbit pose into `value`, and `set_camera` writes one back.
  `camera_state` is 24 bytes: yaw and pitch in degrees, a positive distance, and a world-space
  target; `set_camera` converts the angles to radians and stores the pose as given, without
  normalising yaw or clamping pitch. A null pointer, a non-finite angle or target component, or a
  distance of zero or less is `invalid_argument`; both entries answer `scene_not_found` when no
  scene is active or the host exposes no camera entry.

- `set_capture_camera` installs the offscreen cube-capture camera (`enabled == 0` restores the
  orbit camera and turns the capture pass off). A live camera needs a finite position, a face in
  0..5, a positive near plane, and a far plane beyond it. `request_radiance_capture` arms the readback
  for the next frame; it accepts one outstanding request at a time. `acquire_radiance_image` copies
  the settled face out as canonicalized RGBA floats (mirrored into the cube convention, alpha exactly
  1) and fills the dimensions it actually had. `reset_temporal_history` drops the accumulated TAA
  history between faces. `write_radiance_cube` writes six collected faces as an IBL1 file.
- The capture renders at the render extent, not at a free size: the face is the frame the window is
  already drawing, so a cube needs a square window whose side is a power of two in 16..512 and a
  mismatched extent is reported instead of being stretched. An existing output file is never
  overwritten (the writer stages a `.part-<clock>` sibling and renames it).
- The character animation player is per PLACEMENT since ABI 46, so `tree` and `node` address one:
  the placement's `node_handle` in the scene tree that owns it. Two placements of the same asset
  import their own copy of the skeleton, so each gets its own player, its own clock, its own clip
  selection and its own slice of the runtime skin and morph buffers - animating one leaves the other
  alone. `tree == 0` falls back to the scene that owns the players (the starting scene, else the
  newest), and `node.value == 0` to that scene's FIRST player, which is what a single-character game
  that never made a handle needs; ABI 45 and older entries were tree-less and always meant that
  first player. A node that owns no player (no motion in the bound asset, a full skin buffer, or a
  node that is not a placement) is `scene_not_found`.
- `get_animation_state` reads the snapshot of that player: how many clips it holds, which one is
  selected, whether the clock is running, its time, the clip's looping duration, and the playback
  multiplier. `animation_playable_name` names one clip; the view borrows the player's storage and
  stays valid until the player is rebuilt (a scene replacement drops it).
- `select_animation`, `set_animation_playing`, `set_animation_speed`, and `set_animation_time` are
  the whole command surface. They only QUEUE work for the frame thread, which applies it between
  `pace_and_acquire()` and the recording, so a successful call means "accepted", and the snapshot
  shows the applied result one frame later. The players are built by the host at bind time, one per
  placement whose asset manifest names a motion file; managed code never samples a clip, writes a
  skin matrix, or uploads a morph delta. Until such an asset is bound every entry reports
  `scene_not_found`; an out-of-range clip index is `invalid_argument`, as is a negative or
  non-finite speed (the host clamps 0..16) or a non-finite time. `set_animation_time` scrubs to a
  time and pauses, so a GUI drag does not fight the advancing clock; a time outside the clip is
  clamped.
- `node_child_count` and `node_child` walk the graph without holding a pointer: a null `node_handle`
  names the tree's ROOT LIST, so one handle reaches every node. An out-of-range index is
  `invalid_argument`; a stale handle is `invalid_node`. The count and the index are taken against the
  same frame, so a scene the game mutates from another callback is not observed mid-walk - a display
  list builds from a snapshot it takes itself.
- `node_name` returns the name `create_node` was given. The bytes stay owned by the node, so the view
  borrows until that node is renamed or destroyed; the C# wrapper copies before returning. The root
  list has no name and answers `invalid_argument`.
- `set_node_name` renames a node in place. The name is capped at 256 UTF-8 bytes; an empty name, one
  that carries a NUL, or one longer than the cap is `invalid_argument` and the old name stays. Names
  are not unique - `create_node` never enforced that either - so a rename can leave two nodes sharing
  one name, and the engine's own name lookup answers the first match in depth-first order. Renaming
  only assigns the node's own string and the engine keeps no name index, so nothing else needs
  refreshing; a `utf8_view` `node_name` returned before the rename borrows the old string and is
  invalid afterwards (`try_get_name` copies, so the C# string survives).
- `set_scene_aspect` tells the renderer the shape of the rectangle the game shows the scene in. The
  render keeps covering the whole window - only the projection changes, so a game that draws the
  window image into a document viewport (`deren://scene` in an RmlUi `<img>`) gets correct geometry
  instead of a stretched world. A finite aspect greater than zero sets it, `0` restores the
  presentation extent's aspect, and anything else is `invalid_argument`; the value applies from the
  next frame and `project_point`/`screen_ray` answer in the same projection. Optional: a host that
  predates v41 answers `module_unavailable`.
- The five window entries (`window_minimize`, `window_toggle_maximize`, `window_is_maximized`,
  `window_close`, `window_begin_drag`) let a project that sets `[render] borderless_window` draw its
  own caption. The host forwards each to the running window, so the UI asks for the same action the
  system title bar would perform instead of faking it: minimise and maximise/restore go through the
  window manager, close only sets the window's close request (the app still decides whether the run
  ends), and `is_maximized` writes `1`/`0` so the caption glyph can follow the state. They are
  capability queries as much as actions: an offscreen capture has no window and every entry answers
  `module_unavailable`, which is why the C# wrappers return `false` instead of pretending. A null
  `maximized` pointer is `invalid_argument`. `window_begin_drag` blocks until the pointer button is
  released, because the system owns the move loop; the frame rendered before the press stays on
  screen. Optional like the entries before them: a host that predates v43 answers
  `module_unavailable`.
- `get_node_flags`/`set_node_flags` are 32 opaque bits per node. Nothing in the renderer reads them:
  they are storage the game can use for its own marking (layers, selection, gameplay tags) that
  survives the graph rebuild a scene replacement performs. `set_node_flags` writes
  `(current & ~mask) | (flags & mask)`, so a read-modify-write needs one call, not two.
- `reparent_node` moves a subtree, root list included, without destroying it: node ids and every
  component stay alive, because the world transform is derived on demand rather than cached. A move
  onto itself, under its own descendant, or onto a node of another tree is `invalid_argument`, as is a
  target with a collapsed transform. `keep_transform` makes the engine recompute the local transform
  from the new parent, so regrouping a scene moves nothing on screen. The world transform itself is
  not observable through the ABI, so `keep_transform` is applied to the pose the managed side reads
  back (`try_get_transform`).
- `viewport_size` is the RENDER extent, the resolution the shading passes ran at, not the window
  extent once the render scale is not 1. `project_point` and `screen_ray` are stated in those same
  pixels and use the jitter-free projection, so a world point maps to one pixel on every TAA frame.
  `project_point` writes `{pixel x, pixel y, view depth}` where the depth is positive in front of the
  camera and negative behind it; the point is projected either way. `screen_ray` writes the camera
  position and a unit direction. Both describe the camera the frame rendered with, which for a
  radiance capture is the capture camera, not the orbit camera.
- `query_counters` describes the last submitted frame: the render extent, the presented extent, the
  number of intervals in the GPU timing table, and whether the backend timestamps at all.
  `gpu_timing_summary` returns that table as text, one interval per line; the string is borrowed from
  the renderer only until the next frame, so the C# wrapper copies it. An empty table is not an
  error - it means the backend does not timestamp, which `gpu_timings_available` in the counters
  distinguishes from "nothing was submitted yet" (both entries then report `module_unavailable`).

## 4. Panel module table

`get_module` answers one more module, `ui` (2). The table describes a debug panel - a stack of
labelled widgets the host draws into the window - and every entry is optional:

```cpp
struct ui_api {
    script_status(* begin_panel)(utf8_view title, float default_width, float default_height) = nullptr;
    script_status(* end_panel)() = nullptr;
    script_status(* text)(utf8_view value) = nullptr;
    script_status(* checkbox)(utf8_view label, std::uint8_t* value) = nullptr;
    script_status(* slider)(utf8_view label, float* value, float minimum, float maximum) = nullptr;
    script_status(* vec3)(utf8_view label, float* value, float speed) = nullptr;
    script_status(* combo)(utf8_view label, utf8_view const* items, std::uint32_t count,
                           std::int32_t* selected) = nullptr;
    script_status(* button)(utf8_view label, std::uint8_t* pressed) = nullptr;
    script_status(* wants_mouse)(std::uint8_t* value) = nullptr;
};
```

A zero `default_width` or `default_height` leaves that axis to the host's project default
(`[gui] panel_width` / `panel_height`), and a zero project default auto-fits the axis to the
panel's content. The width is what a panel with labels beside its widgets needs; the height
usually follows the rows.

THE WIDGET LIST IS PER FRAME: a panel is `begin_panel`, one call per widget, then `end_panel`, and
the host rebuilds the panel's contents from that description. The host owns the widget pointers
only until the frame it draws ends, so a value the widget edits must outlive the update call -
managed code keeps one unmanaged sixteen-byte cell per control (`deren.ui_value`) instead of a
GC object or a stack local. A button is a one-shot: its press is written into the caller's byte
while the panel is drawn and is readable on the NEXT update.

A label is never empty and a value pointer is never null; `minimum <= maximum`, `speed > 0`, and a
combo carries at most 64 items - anything else is `invalid_argument`. A host without the GUI plugin
still publishes the table, and its entries reject with `module_unavailable` (or report false from
`wants_mouse`), so a game can tell "no panel this session" from "no panel API at all". C# projects
call the `deren.debug_ui` facade and `deren.ui_value`.

## 5. Managed API

Every wrapper that can fail has two forms. The short form returns `bool` and logs the reason; the
same name with a trailing `out script_status status` hands the native answer back, so a game can
tell `asset_not_found` from `module_unavailable` from `invalid_argument` and react instead of
logging. The short form is exactly `=> name(args, out _)`, so the two cannot drift. `script_status`
is public for this reason; a wrapper that rejects its own arguments reports `invalid_argument`, and
a managed exception caught at the boundary is reported as `script_failure`.

```csharp
public sealed class scene_tree : IDisposable {
    public static bool try_create(out scene_tree? tree);
    public bool try_activate();
    public bool destroy();
    public bool try_create_node(node_id parent, string? name, in transform_value local, out node_id node);
    public bool destroy_node(node_id node);
    public bool try_bind_asset(node_id parent, asset_handle asset, in transform_value offset, out node_id root);
    public bool try_set_pipeline(node_id node, string pipeline);
    public bool try_get_transform(node_id node, out transform_value value);
    public bool try_set_transform(node_id node, in transform_value value);
    public bool try_set_visible(node_id node, bool visible);
    // ABI 38: graph read-back. Pass default(node_id) where a node is expected to mean the root list.
    public bool try_get_child_count(node_id node, out uint count);
    public bool try_get_child(node_id node, uint index, out node_id child);
    public bool try_get_name(node_id node, out string? name);
    public bool try_get_flags(node_id node, out uint flags);
    public bool try_set_flags(node_id node, uint flags, uint mask = uint.MaxValue);
    public bool try_reparent(node_id node, node_id parent, bool keep_transform = true);
    // ABI 48: batch removal; children keep the parent, ranges keep the survivors' order.
    public bool destroy_children(node_id parent);
    public bool destroy_children(node_id parent, uint first, uint count);
    public bool destroy_roots(uint first, uint count);
}
```

`asset_manager` is the asset source:

```csharp
string[] asset_manager.list();
bool asset_manager.try_load(string id, out asset_handle asset);
bool asset_manager.release(asset_handle asset);
string[] asset_manager.supported_pipelines(asset_handle asset);
bool asset_manager.try_get_default_pipeline(asset_handle asset, out string? pipeline);
```

The environment is global:

```csharp
bool render_settings.environment.set_hdr(string? path);
```

`path` is a baked `.ibl` or an equirectangular `.hdr`; an empty string restores the procedural
sky. The call queues the change and returns whether the host accepted the path.

The camera the game scripts is one orbit pose, not a handle:

```csharp
public struct orbit_camera {
    public float yaw_degrees;
    public float pitch_degrees;
    public float distance;
    public vector_3 target;
    public bool try_apply();
    public bool try_apply(out script_status status);
    public static bool try_get(out orbit_camera value);
    public static bool try_get(out orbit_camera value, out script_status status);
}
```

`orbit_camera` mirrors the native `camera_state` field for field; `try_apply` calls
`scene_api.assign_camera` (the table's `set_camera`) and `try_get` calls `scene_api.query_camera`
(the table's `get_camera`). Those wrappers answer `module_unavailable` when the table is not bound or
the host leaves the camera slot null. With no active scene both answer `scene_not_found`;
`set_camera` also returns `invalid_argument` for a null pointer and for a pose whose angles,
distance or target are not finite, or whose distance is zero or less - so a default `orbit_camera`
(distance `0`) is refused and a caller states a positive distance. The managed type is
`deren.orbit_camera`; `camera_state` is only the native record name.

Screen space and frame counters are read-only:

```csharp
bool camera_projection.try_get_viewport_size(out uint width, out uint height);
bool camera_projection.try_project_point(float x, float y, float z, out float pixel_x, out float pixel_y,
                              out float depth);
bool camera_projection.try_screen_ray(float pixel_x, float pixel_y, out vector_3 origin, out vector_3 direction);
bool camera_projection.try_set_aspect(float aspect);

bool frame_diagnostics.try_get_counters(out frame_diagnostics.frame_counters counters);
string? frame_diagnostics.gpu_timing_text();
```

`camera_projection` answers in render pixels and uses the jitter-free projection; `depth` is positive in front
of the camera. `try_set_aspect` names the shape of the rectangle the game shows the scene in (0 follows the
window again); `frame_diagnostics.frame_counters` carries the render extent, the presented extent, the GPU
timing interval count and whether timing is available; `gpu_timing_text` copies the renderer's table
into a managed string rather than handing out the borrowed view.

The character animation player is per placement, and the game only drives it; every entry takes
the placement's `node_id`, and a default handle addresses the scene's first player:

```csharp
bool animation_player.try_get_info(node_id node, out animation_player.animation_info value);
                                                    // available, clip_count, current_clip,
                                                    // has_active, playing, time, duration, speed
string[] animation_player.get_clip_names(node_id node);
bool animation_player.try_get_clip_name(node_id node, int index, out string? name);
bool animation_player.try_play(node_id node);
bool animation_player.try_pause(node_id node);
bool animation_player.try_select(node_id node, int index);
bool animation_player.try_set_speed(node_id node, float speed);
bool animation_player.try_seek(node_id node, float seconds);     // scrub and pause
```

Each of those also has a no-`node` overload that addresses the scene's first player, so a
single-character game that holds no handle writes `animation_player.try_select(0)`. Passing a handle
that owns no player (a node that is not a placement, an asset with no motion, an asset the skin
buffer had no room for) fails with `script_status.scene_not_found`.

**Legacy script-node limitation.** A non-default Animation Player node call needs a node context
with a real managed `scene_tree` handle. Old-style scripts that have only a Native Script Scene ID
and no managed tree (`owner.nodes` is null) cannot address the player by their node handles: those
calls fail with `script_status.invalid_argument` before the animation callback is reached. Use the
no-`node` overload for the default scene player, or attach the script to a managed document tree.
Default node calls remain valid; detached contexts, destroyed-tree contexts, wrong threads and
non-blocking threads are refused before any native animation callback (with `invalid_node`,
`invalid_argument`, `script_failure` and `module_unavailable` respectively).

The post-processing knobs are global too:

```csharp
bool render_settings.post.set_exposure(float exposure);
bool render_settings.post.set_tone_mapping(int mode);
bool render_settings.environment.set_environment(float rotation_degrees, float strength, int background,
                                         float color_r, float color_g, float color_b, float blur);
bool render_settings.lighting.set_sun_intensity(float scale);
bool render_settings.post.set_bloom(float intensity, float threshold);
bool render_settings.post.set_fxaa(bool enabled, float subpixel = 0.75f, float edge_threshold = 0.166f);
bool render_settings.post.set_taa(bool enabled, float blend_static = 0.9f, float blend_min = 0.5f);
bool render_settings.post.set_ssao(bool enabled, float radius = 0.5f, float intensity = 1.0f, uint samples = 8);
bool render_settings.post.set_gbuffer_debug(bool enabled);
```

Each call returns whether the host accepted the value; a rejected call leaves the previous state
and logs `Game: ... rejected (status)` through the bridge.

The same runtime controls are now also organized as domains on the existing `deren.render_settings`
type, together with the optional renderer feature lanes:

```csharp
bool render_settings.post.set_bloom(float intensity, float threshold);
bool render_settings.visibility_buffer.set(bool enabled);
bool render_settings.subtilis.set(bool enabled);
bool render_settings.subtilis.set_error_px(float value);
bool render_settings.software_raster.set(bool enabled);
bool render_settings.ray_tracing.set_shadows(bool enabled);
bool render_settings.ray_tracing.set_reflections(bool enabled);
bool render_settings.ray_tracing.set_reflection_samples(uint samples);
bool render_settings.fsr.set(bool easu);

bool render_settings.subtilis.try_get_status(out feature_status status);
bool render_settings.ray_tracing.try_get_status(out ray_tracing_status status);
```

The old top-level C# entry points were removed; `render_settings` is the only public surface. The full list is the
existing post-processing knobs plus visibility buffer, subtilis, software raster and the
run-time-safe ray-tracing controls, plus the upscaler filter (true = FSR 1 EASU, false = linear; the
render scale itself remains a startup creation parameter); the `out script_status` overloads follow
the usual paired shape.
`feature_status` carries `requested` and `available`; `ray_tracing_status` carries those two records
for shadows and reflections.

The lighting knobs use the same pattern:

```csharp
bool render_settings.lighting.set_sun_direction(vector_3 to_sun);
bool render_settings.lighting.set_area_light(vector_3 centre, float half, bool irradiance, vector_3 axis,
                                 float penumbra = 0.0f);
bool render_settings.lighting.clear_area_light();
bool render_settings.lighting.set_clustered_lights(bool enabled);
public const int render_settings.lighting.max_point_lights = 128;
bool render_settings.lighting.set_point_lights(point_light[]? lights);
```

`point_light` is the managed authoring record -- position, direction, colour, intensity, range, the
spot flag, cone half angles in DEGREES, and the toon stages' `npr_mode` / `npr_data`. The wrapper
converts the angles to the cosines the light UBO stores, so a rig only ever states what the picture
needs. `light_rig.try_load(path)` reads a `[[light]]` TOML file plus its `[rig]` staging
(`up_axis`, `offset`) and pushes the whole set; `light_rig.try_load_project_rig()` finds
`toon-light-rig.toml` in the project directory.

The head frame follows the same split: the loader measures, the project decides.

```csharp
bool head_basis.try_publish(asset_handle asset, uint character_index = 0);
public const uint head_basis.max_characters = 16;
```

`try_publish` reads the asset's measured face frame, converts it to the world basis the shader
wants (`up = cross(right, front)`), and publishes it for that character slot. When the measurement
carried a head position it also sends the centre, so the shader's head-sphere term has a real
origin; when it did not, the `has_center` flag stays 0 and that term is switched off rather than
measured from the world origin.

`head_basis` is declared in namespace `deren.scripting` (as are `host_logger` and `frame_scheduler`),
not in `deren` like the scene types around it, so a project needs `using deren.scripting;` to name
it. `head_basis_desc` and `scene_api.set_head_basis` are the wire side of the same feature.

The toon light rig is the character stage's ten-lane value block, editable at runtime:

```csharp
public sealed class toon_rig {
    public float day_strength;              // 0 = the head light carries the character, 1 = full sun
    public float head_light_day0, head_light_day1;
    public vector_3 head_light_colour;
    public int emotion_type;                // 0..3, clamped by the host
    public int shadow_softness;             // 0..4, rounded then clamped
    public bool hair_masked_highlights, face_angular_sdf;
    // ... plus the remaining lanes, each named after the configuration key it feeds
    public bool try_apply();
    public bool try_apply(out script_status status);
    public static bool try_current(out toon_rig rig);
    public static bool try_current(out toon_rig rig, out script_status status);
}
```

`try_current` answers what the next frame will render with - a queued request if one is pending,
otherwise the rig the last frame used - so a game changes one lane and keeps the rest. `try_apply`
queues the whole block; the host publishes it between frames (the same pending-write pattern as the
environment switch), so the frame the game is scripting keeps the old rig. A non-finite lane or a
non-zero reserved lane is rejected with `invalid_argument` and leaves the queued value untouched; the
day strength, emotion index and shadow softness are clamped/normalised to their documented ranges
instead.

The reflection probe is driven entirely from managed code; the host only installs the camera and
performs the readback:

```csharp
public static unsafe class reflect_probe {
    public const uint min_size = 16;
    public const uint max_size = 512;
    public static bool try_install(vector_3 position, uint face, float near_plane = 0.05f,
                                   float far_plane = 100.0f);
    public static bool clear();
    public static bool try_request();
    public static bool try_read(uint size, float[] pixels);
    public static bool reset_history();
    public static bool try_write(string path, uint size, float[] cube);
}

public sealed class reflect_probe_session {
    public reflect_probe_session(vector_3 position, uint size, string path,
                                 float near_plane = 0.05f, float far_plane = 100.0f);
    public string? failure { get; }
    public bool complete { get; }
    public bool active { get; }
    public uint faces_collected { get; }
    public bool begin();
    public bool step();   // one call per frame
}
```

The session owns the six-face cadence (a face settles for eight frames, its radiance is armed for the
ninth, and the readback is collected on the tenth), so a project only calls `step()` in its frame
callback and reacts to `failure`/`complete`.

Frame pacing and the two render switches:

```csharp
bool render_settings.frame.set_max_fps(double fps);          // 0 = uncapped
bool render_settings.post.set_toon_shading(float steps, float softness = 0.15f);
bool render_settings.lighting.set_shadow_enabled(bool enabled);
```

Per-object materials hang off the tree that owns the node:

```csharp
bool scene_tree.try_set_material_override(node_id node, in material_override value, bool enabled = true);
material_override material_override.imported;   // tint 1,1,1, scales 1, lit, lane 0
```

`material_override` states what the object needs: `tint`, the three scales, `environment_slot`
(0..3), and `unlit`. The wrapper writes the `enabled` flag alongside the factors so a subtree can be
restored to its imported materials without discarding what the game authored.

A loaded handle owns one decoded and resolved source model. Binding imports that source into the
target tree; the handle can be released after binding. Releasing it does not invalidate bound
nodes. The asset is selected by library id, so a managed project does not need a matching
`[[scene.objects]]` entry.

### Input

```csharp
public static class input_events {
    public static bool try_set_callback(Action<input_event>? value);
    public static bool try_set_callback(Action<input_event>? value, out script_status status);
    public static bool active { get; }
}

public readonly struct input_event {
    public input_event(input_type type, int button, bool down, int key, float x, float y,
                       float dx, float dy, float wheel, uint codepoint);
    public input_type type { get; }   // mouse_move, mouse_button, scroll, key, character, focus_lost
    public int button { get; }        // mouse_button: 0 left, 1 right, 2 middle
    public bool down { get; }         // mouse_button and key
    public int key { get; }           // key: a GLFW code
    public float x { get; }           // pointer events: the cursor in window pixels
    public float y { get; }
    public float dx { get; }          // mouse_move: movement since the previous event
    public float dy { get; }
    public float wheel { get; }       // scroll: positive is up/away
    public uint codepoint { get; }    // character: one Unicode scalar
}

public static class key_code { /* escape = 256, enter = 257, space = 32, a = 65, ... */ }

public static class input_state {
    public static bool is_down(string action);
    public static bool was_pressed(string action);
    public static bool was_released(string action);
}
```

`input_events` wraps `native_api.set_input_event_callback`: one handler for the whole window, and
`null` removes it. `try_set_callback` returns false only when the host publishes no input entry at
all (an older host, `module_unavailable`), never because there is no window. An exception the
handler throws is caught at the boundary and logged as `Game: input handler threw: <message>`, so it
never unwinds into the host; `active` reports whether a handler is installed.

`key_code` names the GLFW key codes the host forwards so a game does not hard-code numbers:
`escape` 256, `enter` 257, `tab` 258, `backspace` 259, `space` 32, the four arrows (`left` 263,
`right` 262, `up` 265, `down` 264), the letter keys the demo binds (`a` 65, `d` 68, `e` 69, `f` 70,
`q` 81, `r` 82, `s` 83, `w` 87), and the left shift/control/alt trio (340, 341, 342). Any other
code still arrives as its raw value in `input_event.key`.

`input_state` reads the frame's named-action bytes rather than the event stream. `frame_info.input`
holds one flag byte per action declared under `[input.actions]` in the project file, in declaration
order, and `input_count` is how many there are; the bits are 1 down, 2 pressed this frame, and 4
released this frame. The name-to-index map is the project's own: `input_state.begin_frame(map, bytes)`
is internal to scripts_base (reachable through `InternalsVisibleTo("Game")`) and is what the
project's `update` calls once per frame, with `end_frame` when it returns; the sample game
hard-codes the map so its indices match its `deren.toml` order. A query made outside that update
throws `InvalidOperationException`, and one for a name the map does not hold throws
`ArgumentException`, because a silent `false` would hide a typo in an action name.

### Frame events

The render loop reports two boundaries and waits for each one to be answered:

- `before_frame` fires once the frame is certain to be drawn: after pacing and after every skip
  path, before `begin_recording`. The camera UBO is already written at that point, so a task that
  moves the camera shows the move one frame later.
- `after_frame` fires after the frame was presented.

Both are plain `void` callbacks on `managed_api`. The host waits on a condition variable for
`native_api.notify_rendering`, so managed code must call it exactly once per boundary, including
when a task throws. The callback itself only posts the order to the dispatcher, so it returns at
once and the host's wait ends when the dispatcher answers. A boundary that is never answered costs
one timeout and one error line, and the host stops instead of hanging.

Since v35 the wait is settable through `native_api.set_frame_boundary_timeout`: the default is 5000
ms, `0` waits without a deadline (what a debugger breakpoint or a deliberately long blocking task
needs), and anything above 600000 is `invalid_argument` rather than a value that would turn a stuck
boundary into an apparently frozen process. The C# entry is
`frame_scheduler.set_boundary_timeout_ms(uint)`, which reports `module_unavailable` on a host older
than v35.

Managed code answers from a dispatcher thread, not from the caller and not from the task that runs
the callables. The signal only hands the boundary over; then:

1. the dispatcher takes one snapshot of that boundary's queues and hands the blocking half to the
   blocking executor, waiting until that batch is done;
2. it waits for the previous frame's non-blocking batch, so two non-blocking batches never overlap;
3. it hands this frame's non-blocking batch to the non-blocking executor without waiting for it;
4. it calls `notify_rendering`, and only then does the render thread continue.

The queues are one per (boundary x once/repeat x blocking/non-blocking) combination, eight in all.
A once task is removed when its snapshot is taken; a repeat task stays registered until `cancel`.
Each executor runs one batch at a time in registration order; a task registered while a batch runs
starts at the following boundary, never recursively. Because step 2 has to finish before step 4, a
non-blocking task that is still running when the next boundary arrives delays that boundary's
answer: keep non-blocking tasks shorter than a frame.

```csharp
public static bool do_before_frame_once(Action action, bool is_blocking = true);
public static bool do_after_frame_once(Action action, bool is_blocking = true);
public static ulong do_before_frame_repeat(Action action, bool is_blocking = true);
public static ulong do_after_frame_repeat(Action action, bool is_blocking = true);
public static ulong do_before_counted_frame_repeat(ulong frame_count, Action action, bool is_blocking = true);
public static ulong do_after_counted_frame_repeat(ulong frame_count, Action action, bool is_blocking = true);
public static bool cancel(ulong handle);
public static bool set_boundary_timeout_ms(uint milliseconds);
```

- A once task has no handle and runs at the next matching boundary; a repeat task returns the
  handle `cancel` takes (0 = refused).
- A counted task is a repeat wrapped in a counter: it runs on every `frame_count`-th matching
  boundary, counting from registration.
- Registration is thread-safe. `cancel` never interrupts a task that has already started, because
  the running batch no longer references the registry.
- Registered after the host's `stop` has run, nothing runs: the once forms return `false` and the
  repeat forms return 0, because the threads they would use are gone. A task registered while a
  batch is draining waits for the next boundary of its kind: the running batch is a snapshot.
- `is_blocking: true` (the default) means the host waits: the dispatcher runs the batch on the
  blocking executor before it answers. `is_blocking: false` means the batch goes to the non-blocking
  executor and the answer does not wait for it to finish.
- A method call made from a non-blocking task would race the record pass, so the wrappers refuse
  it: on that thread every entry reports `module_unavailable` and the executor logs one line with
  the number of refusals. A non-blocking task is therefore for pure work and for calls that are
  already thread-safe; anything that touches the scene belongs in a blocking task.
- `deren.frame_scheduler.do_after_frame` stays as the one-shot convenience hook and forwards to
  the after-frame path.

### Diagnostics

`deren.scripting.host_logger` is the one place managed code writes outward. Neither call throws, so it
is safe inside error handling and inside `finally`:

```csharp
bool host_logger.write(string message);                       // false when the host is gone
void host_logger.panic(string message,
                  [CallerFilePath] string file = "",     // filled in by the compiler
                  [CallerLineNumber] int line = 0);
```

`panic` reports a fault the game cannot recover from and terminates the process, the same way C++
`deren::utility::panic` does. The report goes to the same `deren-crash.log` and has the same shape,
so one decoder reads both:

```
deren panic (managed): <message>
source: <managed file>:<line> in managed code
managed call stack:
   at <frames, with file and line>
native stack:
deren raw stack v1 ...
call stack:
deren::utility::panic_managed@deren.utility.shared(...)
C:/.../shared_utility.cpp:522:28
```

An exception nobody catches takes the same path: `managed_bootstrap` hooks
`AppDomain.UnhandledException`, so the report names the exception, its throw site and its stack
instead of the process dying without a record. Exceptions thrown inside a frame callback are the
exception: the dispatcher catches them, logs the message and cancels that task, because a
recoverable frame must not take the process down.

The host side never returns from `native_api.panic`: it writes the report and calls
`std::terminate`. A host that answers `success` has taken over the report, which is what the test
host does so it can assert the message, the managed location and the stack crossed the boundary.
A host that answers anything else (or publishes no entry at all, i.e. older than v37) makes the
managed side write the same report to stderr and then call `Environment.FailFast`, so the fault is
never silent.

### Scripts

`script_base` is the base class a project instantiates; the host never creates one or calls its
hooks. Binding is internal - `attach(ulong scene_id, node_handle)` stores the id, the node and the
managed thread, and `detach` clears the node and the id - and only `InternalsVisibleTo("Game")`
lets a project reach it; the editor assembly is named `Game` too, which is how its play mode binds
behaviours.

```csharp
public abstract class script_base {
    protected scene_access scene { get; }
    protected node_id self { get; }
    protected transform_value transform { get; set; }
    public virtual void on_create();
    public virtual void on_update(float delta_time);
    public virtual void on_destroy();
}
```

The three hooks are empty and virtual; the project decides when they run. The editor's play mode
attaches a script (with the live scene id) and then calls `on_create`, and calls `on_destroy` when
it detaches; the sample game attaches with scene id `0`, calls `on_update` for each attached script
from its `update`, and calls `on_destroy` on shutdown - it never calls `on_create`. `self` is the
node the script is attached to; `scene` is that node's tree (`try_spawn`, `try_despawn`);
`transform` reads and writes `self`'s local transform and throws `InvalidOperationException` when
the native call fails.

Every `scene_access` entry calls `owner.ensure_bound()` before it reaches the table, and a `node_id`
taken from a script's `self` carries that script and does the same; `ensure_bound` throws
`InvalidOperationException` unless the script is attached (`node.value != 0`) and the call arrives
on the managed thread that ran `attach`. A `node_id` obtained from `scene_tree` has no owner, so its
calls answer `invalid_node` instead of throwing, and a default `scene_access`/`node_id` reports
`invalid_argument`/`invalid_node` rather than reaching the host.

## 6. Project entry

```csharp
internal unsafe interface game_entry {
    script_status preinit(startup_options* options, int argc, byte** argv);
    script_status initialize(native_api* api, managed_api* scripts);
}
```

The interface is internal to `scripts_base`; `InternalsVisibleTo("Game")` grants the project
assembly access. The project defines exactly one concrete type with a parameterless constructor.
`preinit` parses the original process command line and fills `startup_options` (capture frames,
windowed mode, initial orbit camera, target, and frame-indexed sweeps); it runs before the
renderer exists. `initialize` builds the scene and must register both callbacks before returning
success. If either phase fails, the host reports the returned status and does not run a scene.

### Project files

`deren.toml` sits next to the project assembly. The managed bootstrap already knows that
directory, so it reads the manifest and the scene file it names (`[project] main_scene`) itself,
before `preinit`, and exposes the parsed `[lighting]` table (plus the calibration file named by
`[lighting] profile`) as `deren.project_config.lighting` and the `[render]` runtime knobs as
`deren.project_config.render`. Once the scene API is bound, and before `game_entry.initialize`,
the bootstrap applies both as the framework baseline: the environment/background settings, the
sun direction and intensity, the derived square area light, and the look knobs the native host
used to set once at startup (exposure, tone mapping, bloom, FXAA, TAA, SSAO, the G-buffer debug
view, and clustered light culling). The project's own `initialize` and frames can still move all
of it through the runtime setters.

The split is by consumer: the `[render]` keys that describe the window or the frame's sizing
(window size/title, vsync, `render_scale`, `upscale`, ...), the shadow cascade/map sizing, the
GPU-driven paths (`rt_*`, `visibility_buffer`, `subtilis`, `software_raster`), and the
`unlit`/`character_forward`/`game_toon` stage selection stay native - they must exist before the
project's scripts run or are device/engine features rather than per-frame knobs. The G-buffer
channel (`gbuffer_channel`) is the one debug sub-parameter still applied natively.

The native host keeps its own parse of the keys it consumes and never receives this structure:
the two readers agree on the file format, not through the ABI.

`managed_api.stop` is program-wide, not per tree. It runs script `on_destroy` in reverse attach
order, detaches the active tree, and destroys it. A failed shutdown returns `script_failure`.

## 7. Error model

- `module_unavailable`: the native host does not publish the scene module.
- `module_invalid`: the table is missing a required pointer.
- `asset_not_found`: the library id or enumeration index is absent.
- `asset_invalid`: the asset handle is stale or zero.
- `scene_not_found`: the tree id is stale or foreign.
- `invalid_node`: the node handle is stale or belongs to another tree.
- `invalid_argument`: an argument is malformed, such as a pipeline name the asset does not declare
  or a post-processing/lighting value outside the renderer's documented range.
- `spawn_unavailable`: the current host has no native spawn slots; managed projects spawn by
  creating nodes and binding assets themselves.

Status values are returned through the ABI; no exception crosses the native boundary.

## 8. Layout and versioning

- One global `managed_abi_version`, currently 48. ABI 44 adds the vertical field of view to the orbit camera pose. A zero FOV on a camera setter keeps the active lens. ABI 45 publishes the capsule collision kernel as optional module id 9 (`collision`) and lists its five payload records in `abi_layout`; the core table is unchanged. ABI 46 addresses the character animation player by the scene tree and the placement node, so the seven animation entries of `scene_api` each gained a leading `(uint64 tree, node_handle node)`; the core table's layout is otherwise unchanged, and a `0` tree / `0` node still means the scene's first player. ABI 47 adds `startup_options.check_project` and a reserved word that keeps the record layout stable. ABI 48 appends `cross_fade_animation`, `destroy_children`, `destroy_children_range` and `destroy_roots` to the scene module table; the C# wrappers are `animation_player.try_cross_fade`, `scene_tree.destroy_children` and `scene_tree.destroy_roots`, and no payload record changed.
- No `context` parameter and no per-module version.
- One version means one exact layout, and since v33 the layout is checked as well: the host
  publishes `{type, sizeof}` for every struct both sides share through `native_api.abi_layout`,
  and reports each module table's size through `get_module`'s `byte_size`. The managed bootstrap
  compares all of it against its own mirrors before it binds and refuses to start on a mismatch,
  so a field added, removed, or reordered without a version bump fails loudly instead of calling
  through a signature the callee does not have. `camera_state` is the one shared record without a
  `abi_layout` entry (section 2): its size is guarded only by the native `static_assert`, so a
  change to it belongs with a version bump and a matching change to `orbit_camera`.
- A field addition, removal, reorder, or signature change bumps the global version.
- A new optional MODULE id does not bump the version: it is discovered through
  `get_module` and size-checked like the others, so a host that does not publish it leaves an
  older game running with `module_unavailable` instead of an ABI mismatch.
- A new optional ENTRY appended to an existing module table bumps the version when the table's
  payload structs change too: ABI 42 appended the rml rect/style entries and grew
  `rml_ui_event`, so that payload is listed in `abi_layout` (`abi_type::rml_ui_event`). A managed
  build from before ABI 42 refuses any table because the version check already failed, and the
  payload entry makes a silently resized event record a startup failure instead of a bad read.
- The managed bootstrap compares the ABI version before it loads the project assembly and
  returns `abi_mismatch` on any difference; `configure_from_engine` runs before `initialize_from_engine`.

## 9. Version history

- v5 introduced the core table plus typed module resolver.
- v7 replaced positional update arguments with `frame_info`.
- v12 added the host main tree and native spawn slots.
- v13 moved the project assembly path into `initialize_from_engine`.
- v14 added the `scene_builder` startup path and output-node buffer.
- v15 removed the host main tree, `open_main_scene`, `is_main`, `try_open_main`, `own_scene`,
  and `use_builder`; C# built and activated a standalone tree.
- v16 removed `start_scene`, `update_scene`, `stop_scene`, `scene_builder`, object counts,
  bindings, and descriptor structures. `initialize_from_engine` now calls the project
  `game_entry` directly; the project builds, activates, and binds its scene and registers
  `update`/`stop` itself. `deactivate_scene` was added for orderly shutdown.
- v17 routed the orbit camera through `scene_api`; v18 forwarded raw `argc`/`argv` per project.
- v19 split the project entry into `preinit` (before the renderer) and `initialize` (after it),
  added `startup_options`, and moved the managed host load ahead of window creation.
- v20 added the after-frame signal. The host only emits `frame_signal::after_frame`; managed code
  owns and dispatches its `do_after_frame` queue, including exception handling and shutdown.
- v21 added `native_api.request_screenshot` and the C# `deren.screenshot.try_request()` entry.
- v22 added `scene_api.set_global_environment_hdr` and the C# `deren.global_environment.try_set_hdr`
  entry: managed code names the global environment, and the host prepares and uploads it between
  frames.
- v23 added the per-asset pipeline contract: `asset.toml` declares `default_pipeline` /
  `pipelines`, `bind_asset` applies the declared default, and `scene_api` gained
  `asset_pipeline_count`, `asset_pipeline`, `asset_default_pipeline`, and `set_pipeline` with the
  C# `asset_manager.supported_pipelines`, `asset_manager.try_get_default_pipeline`, and
  `scene_tree.try_set_pipeline` entries.
- v24 added the runtime post-processing/environment contract: `scene_api` gained `set_exposure`,
  `set_tone_mapping`, `set_environment`, `set_sun_intensity`, `set_bloom`, `set_fxaa`, `set_taa`,
  `set_ssao`, and `set_gbuffer_debug`, with the C# `deren.post_processing.try_set_*` entries. The
  `[render]`/`[lighting]` settings are now startup defaults the game may move between frames.
- v25 added the runtime lighting contract: `scene_api` gained `set_sun_direction`, `set_area_light`,
  and `set_clustered_lights`, with the C# `deren.lighting.try_set_*` entries. The `[lighting]` sun
  direction, area emitter, and clustered switch are now runtime state.
- v26 added the punctual light rig: `scene_api` gained `set_point_lights` with the
  `point_light_desc` record, and C# gained `deren.lighting.try_set_point_lights` plus
  `deren.light_rig` for a `toon-light-rig.toml` project file. A rig is data the project pushes; the
  engine only receives the records and applies them to its punctual set.
- v27 added per-object materials: `scene_api` gained `set_material_override` with the
  `material_override_desc` record, and C# gained `scene_tree.try_set_material_override` plus the
  `deren.material_override` factors. The host clones the imported material once per leaf and rebuilds
  that clone from the factors, so an object's tint, roughness, unlit path, or environment lane is
  runtime state rather than an import-time decision.
- v28 added frame pacing and two render switches: `scene_api` gained `set_max_fps`, `set_toon_shading`,
  and `set_shadow_enabled`, with the C# `frame_scheduler.try_set_max_fps`,
  `post_processing.try_set_toon_shading`, and `lighting.try_set_shadow_enabled` entries. The
  `[render] max_fps` key now has its consumer again, and the toon band count and cast shadows are
  runtime state rather than startup-only settings.
- v29 added the face frame and the per-character head basis: `scene_api` gained
  `asset_face_frame` (the loader's measurement of where the painted face looks) and
  `set_head_basis` (the world frame one character slot is shaded against), with the C# entries
  `head_basis.try_publish`. The measurement, the fallback to the glTF basis, and the placement are
  the managed side's business; the loader only reports what it measured, and the runtime only stores
  the frame it is handed. A slot that is never published keeps the glTF basis rather than a zero
  frame, so a project that ignores the feature cannot produce NaNs.
- v31 added the managed debug panel and the window's event stream: `get_module` answers the `ui`
  module with `ui_api` (nine panel verbs), `native_api` gained `set_input_event_callback` for the
  raw `input_event` stream, and the C# side gained the `deren.ui` / `deren.ui_value` /
  `deren.input_events` entries. The GUI plugin's own ABI moved to 7 for `panel::add_button`, which
  is what makes a press reportable at all.
- v30 added the offscreen reflection-probe capture: `scene_api` gained `set_capture_camera`,
  `request_radiance_capture`, `acquire_radiance_image`, `reset_temporal_history`, and
  `write_radiance_cube`, with the C# `reflect_probe` / `reflect_probe_session` entries. The six-face
  loop, its frame cadence, the probe placement, and the output path are the managed side's business;
  the host installs the camera, runs the readback pass, and hands back the canonicalized face. The
  capture is taken at the render extent, so a probe needs a square window at the probe size, and the
  readback alpha is normalized to 1 by the engine's own face canonicalization instead of being
  trusted from the copy.
- v32 made the environment entry slot-aware: `set_global_environment_hdr(utf8_view path)` became
  `set_environment_hdr(utf8_view path, uint32 slot)`, and the C# side gained
  `global_environment.try_set_slot_hdr(int slot, string? path)` beside `try_set_hdr` (which is slot
  0). Slots 1..15 are the per-material lanes the engine already sampled - a material record carries
  the slot in its flags bits 10..13 and the shaders pick `custom_env_cube + slot - 1` out of the
  heap - so this closes the last gap: before it, nothing could load an environment into those
  slots, and every material had to sample the scene-wide one. A custom slot uploads only the
  environment pair (slot 0's BRDF LUT is shared), an out-of-range slot is `invalid_argument`, and a
  decode failure keeps that slot's previous environment.
- v33 added the layout check: `native_api` gained `abi_layout` (one `{type, sizeof}` entry per
  shared struct, in the `abi_type` enum) and `get_module` gained a `byte_size` out-parameter for
  the module table it publishes. The C# side (`Host/abi_manifest.cs`) compares every entry with
  `sizeof` of its mirror and the two module tables with their layout structs, and declines to bind
  on the first disagreement. The version number stays the primary gate; this is the second one,
  for the case where a field changes without the bump that was supposed to accompany it.
- v34 replaced the payload signal with two frame boundaries: `managed_api.signal(uint32)` became
  `void before_frame()` and `void after_frame()`, and `native_api` gained `notify_rendering()`,
  which is what releases the host's wait. `frame_signal` is gone. The host reports the boundary,
  waits on a condition variable and lets the managed side run the batch on its own worker thread;
  the C# entry is `deren.frame_event_processor` with once/repeat/counted registration and
  `cancel`.
- v35 made that wait settable: `native_api.set_frame_boundary_timeout(uint32)` replaces the
  hardcoded 5000 ms, where 0 waits without a deadline and anything above 600000 is
  `invalid_argument`. The C# entry is `frame_scheduler.set_boundary_timeout_ms`. In the same
  change the wrappers started refusing scene calls from a non-blocking batch instead of racing the
  record pass.
- v36 added the character animation player: `scene_api` gained `get_animation_state` over the new
  24-byte `animation_state` record plus `animation_playable_count`, `animation_playable_name`,
  `select_animation`, `set_animation_playing`, `set_animation_speed`, and `set_animation_time`, with
  the C# `deren.animation` entry (`try_get_info`, `try_get_clip_names`, `try_play`/`try_pause`,
  `try_select`, `try_set_speed`, `try_seek`). The host builds one player per scene from the first
  bound asset whose manifest names a `motion` file, samples it between
  `pace_and_acquire()` and the recording, and publishes a per-frame snapshot the queries read;
  commands only queue for that thread, so managed code cannot write a skin matrix mid-frame. A
  second animated asset is reported and left static, and a scene replacement drops the player with
  its clip names.
- v37 gave managed code the same fault path C++ has: `native_api.panic(message, file, line, stack)`
  carries a managed report to the host, which writes it into `deren-crash.log` in the shape the
  existing decoder already reads (`deren panic (managed):`, `source: ... in managed code`,
  `managed call stack:` above the native `deren raw stack v1` and symbolized `call stack:`), and
  then terminates - so a C# fault and a C++ fault produce one kind of record. The C# entry is
  `deren.scripting.logger.panic` (with `[CallerFilePath]`/`[CallerLineNumber]`), and
  `managed_bootstrap` routes `AppDomain.UnhandledException` through it. In the same version `log`
  and `nothrow_log` were folded into one `logger` whose `write` returns `bool` and never throws.
- v38 opened the scene graph for reading and gave a game the frame's own numbers: `scene_api` gained
  `node_child_count`/`node_child` (the graph walked by handle, with a null handle meaning the root
  list), `node_name` (the name a node was created with, borrowed from the node), `get_node_flags` /
  `set_node_flags` (32 opaque bits the renderer never interprets, preserved across a scene rebuild),
  `reparent_node` (move a subtree, root list included, keeping node ids and components alive, with
  `keep_transform` recomputing the local transform so nothing moves on screen), `viewport_size`,
  `project_point` and `screen_ray` (render pixels and the jitter-free projection, with the depth sign
  documented in front of the camera), and `query_counters` / `gpu_timing_summary` (the `{render,
  output}` extent pair, the GPU timing interval count and the timing table as text). The graph
  entries are the engine's own: `scene_node` gained an opaque `flags` word and `scene::reparent_node`
  does the move structurally, because the world transform is derived per frame rather than cached and
  the ECS ids survive a re-parent. The C# entries are `scene_tree.try_get_child_count`/`try_get_child`/
  `try_get_root`/`try_name`/`try_get_flags`/`try_set_flags`/`try_reparent`, `deren.screen`
  (`try_get_viewport_size`, `try_project_point`, `try_screen_ray`) and `deren.diagnostics`
  (`try_get_counters`, `gpu_timing_text`). Every new entry is optional: an older host answers
  `module_unavailable`, and `abi_type::diagnostic_counters` (24 bytes) joined the layout check.
- v39 made the character light rig runtime state: `scene_api` gained `set_toon_rig` and
  `get_toon_rig` over the new 160-byte `toon_rig_desc` (ten float4 lanes, a lane-for-lane mirror of
  `deren::engine::toon_rig`), with the C# `deren.toon_rig` entry (`try_apply`, `try_current`). The
  block used to be published once, before the first frame, because the lane block may not be written
  while a frame is in flight; the host now validates every lane (a non-finite lane or a non-zero
  reserved lane is `invalid_argument`), normalises the day strength, emotion index and shadow
  softness ladder to their documented ranges, and queues the whole block for the frame boundary - so
  the frame the game is scripting keeps the old rig, and `get_toon_rig` answers what the next frame
  will use. `abi_type::toon_rig_desc` (160 bytes) joined the layout check.
- v40 made node names mutable: `scene_api` gained `set_node_name(tree, node, name)`, the C# wrapper
  `scene_tree.try_set_name` (and its `out script_status` twin). It assigns the node's own name string
  in place, so the entry is optional and an older host answers `module_unavailable`. The new name is
  capped at 256 UTF-8 bytes; an empty name, one that carries a NUL byte inside the length, or one over
  the cap is `invalid_argument` and the old name stays, while a stale or foreign handle is
  `invalid_node` and an unknown tree `scene_not_found`. Duplicate names stay allowed (the engine's name
  lookup answers the first depth-first match) and there is no name index to rebuild, so a rename is
  visible to the next lookup immediately; a `utf8_view` returned by `node_name` before the rename
  borrows the old storage and is invalid afterwards.
- v41 made the scene's projection aspect settable: `scene_api` gained `set_scene_aspect(aspect)`, the
  C# wrapper `camera_projection.try_set_aspect` (and its `out script_status` twin). It exists for the
  editor's viewport image: the render keeps covering the window, but the projection is built for the
  aspect of the rectangle the UI stretches that image into, so the world is not squeezed by the
  document layout. Zero restores the presentation extent's aspect, a non-finite or non-positive value
  is `invalid_argument`, and the value applies from the next frame - including to the culling frustum
  and to `project_point`/`screen_ray`. The entry is optional like the ones before it.
- v42 opened the RmlUi document to a laid-out editor: `rml_ui_event` grew by 16 bytes (dp position,
  button, modifiers) and `rml_ui_api` gained `get_element_rect` and `set_element_style` at its tail.
  `poll_event` now also reports pointer feedback - type `3` down, `4` move, `5` up - which the host
  records from the input it already forwards, so a move keeps arriving after the pointer leaves the
  element it pressed: that is what a splitter drag needs, and it is independent of RmlUi's hover
  chain and of any DOM click/change event. The event id is the nearest ancestor with an id, so a
  splitter keeps naming itself once it gains children. Every position and rect is in
  density-independent pixels (the unit documents author in), which the host derives by dividing its
  framebuffer pixels by the document pixel ratio - the same ratio `dp` units are resolved with.
  `get_element_rect` answers the border box of the last layout pass, and an empty id the document
  root, i.e. the viewport; `set_element_style` writes one CSS declaration through RmlUi's own parser
  (`width` with `360dp`, `background-color` with `#4a9eff`), raising no change event. A malformed
  declaration or an empty property is `invalid_argument`, an unknown element `invalid_node`. Both
  entries are optional: a host built before them leaves them null (an incomplete table is still
  `module_invalid`) and the managed wrappers report `module_unavailable` for those calls only.
  `abi_type::rml_ui_event` (28 bytes) joined the layout check, because the table passes that record
  by pointer.
- v43 let a borderless project own its caption: `scene_api` gained five optional entries at its tail
  - `window_minimize()`, `window_toggle_maximize()`, `window_is_maximized(uint8* maximized)`,
  `window_close()` and `window_begin_drag()`. The host binds them to the running window, so a
  `[render] borderless_window` project can draw the minimise/maximise/close buttons and the drag
  strip itself without faking a window action: `window_begin_drag` hands the move loop to the system
  and blocks until the button is released, `window_close` only raises the window's close request, and
  `window_is_maximized` answers the state so the glyph can follow. With no window (an offscreen
  capture) or on a platform without the move loop every entry answers `module_unavailable`; a null
  output pointer is `invalid_argument`. The C# wrapper is `deren.window_control`; the editor uses it
  from its own caption buttons instead of relying on the system title bar.
- v43 also documents what the pointer feedback added in v42 already emitted: types `6` (wheel, the
  scroll amount in `x`) and `7` (cancel, the pointer was lost with no release) are part of the
  `poll_event` contract, so a managed drag can end on a focus loss instead of waiting for a release
  that never comes. No binary change: the host emitted both since v42 and the C# side already
  carried them.
- Module id `5` (`node_bounds`) landed during the ABI 43 work: the picking and framing query the
  editor's viewport needs. `native_module::node_bounds` resolves to a two-entry table and, being a
  new optional module, changes nothing in the core layout or in `managed_abi_version` - see "Node
  bounds module" below.
- v46 made the character animation player per placement: `get_animation_state`, `animation_playable_count`,
  `animation_playable_name`, `select_animation`, `set_animation_playing`, `set_animation_speed` and
  `set_animation_time` each take a leading `(uint64 tree, node_handle node)`, the host keeps one player
  per animated PLACEMENT (its own clip, clock, speed, skin-matrix block and morph region), and a node
  that owns no player answers `scene_not_found`. The tree-less ABI 45 call shape is still reachable by
  passing `0, 0`, which resolves to the scene's first player, so a single-character game needs no
  change; a host that exposes no `scene_api` unchanged, and no record grew.
- v45 published the collision kernel as module id 9 (`collision`): a world of world-space boxes plus
  `sweep_capsule`, `move_capsule` and `find_floor`. The core table is untouched, but the module passes
  five records by pointer, so `collision_box_desc`, `collision_capsule_desc`, `collision_hit_desc`,
  `collision_move_desc` and `collision_floor_desc` joined `abi_layout` and the global version moved
  with them - a resized record must not be read through an older build. The policy around the kernel
  (which boxes a document produces, capsule tuning, substepping, step-up, floor snapping) stays in
  managed code and is not part of this ABI.
- v47 added `startup_options.check_project` and a reserved word that keeps the record layout stable,
  so a project can ask the host to validate its configuration before the renderer is created.
- v48 appended `cross_fade_animation` and three batch-removal entries to `scene_api`:
  `cross_fade_animation(tree, node, index, seconds)` starts a cross-fade to clip `index` over
  `seconds` on the placement's player (C#: `animation_player.try_cross_fade`), `destroy_children(tree, parent)` removes
  every child of a node and keeps the node itself, `destroy_children_range(tree, parent, first, count)`
  removes a child index range keeping the survivors' order, and `destroy_roots(tree, first, count)`
  does the same for the root list. Every removed child or root triggers the same host removal
  notification a single-node removal sends; ranges are validated before any node is touched, and a
  zero count is a successful no-op. The engine gained `scene::destroy_children` (both forms) and
  `scene::destroy_roots`, and C# gained `scene_tree.destroy_children` and `scene_tree.destroy_roots`
  with their `out script_status` twins. No payload record changed.
- Optional module id 12 (`render_settings`) lands in the same managed ABI version. It groups the
  runtime render knobs already exposed by `scene_api` with the visibility buffer, subtilis,
  software-raster and ray-tracing feature lanes; C# exposes them as domains beneath the existing
  `deren.render_settings` type (`render_settings.post.*`, `.visibility_buffer.*`, `.subtilis.*`,
  `.software_raster.*`, `.ray_tracing.*`, `.fsr.*`, `.lighting.*`, `.environment.*`, `.frame.*`),
  and the old top-level entry points were removed. The module is optional and carries only function pointers, so it
  adds no payload record and leaves `managed_abi_version` at 48. The read-only requested/available
  queries also add `deren.engine.runtime` 1.4.0 getters; that module's additive MINOR bump is
  separate from the managed ABI version.
- Optional module id 13 (`node_transform`) lands in the same managed ABI version: parent,
  local matrix, world matrix and world position read queries. It is prefix-compatible, carries
  function pointers only, adds no payload record and leaves `managed_abi_version` at 48.
  Phase 6B-2C.1 appends `set_world_position`, `get_local_position` and `set_local_position`
  as entries 4..6, and Phase 6B-2C.2 appends `get_local_rotation`, `set_local_rotation`,
  `get_world_rotation` and `set_world_rotation` as entries 7..10 (eleven entries, 88 bytes on
  x64). See "Node transform module" above for the table order, layout, fallback and error contract.

## Audio module

Module id 3 is optional. `audio_api` is a table of nine function pointers, resolved
and checked by byte size before any callback is installed. The existing core,
scene and UI layouts and managed ABI version are unchanged. A host without this
module reports `module_unavailable`; a wrong size or missing entry is rejected.

| Entry | Arguments after the implicit function name | Result |
| --- | --- | --- |
| load_buffer | UTF-8 path, output buffer id | Load one shared PCM owner |
| release_buffer | buffer id | Drop the load reference |
| create | buffer id, output audio id | Create stopped audio with an independent cursor |
| create_from_file | UTF-8 path, output audio id | Load and create stopped audio |
| clone | audio id, byte clone_state, output audio id | Share PCM and optionally copy transport/settings |
| release | audio id | Detach sound before releasing PCM ownership |
| command | audio id, command uint, double argument | Control transport/settings |
| query | audio id, query uint, output double | Copy one audio property |
| buffer_query | buffer id, query uint, output double | Copy decoded metadata |

Commands 0..7 are play, pause, stop, seek seconds, volume, pan, pitch and looping.
Audio queries 0..7 are position seconds, duration seconds, is_playing, at_end,
volume, pan, pitch and looping. Buffer queries 0..3 are channels, sample_rate,
frame_count and duration seconds. Looping arguments are exactly zero or one.
Invalid ids report `asset_invalid`, invalid parameters `invalid_argument`,
missing files `asset_not_found`, decode failures `asset_invalid`, and unavailable
audio output or an inactive session `module_unavailable`.

Native `audio_host` serializes registry/control calls. Buffer and audio ids share
one monotonic sequence and are not recycled between sessions. Existing audio
retains shared PCM ownership when its load handle is released. At script stop,
managed callbacks are invalidated and the native registry detaches all remaining
sounds before dropping buffers. Every managed wrapper captures a session epoch,
so an object from an old session cannot control a new session's resource.

C# exposes `deren.audio_buffer` and `deren.audio`, both disposable. Convenience
factories return null on failure; `try_*` overloads additionally return
`script_status`. `audio.load_audio_buffer_from_file` returns a reusable buffer;
`audio.create(buffer)` and `audio.create_from_file(path)` create playback objects.
`clone(false)` starts with defaults at frame zero; `clone(true)` copies settings,
position and running state. `pause` preserves position and `stop` resets it.
`try_set_volume`, `try_set_pan`, `try_set_pitch` and `try_set_looping` report a
rejected setting rather than hiding it in a property setter.

Relative paths resolve against the managed project's directory; UTF-8 paths
cross the wire by value for the duration of the call. Callers serialize control
and disposal on their wrapper. Nonblocking frame workers are refused by the same
host-call guard used by scene APIs. Dispose during game cleanup for prompt
release; host session teardown also cleans abandoned handles. There is no GC
finalizer that calls native code after the host has shut down.

The shared wire primitives live in `deren.scripting.api_types`; audio table
layout lives in `deren.scripting.audio_api`. Neither depends on .NET runtime
loading, so the adapter does not inherit the host implementation's compiler mode.
`test_scripting_audio` covers native id/ownership rules. `managed_host_audio_*`
executes the real C# wrappers and covers Unicode loading, independent clones,
disposal, shutdown invalidation, absent modules, size mismatch and incomplete tables.

## RmlUi document module

Module id 4 is optional. `rml_ui_api` is a table of eight function pointers, resolved and
size-checked before any call. The module id alone does not change the core ABI; ABI 42 grew
`rml_ui_event` and appended two entries, so `managed_abi_version` moved from 41 to 42. A host
without the module answers `module_unavailable`, and a table of the wrong size or one with a
missing base entry is rejected as `module_invalid`. The last two entries stay optional: a host that
leaves them null keeps the first six working and the managed wrappers report `module_unavailable`
for those two calls.

| Entry | Arguments after the implicit function name | Result |
| --- | --- | --- |
| open | UTF-8 markup path, font path, fallback font path, output document id | Load one document |
| close | document id | Close it |
| set_text | document id, element id, UTF-8 text | Replace an element's text |
| set_value | document id, element id, UTF-8 value | Set a form control's value |
| set_visible | document id, element id, byte visible | Toggle an element |
| poll_event | document id, output event record, buffer, capacity | Copy one queued click/change/pointer event |
| get_element_rect | document id, element id, output `element_rect` | An element's laid-out border box |
| set_element_style | document id, element id, CSS property, UTF-8 value | Write one inline declaration |

A document id is nonzero and belongs to the session that opened it; ids are not recycled. The
C# wrapper resolves relative paths against the managed project directory, an empty fallback font
path means "no fallback", and `open` while a document is already open reports `scene_exists`.
Element ids are the document's own ids: an unknown id reports `invalid_node`, while a malformed
path, a string over the 1 MiB cap, or a `visible` byte outside 0/1 is `invalid_argument`.

`poll_event` with a null buffer only peeks: it writes the event's type (`1` click, `2` change,
`3` pointer down, `4` pointer move, `5` pointer up, `6` pointer wheel, `7` pointer cancel), id
length, value length and - for pointer events - the position, button and modifiers into the record
and leaves the queue alone; a null
buffer with a non-zero capacity is `invalid_argument`. With a non-null buffer it copies the id then
the value (UTF-8, no terminators) and consumes exactly one event; a buffer that cannot hold both
leaves the event queued and reports `invalid_argument`. An empty queue returns `success` with a
zero type. DOM click/change events are delivered before the pointer events recorded in the same
input, and pointer events carry no value, so their value length is zero.

Pointer feedback is the host's record of the mouse input it already forwards, not a translation of
RmlUi's event dispatch: a move is reported for every move, including while a button is held and the
pointer has left the pressed element, which is what a drag needs. The id is the nearest ancestor
with an id (empty when the hit element and every ancestor have none), so a splitter element still
names itself after it gains child nodes. Positions are in density-independent pixels: the host
divides the framebuffer coordinates it forwards by the document's pixel ratio, the same ratio that
resolves `dp` units during layout, so a managed splitter can compare `event.x` against
`get_element_rect` numbers directly at any window scale. `button` is the window button the host
forwarded (`0` left) and `modifiers` is the same bit mask the input event carried; both are zero
for moves. A wheel event (`6`) carries its scroll amount in `x` - positive away from the user - with
`y`, `button` and `modifiers` as the input reported them, so a managed panel can scroll the element
its `id` names. A cancel event (`7`) means the host lost the pointer without a release (the window
lost focus): a managed drag must end at that point and drop its target, because no matching release
will follow.

`get_element_rect` answers `x`, `y`, `width`, `height` of an element's border box in
density-independent pixels; an empty element id is the document root, i.e. the whole viewport,
which is how a managed layout derives its proportions without naming an element. The answer
describes the last layout pass, so a style written by `set_element_style` becomes visible after the
host's next `paint` re-runs layout - not in the same frame. A null output record is
`invalid_argument` and an unknown element `invalid_node`.

`set_element_style` writes one CSS declaration through the same parser an inline style uses, so
`width` with `360dp`, `height` with `240dp`, `color: #4a9eff` and `background-color: transparent`
all work; the value is handed over verbatim and a declaration RmlUi refuses is
`invalid_argument`, with the element left unchanged. Nothing raises a change event, so a drag that
resizes a panel cannot feed managed callbacks back into itself. An empty property is
`invalid_argument` and an unknown element `invalid_node`; the entry is optional, so a host built
before ABI 42 makes the C# wrapper report `module_unavailable` rather than call a null pointer.

The document is the host's single `rml_document`, the same one the native `[gui] rml_document` path
opens: a managed `open` replaces a document the host opened at startup, and `close` leaves the
overlay without one. So only one document exists per process, and a second `open` reports
`scene_exists`. Calls must arrive on the render thread that created the session; any other thread
reports `module_unavailable`, and a handle from an earlier session reports `invalid_node` while a
new session is live (the C# side additionally captures a session epoch, the same pattern as audio).
`set_value` writes the control directly and suppresses the resulting change event, so a programmatic
update is not echoed back to the managed handler; `set_visible(false)` also drops keyboard focus.

C# exposes `deren.rml_document` (`try_open`, `set_text`, `set_value`, `set_visible`,
`try_poll_event`, `try_get_element_rect`, `try_set_element_style`, `close`, `Dispose`) plus
`deren.rml_event`, `deren.rml_event_type` and `deren.rml_rect`. `try_open`
returns `module_unavailable` when the host publishes no table, `asset_not_found` when the markup or
font cannot be loaded, and `scene_exists` for a second document; the wrappers own the returned event
strings. `rml_event` keeps its original three arguments (type, id, value) and appends the pointer
payload as optional arguments, so existing handlers compile unchanged.
`test_rml_scripting` covers the native table (including thread and lifetime refusals), and
`managed_host_rml_*` runs the real wrappers for absent, wrong-size and incomplete tables;
The optional `rml_ui_extended` module (id 6) returns the RmlUi table plus a `set_markup` tail entry
that replaces an element's children with application-authored RML. Module id 4 still returns the
original eight-entry prefix. Managed code tries the extended module first and falls back to the
base module on an older host. Use `set_text` for text supplied by a user.

`managed_host_rml_layout` and `managed_host_rml_module_optional_absent` cover the ABI 42 pointer,
rect and style surface, including a host that predates the optional entries.

## Node bounds module

Module id 5 is optional. The caller checks the returned table size before using each
entry. One pointer provides bounds, two add picking, and three add the live world and
parent matrices. The required scene table and the managed ABI version are unchanged.

| Entry | Arguments after the implicit function name | Result |
| --- | --- | --- |
| query | tree, node handle, output `vector_3` center, output float radius | The visible asset subtree's world bounds |
| pick | tree, `vector_3` origin, `vector_3` direction, output node handle | The nearest visible node the ray hits |
| space | tree, node handle, two output buffers of 16 floats each | Node and parent world matrices, in that order |

`space` reads the current local matrices along the parent chain. Each GLM column is
stored as one System.Numerics row. A root's parent matrix is identity. Outputs are valid
only on success. Collision falls back to the authored hierarchy on older hosts without
this entry, never on a failed lookup of a stale or foreign node.


`query` walks the node and its descendants and unions the world-space boxes of every VISIBLE node
that has asset bounds, transforming each box by that node's world matrix; the answer is the union's
centre and its half-diagonal as the radius. A node whose subtree has no bounds at all answers its
own world pivot with radius `0`, which is what lets a camera focus an empty group. A stale or
foreign handle is `invalid_node` and an unknown tree `scene_not_found`; a null output pointer is
`invalid_argument`, and the two output values are left alone on failure.

`pick` casts the ray against the same boxes and answers the nearest visible hit as a node handle;
a miss is `success` with a zero handle, so a caller distinguishes "nothing there" from a failure by
the handle alone. Invisible nodes and their subtrees are skipped, a non-finite origin or direction
and a zero-length direction are `invalid_argument`, and a null output pointer is `invalid_argument`
too. The ray is in world space and its parameter is the same for every node, so the nearest hit is
the smallest entry distance rather than the closest centre. An unknown tree is `scene_not_found`;
a handle from a live tree is returned unchanged, so it can be used with the scene module's other
entries.

C# exposes this as `scene_tree.try_get_bounds(node, out center, out radius)` and
`scene_tree.try_pick_node(origin, direction, out node)`: both answer `false` when the host
publishes no table or the call fails, so a game that runs on an older host still loads. A miss is
`true` with a default node, mirroring the native contract, so the caller tests the returned node's
`is_valid` rather than the bool. `native_module.node_bounds` is `5` in C# as well; the module id
alone does not change `managed_abi_version`.

## Node transform module

Optional native module id 13 (`node_transform`) exposes the hierarchy and world-space read
queries used by `node_id`. The table carries function pointers only, adds no `abi_layout`
record, leaves the scene table and `managed_abi_version` unchanged at 48, and is
**prefix-compatible** so later phases can append entries without a new global ABI version.
`native_module.node_transform` is `13` in C# as well.

| Order | Entry | Arguments after the implicit function name | Result |
| ---: | --- | --- | --- |
| 0 | `get_parent` | tree, node handle, output node handle | Immediate parent, or zero for a root |
| 1 | `get_local_matrix` | tree, node handle, output buffer of 16 floats | The node's exact local matrix |
| 2 | `get_world_matrix` | tree, node handle, output buffer of 16 floats | The node's exact world matrix |
| 3 | `get_world_position` | tree, node handle, output buffer of 3 floats | World translation x, y, z |
| 4 | `set_world_position` | tree, node handle, input `vector_3` position | Solve and commit world position |
| 5 | `get_local_position` | tree, node handle, output `vector_3` position | Local translation column |
| 6 | `set_local_position` | tree, node handle, input `vector_3` position | Replace local translation only |
| 7 | `get_local_rotation` | tree, node handle, output `float[4]` x,y,z,w | Local logical rotation |
| 8 | `set_local_rotation` | tree, node handle, input `float[4]` x,y,z,w | Write local logical rotation |
| 9 | `get_world_rotation` | tree, node handle, output `float[4]` x,y,z,w | World logical rotation |
| 10 | `set_world_rotation` | tree, node handle, input `float[4]` x,y,z,w | Write world logical rotation |

The x64 table is eleven pointers (88 bytes). The current implementation publishes exactly these
eleven entries: four 6B-2B queries, three 6B-2C.1 position entries, and four 6B-2C.2 rotation
entries. The entry order is append-only:

- `byte_size` must be a multiple of pointer width, the table pointer must be pointer-aligned,
  and `byte_size` must cover at least one pointer before the table is accepted as a prefix.
- Every present entry in the published prefix must be non-null. A null entry makes the whole
  table `module_invalid`, not "absent".
- Entries beyond the caller's known prefix are ignored, including a null unknown trailing
  entry. A valid prefix with fewer than eleven entries keeps the capabilities it contains and
  reports `module_unavailable` for a missing capability.
- A missing optional module (the host's `get_module` answers `module_unavailable`) and a
  valid shorter prefix are the only states that may fall back. `module_invalid`, native
  execution failures, invalid nodes, refused threads and shutdown never fall back.
- The managed wrapper resolves and validates the table once at initialization. Each call
  checks only its present capability plus the thread/host permission guard.

The module publishes the current local matrix, not a TRS decomposition: imported assets,
reparented subtrees and non-uniform scale combinations may contain shear, and
`try_get_local_matrix` must preserve it. `get_world_matrix` reuses `scene::find_world` and
returns only the world matrix (the older `node_bounds.space` entry also returns the parent
world matrix). `get_world_position` takes the translation from that world matrix; it does not
run a separate hierarchy traversal.

Matrix layout: each GLM column is stored as one System.Numerics/`matrix_4x4` row, matching the
existing `query_node_space` convention. The 16 floats are written in GLM column-major memory
order; the C# `matrix_4x4` fields are row-vector `m00..m33` in that same flat order.
Translation is at memory slots 12, 13 and 14 (`m30`, `m31`, `m32`, System.Numerics
`M41`, `M42`, `M43`). World composition is `world = local * parent_world` in the row-vector
C# convention; no extra transpose is added. The world position buffer is the world matrix's
translation column (`world[3]`).

Root and error contract:

- A valid root node's `get_parent` returns `success` and a zero node handle. A normal child
  returns its parent. A default, stale, destroyed or foreign node returns `invalid_node`;
  an unknown tree returns `scene_not_found`; a null output pointer is `invalid_argument`.
  A failed `get_parent` writes a zero handle.
- Matrix and position entries return `invalid_argument` for a null output, `scene_not_found`
  for an unknown tree, `invalid_node` for a stale, default, destroyed or foreign handle, and
  `script_failure` when the result contains a non-finite value. New module outputs are
  zero-filled on failure, never partially written. All checks happen before a value is
  returned through the ABI; no exception crosses it.
- Parent results from C# inherit the caller's node context (including a script context's
  `script_scene_id`), so `parent.try_get_name`, `parent.try_get_world_position` and the other
  query methods continue to use the same access boundaries.

C# exposes the native table through internal `deren.scripting.node_transform_api` and the
public `node_id` methods: `try_get_parent`, `try_get_local_matrix`, `try_get_world_matrix`,
`try_get_world_position`, `try_get_world_to_local_matrix`, `try_get_local_position`,
`try_set_local_position`, `try_set_world_position`, `try_get_local_rotation`,
`try_set_local_rotation`, `try_get_world_rotation` and `try_set_world_rotation`, each with an
`out script_status` overload. `try_get_world_to_local_matrix` has no native entry in this
phase: it obtains the world matrix and calls `matrix_4x4.try_inverse`. A singular, non-finite
or numerically unusable inverse returns `false`, `invalid_argument`, and a default matrix.
`set_local_position` and `set_world_position` require a writable placement (imported
mesh/skeleton children remain read-only and return `invalid_node`). They copy the existing
local matrix and replace only its translation column, leaving the 3x3 linear part and all
placement rotation/scale fields unchanged. `set_world_position` solves the parent affine
linear system in double precision; it does not run a full float 4x4 inverse. A singular or
unrepresentable parent solution fails with `invalid_argument` before either the matrix or the
placement is changed. Before commit, the candidate local matrix is composed with every ancestor
local matrix in the same candidate-first, parent-local-then-current-world order and float
precision as `scene::find_world`; its resulting world translation is compared per coordinate
independently. The error must be at most `max(1e-4, 32 * ULP(target))`, where ULP is measured
toward zero so the largest finite float does not create an infinite tolerance. No fixed
determinant epsilon is used, so legal tiny scales remain accepted, while a target that the
stored float local position cannot reach (for example a 1e8 parent with target x=1) fails with
`invalid_argument`. Non-finite targets or world positions never pass validation. Renderer notification uses the existing `scene_transforms_changed`
callback only after a committed change in an active tree.

Rotation semantics: the logical world rotation is the quaternion product of the local rotations
from the node to the root (`world = parent_world * local`; `A * B` applies B first). Parent
scale is not part of this product, so non-uniform and negative parent scales do not change the
logical world rotation. Locals are read from placement Euler degrees (Y * X * Z) when a
placement exists, after verifying that the placement rotation plus signed scale reproduces the
actual local 3x3 linear part. That verification is per-axis: each normalized basis row is
checked for orthogonality (1e-4 dot tolerance), and the matrix error is compared against the
individual row's magnitude (never a `max(1, ...)` floor), so a tiny axis cannot hide shear.
Euler degrees are reduced modulo 360 in double precision before both the native matrix and
quaternion conversions; the managed `quaternion.euler` path uses the same reduction, and the
stored Euler value itself is not rewritten. `scene_math.rotation` and
`scene_math.local_matrix` reuse `quaternion.euler` and its row-vector composition order, so
camera, light and trigger matrix paths share the same angle semantics. Otherwise the imported matrix must be finite and affine with
orthogonal normalized rows; for a negative determinant the mirror sign is assigned
deterministically to the largest absolute scale axis (X, then Y, then Z on ties). A local matrix
with unresolvable shear is rejected for both rotation reads and writes. Ancestor shear does not
block the logical world rotation when each ancestor local rotation is resolvable.

Quaternion ABI components are always `float[4]` in `x, y, z, w` order; native code writes the
four components explicitly. The managed setter checks finite input, treats a default zero
quaternion as identity, and normalizes other finite non-zero inputs through the math library's
double fallback before calling native; the native entry independently rejects zero-length input
and normalizes with double/scale-safe arithmetic. Local writes preserve position, signed scale,
translation and shear checks; they convert the target to canonical Euler degrees, rebuild the
candidate matrix, and verify actual readback against the same local/world composition rules.
Write acceptance uses a maximum 0.001 degree local error and 0.005 degree world error (shortest
quaternion angle, `q`/`-q` equivalent). Equivalent target rotations avoid rewriting Euler or
notifying the renderer. Failed writes leave local matrix, placement and renderer unchanged.

Compatibility matrix:

| Capability | node_transform has the entry | only node_bounds.space exists | neither exists |
| --- | --- | --- | --- |
| Parent | native | `module_unavailable` | `module_unavailable` |
| Local matrix | native | `module_unavailable` | `module_unavailable` |
| World matrix | native | `node_bounds.space` fallback | `module_unavailable` |
| World position | native | `node_bounds.space` fallback | `module_unavailable` |
| World to local | managed inverse | `node_bounds.space` + inverse | `module_unavailable` |
| Local rotation get/set | native | `module_unavailable` | `module_unavailable` |
| World rotation get/set | native | `module_unavailable` | `module_unavailable` |

`world` and `world_position` fall back to `node_bounds.space` only when the module is absent
or a valid prefix lacks that specific entry. The legacy query's original failure (for
example `script_failure`) is returned unchanged. A missing parent or local-matrix capability
is never substituted with a decomposed `transform_value`. Invalid module tables never use
fallback. On a nonblocking or wrong managed thread, `node_id` refuses before the native
module or the old fallback is called; the dedicated thread-refusal tests assert zero native
callbacks for all query and position/rotation write methods.

### Asset catalog module

Optional native module id 11 (`asset_catalog`) exposes one entry: `directory`, which returns the
directory of a scanned asset ID. The result borrows the asset library's storage and stays valid
until the library is rescanned. A null output pointer, a null id, or an empty id is
`invalid_argument`; an unknown id is `asset_not_found`. The module is optional and changes nothing
in the core table or `managed_abi_version`. C# reads it through the internal `asset_catalog` table
  and `native_module.asset_catalog` (11).

## Render settings module

Optional native module id 12 (`render_settings`) is the single runtime control table for the render
knobs that used to be published only through `scene_api`, and for the optional feature lanes. The
table is all-or-nothing: a caller compares its returned size with its own mirror before using any
entry. It carries function pointers only, adds no `abi_layout` record, and leaves the core table and
`managed_abi_version` unchanged.

The first twelve entries mirror the existing runtime setters:

| Entry | Arguments after the implicit function name |
| --- | --- |
| `set_exposure` | float exposure |
| `set_tone_mapping` | int32 mode |
| `set_environment` | float rotation, float strength, int32 background, float r, float g, float b, float blur |
| `set_sun_intensity` | float scale |
| `set_bloom` | float intensity, float threshold |
| `set_fxaa` | uint8 enabled, float subpixel, float edge threshold |
| `set_taa` | uint8 enabled, float blend static, float blend minimum |
| `set_ssao` | uint8 enabled, float radius, float intensity, uint32 samples |
| `set_gbuffer_debug` | uint8 enabled |
| `set_shadow_enabled` | uint8 enabled |
| `set_clustered_lights` | uint8 enabled |
| `set_toon_shading` | float steps, float softness |

The remaining entries are the optional renderer feature lanes:

| Entry | Arguments after the implicit function name |
| --- | --- |
| `set_visibility_buffer` | uint8 enabled |
| `set_visibility_texture_streaming` | uint8 enabled |
| `set_subtilis` | uint8 enabled |
| `set_subtilis_error_px` | float value |
| `set_subtilis_hysteresis` | uint8 enabled |
| `set_subtilis_gpu_cut` | uint8 enabled |
| `set_subtilis_page_upload_bytes` | uint64 bytes |
| `set_subtilis_resident_page_bytes` | uint64 bytes |
| `set_software_raster` | uint8 enabled |
| `set_software_raster_threshold_px` | float value |
| `set_rt_shadows` | uint8 enabled |
| `set_rt_reflections` | uint8 enabled |
| `set_rt_reflection_samples` | uint32 samples |
| `set_rt_skin_bake` | uint8 enabled |
| `query_feature` | uint32 feature, uint8 requested output, uint8 available output |
| `set_upscale_filter` | uint8 easu (1 = FSR 1 EASU, 0 = linear reference) |

The feature setters validate their arguments in `deren::app::scripting` and return
`invalid_argument` for an out-of-range value; bool lanes accept only 0/1, `subtilis_error_px` and
`software_raster_threshold_px` require a finite positive value, the subtilis page budgets must fit
the page-arena range, and `rt_reflection_samples` is 1..4. A missing host callback is
`scene_not_found`, while a host that does not publish this optional module answers
`module_unavailable` at the resolver. Dependencies are not enabled implicitly: subtilis needs an
admitted visibility frame, GPU cut needs subtilis plus visibility, and software raster needs
subtilis plus visibility. `rt_skin_bake` is read per frame; `set_rt_mask_bake` and the reflection
whitelist are not part of this first table because they have to be set before the first structure
build or scene import.

`query_feature` answers the requested/available pair for five feature ids: `0` visibility buffer,
`1` subtilis, `2` software raster, `3` ray-traced shadows and `4` ray-traced reflections. Requested
is the runtime knob; available is the session's device/pipeline/dependency answer (subtilis follows
the visibility session, software raster checks its passes and resources, and the RT lanes check the
device's ray-query capability plus the corresponding pass). A null output or an unknown id is
`invalid_argument`; outputs are written only on success.

`set_upscale_filter` changes the runtime filter on the upscale pass; it only has a visible effect
while `render_scale < 1`. The render scale itself stays a creation-time setting because the backend
creates its render targets at that extent.

C# reads the module through `deren.scripting.render_settings_api` and exposes the controls as nested
domains on the existing `deren.render_settings` type, so bloom and the feature lanes sit in one
surface. Each feature domain owns its status query, returning `feature_status` (requested/available)
or `ray_tracing_status` for the two RT lanes. When the module is absent, the older knobs fall back to
the existing `scene_api` entries and the feature lanes return `module_unavailable`.
The old top-level post-processing class was removed; `render_settings.post` is the only entry.

### Render settings C# migration

`render_settings` is now the single public C# entry for render settings. The old top-level
`post_processing`, `scene_lighting` and `global_environment` classes were removed; their methods
became `set_*` (instead of `try_set_*`) under a domain, and every method keeps its
`out script_status` overload.

| Removed entry | Replacement |
| --- | --- |
| `post_processing.try_set_exposure` | `render_settings.post.set_exposure` |
| `post_processing.try_set_tone_mapping` | `render_settings.post.set_tone_mapping` |
| `post_processing.try_set_bloom` | `render_settings.post.set_bloom` |
| `post_processing.try_set_fxaa` | `render_settings.post.set_fxaa` |
| `post_processing.try_set_taa` | `render_settings.post.set_taa` |
| `post_processing.try_set_ssao` | `render_settings.post.set_ssao` |
| `post_processing.try_set_gbuffer_debug` | `render_settings.post.set_gbuffer_debug` |
| `post_processing.try_set_toon_shading` | `render_settings.post.set_toon_shading` |
| `post_processing.try_set_environment` | `render_settings.environment.set_environment` |
| `post_processing.try_set_sun_intensity` | `render_settings.lighting.set_sun_intensity` |
| `scene_lighting.try_set_sun_direction` | `render_settings.lighting.set_sun_direction` |
| `scene_lighting.try_set_area_light` | `render_settings.lighting.set_area_light` |
| `scene_lighting.try_clear_area_light` | `render_settings.lighting.clear_area_light` |
| `scene_lighting.try_set_clustered_lights` | `render_settings.lighting.set_clustered_lights` |
| `scene_lighting.try_set_shadow_enabled` | `render_settings.lighting.set_shadow_enabled` |
| `scene_lighting.try_set_point_lights` | `render_settings.lighting.set_point_lights` |
| `scene_lighting.max_point_lights` | `render_settings.lighting.max_point_lights` |
| `global_environment.try_set_hdr` | `render_settings.environment.set_hdr` |
| `global_environment.try_set_slot_hdr` | `render_settings.environment.set_slot_hdr` |
| `global_environment.slot_count` | `render_settings.environment.slot_count` |
| `frame_scheduler.try_set_max_fps` | `render_settings.frame.set_max_fps` |

`frame_scheduler` remains available only for the frame-boundary timeout and `do_after_frame`
callback registration, which are not render settings. `render_scale` is still a startup creation
parameter; the runtime-switchable FSR filter is `render_settings.fsr.set`.

## Collision module

Optional native module id 9 (`collision`) exposes the capsule collision kernel. It exists so the
editor's Play mode and the exported game can share one swept-capsule solver instead of the managed
side approximating one with point sweeps: the native side owns the geometry, managed code owns every
policy decision around it.

The table is six entries, in this order, and is published all-or-nothing - the caller compares the
returned byte size with its own layout before calling any of them:

| Entry | Arguments after the implicit function name | Result |
| --- | --- | --- |
| `world_reset` | (none) | Removes every box |
| `add_box` | `collision_box_desc const*` | Adds the box, or replaces the one with the same id |
| `remove_box` | `uint32_t` id | Removes that box; a missing id is `success` |
| `sweep_capsule` | `collision_capsule_desc const*`, `float const*` displacement, `collision_hit_desc*` out | First contact along the sweep |
| `move_capsule` | capsule, displacement, `float` walkable normal y, `collision_move_desc*` out | Slide, then report where it stopped |
| `find_floor` | capsule, `float` max distance, `float` walkable normal y, `collision_floor_desc*` out | Downward probe |

The payload records are listed in `abi_layout` (section 8): `collision_box_desc` (68 bytes),
`collision_capsule_desc` (32), `collision_hit_desc` (40), `collision_move_desc` (36) and
`collision_floor_desc` (36).

## Walls and floors are boxes in world space

A box is a centre, the half extent along each of three unit axes, a caller-chosen id and an
`enabled` byte; a disabled box takes part in no query, which is how a hidden solid stops blocking.
Everything is WORLD space. A document node's own scaled unit cube is not used because a rotated or
non-uniformly scaled node would turn a capsule into an ellipsoid in the node's frame: the managed
side builds the world matrix and hands over the three axes and the extents.

The swept shape is a capsule: the segment `lower`..`upper` dilated by `radius`. Equal ends make a
sphere. `sweep_capsule` answers the fraction of the requested displacement travelled before the first
contact (1 for a clear path, 0 when the start already overlaps), the contact point on the box, the
normal pointing from the box toward the capsule, the overlap depth, and the id of the box that
answered. `move_capsule` is the character-walking loop: advance to the first impact, project the rest
of the displacement onto the contact plane, use the cross product of two distinct normals at a corner,
and depenetrate along the normal when the start was already inside. It answers the displacement
actually travelled, the last contact normal and id, the number of contacts resolved, `blocked`
(including a start overlap) and `grounded` (the last normal was walkable). `find_floor` probes
straight down and answers the hit, the distance from the capsule's lowest point along the probe
(already excluding the radius), the contact and whether the normal was walkable.

Walkable means `normal.y` at or above the caller's threshold; the kernel default is `0.71`
(about 44.8 degrees). Error cases are `invalid_argument` for a null pointer, a non-finite value, a
non-positive half extent, a non-unit axis, a radius that is not positive and an out-of-range
threshold, and `scene_not_found` when no scene owns the world. A clear path is `success` with
`hit == 0`, so a caller does not treat "nothing there" as an error.

C# exposes this as `deren.collision_world` with `reset`, `add_box`, `remove_box`, `sweep`, `move` and
`find_floor`, plus the `collision_capsule`, `collision_box`, `capsule_hit`, `capsule_move` and
`capsule_floor` records and `default_walkable_floor_normal_y`. Each call has an overload with an
`out script_status` for the case a bool is not enough, and a session on a host without the module
answers `module_unavailable` instead of throwing. The module id alone does not change
`managed_abi_version`; ABI 45 moved the version for the new payload records.
