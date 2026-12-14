# Third-person training arena

The arena uses the local Laevatain model and a Deren motion glTF containing
`idle`, `walk` and `strike`. The full set also includes `run` and `sprint`.
Older bundles without sprint retain Shift to run or brisk walk.

To bake the clips from a local source bundle, use Python and a MinGW
G++ compiler on PATH. The source directory contains `avatar.json`,
`avatar.binding.json` and the `clips` directory. Build Deren and the managed
runtime before staging the arena.

```powershell
python scripts/assets/bake_humanoid_motion.py "C:/path/to/laevat" --model asset/laevatain/laevatain_game_toon_preview.glb --deren build/deren.exe --output build/humanoid-motion
python examples/third_person/prepare.py build/humanoid-motion/motion.gltf
build/deren.exe run build/training-arena
```

WASD moves relative to the camera. The full set starts in run mode.
Tap Left Ctrl to toggle walk/run and hold Left Shift to sprint.
Release Shift to resume the selected gait. Drag with the right mouse
button to orbit and scroll to zoom. Press the left mouse button or F
to strike. Approach the training block and face it before attacking.

## Shared locomotion

For each of `walk`, `run` and `sprint`, place these files below the source
directory, replacing GAIT with the respective name.

- `_common/lady/clips/A_actor_lady_GAIT_loop.glb`
- `clips/A_actor_laevat_GAIT_loop_additive.glb`

The baker samples each pair at the same normalized phase. It applies
muscle and body deltas relative to the character reference before solving
the target Avatar, then applies local node deltas for auxiliary bones.
The layer weight is one minus LoopBodyAddWeight, defaulting to one.
Stance IK uses the shared foot goals and eases into the retargeted swing.
Inspect `GAIT-foot-trajectories.json` for the goals and solved positions.

### Speed and blending

With the full set and `_global/movement.json`, staging reads the Default
ground settings and the three multipliers from `battle.json`. The supplied
values give 1.5, 5 and 7 m/s, with acceleration of 9, 40 and 60 m/s².
The controller steers the velocity vector, brakes on release and applies
the turn smoothing curve. Re-stage after changing either file.

The importer samples the four cycles in common phase order. Each of 640
rows in the locomotion clip holds idle, walk, run and sprint at that phase.
The Lady SG_TimeRef curves are linear. The live horizontal speed selects
two adjacent poses and their interpolation weight. The same weights blend
cycle durations so changing gait preserves phase. Each source cycle already
includes its character layer. The player seeks this clip and never plays
through the row boundaries. Without tuning or a full set, the controller
retains discrete clip transitions.

The training strike holds the opening frame through the 0.20 s entry blend. It
plays once, cues the training block at frame 6 of the 30 fps timeline and
cross-fades back to idle or movement over 0.24 s. Turning takes the shorter
arc.

## Local signature appearance

The optional importer uses the supplied character directory. It expects
`attachments.json`, `battle.json`, and `_weapons` with the signature GLB,
material preset and textures. Install Node.js and Python with NumPy and
Pillow. The build-local Node dependencies decode Meshopt geometry and Basis
KTX2 textures. No package is downloaded when staging the project.

```powershell
npm install --prefix build/arena-import-tools --ignore-scripts --no-audit --no-fund three@0.180.0 meshoptimizer@0.24.0
python examples/third_person/prepare.py build/humanoid-motion/motion.gltf --character-source C:/path/to/laevat --output build/arena-blend-r2
build/deren.exe run build/arena-blend-r2
```

The staged character uses a separate face ramp with a minimum diffuse
weight of 0.48 before the base alpha mask. The body keeps the shared ramp.
Rebake the motion before staging to pick up changes to the walk solver.

Only the temporary project copy is extended. It adds a rigid skin with the
two original meshes and a pivot to blend around the character. The back
mount uses the model's authored rest transform. The right-hand mount is
sampled from the supplied strike at 60 Hz. Both use the character clock.
A floor correction tilts the attachment around the hand only when the
mesh would dip below the clearance plane. Original motion keys stay intact.
The staged GLB and motion are fingerprinted and verified again together.
The surface uses a glTF PBR conversion of the base preset. It does not
emulate the original parallax shader or select the refined variant.

With a supplied `_vfx` directory the importer automatically reads
`_vfx/packs/laevat.json`. Use `--effects PATH` to select a different local
bundle. The first action's effect, frame window, particle systems and
material preset are staged in `effects/strike.json`. The contact preset is
copied to `effects/contact.json` when present. Referenced files for both
are collected from `_vfx/meshes` and `_vfx/textures`. See
`effects/dependencies.txt` and `effects/missing.txt` for paths relative to
the character directory.

With the complete pack, nine opening layers play on the strike clock,
including on a miss. The tenth layer needs scene colour for refraction
and is skipped. The contact pack
`_vfx/packs/_unowned.P_laevat_attack_01_hit.json` runs separately on a
training block hit. It combines four textured systems with the 60 Hz
`lizi001_chong` spark bake and textured trails.

The importer bakes motion and scale into joint tracks. Blended emissive
textures approximate the original animated materials with fixed colour
and mask samples. Sprite orientations are baked and do not track the camera.

To audit a bundle separately, run
`python examples/third_person/attack_effect.py CHARACTER BUNDLE NEW_DIRECTORY`.

See the [motion binding contract](../../asset/motion/README.md) for the skeleton
fingerprint and glTF requirements.
