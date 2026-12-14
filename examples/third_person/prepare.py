"""Stage the local training arena with a user-supplied, compatible motion bundle."""

import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
from urllib.parse import unquote, urlsplit


def prepare(root: Path, build: Path, destination: Path, motion: Path,
            character_source: Path | None = None, effects: Path | None = None) -> None:
    example = Path(__file__).resolve().parent
    executable = build / "deren.exe"
    host = build / "source/runtime/scripts_base.dll"
    character = root / "asset/laevatain"
    model = character / "laevatain_game_toon_preview.glb"
    document = json.loads(motion.read_text(encoding="utf-8"))
    clips = {animation.get("name") for animation in document.get("animations", [])}
    missing = {"idle", "walk", "strike"} - clips
    if missing:
        raise ValueError("Missing animation clips: " + ", ".join(sorted(missing)))
    for path in (executable, host, model):
        if not path.is_file():
            raise ValueError(f"Required local file is missing: {path}")
    if destination.exists() or destination.is_symlink():
        raise ValueError(f"Choose a new output directory: {destination}")

    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".arena-", dir=destination.parent) as temp:
        staging = Path(temp) / "project"
        assets = staging / "asset"
        shutil.copytree(character, assets / "laevatain")
        shutil.copytree(root / "asset/block", assets / "block")
        motion_dir = assets / "laevatain/arena_motion"
        motion_dir.mkdir()
        staged_motion = motion_dir / "motion.gltf"
        shutil.copy2(motion, staged_motion)
        for buffer in document.get("buffers", []):
            uri = urlsplit(buffer["uri"])
            if uri.scheme == "data":
                continue
            relative = Path(unquote(uri.path))
            if uri.scheme or uri.netloc or relative.anchor or ".." in relative.parts:
                raise ValueError("Motion buffers must be embedded or relative to the glTF file.")
            target = motion_dir / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(motion.parent / relative, target)

        subprocess.run([str(executable), "--verify-motion", str(model), str(staged_motion)], cwd=temp, check=True)
        build_options = []
        if character_source is not None:
            from arena_visuals import equip
            local_model = assets / "laevatain" / model.name
            maps = {}
            bundle = effects or character_source / "_vfx/packs/laevat.json"
            if effects is not None or bundle.is_file():
                from attack_effect import collect
                if not collect(character_source, bundle, staging / "effects"):
                    from effect_layers import images
                    maps = images(staging / "effects", build / "arena-import-tools", Path(temp))

            equip(character_source, local_model, staged_motion, executable, Path(temp), maps)
            if {"walk", "run", "sprint"} <= clips and (character_source / "_global/movement.json").is_file():
                from movement import stage_movement
                generated = staging / "movement.g.cs"
                stage_movement(character_source, staged_motion, generated)
                build_options.append(f"-p:ArenaMovement={generated}")
            subprocess.run([str(executable), "--verify-motion", str(local_model), str(staged_motion)],
                           cwd=temp, check=True)

        asset_manifest = assets / "laevatain/asset.toml"
        content = asset_manifest.read_text(encoding="utf-8")
        content, replaced = re.subn(r"(?m)^motion\s*=.*$", 'motion = "arena_motion/motion.gltf"', content)
        if replaced != 1:
            raise ValueError("The local character asset must define exactly one motion entry.")
        asset_manifest.write_text(content, encoding="utf-8")

        scripts = staging / "scripts"
        dotnet = shutil.which("dotnet")
        if dotnet is None:
            raise ValueError("The .NET SDK is required to build the controller.")
        output = Path(temp) / "managed"
        subprocess.run([dotnet, "build", str(example / "TrainingArena.csproj"), "-c", "Release",
                        "--artifacts-path", str(Path(temp) / "obj"), "-o", str(output), *build_options], check=True)
        scripts.mkdir()
        shutil.copy2(output / "scripts_assemble.dll", scripts)
        scenes = staging / "scenes"
        scenes.mkdir()
        shutil.copy2(example / "arena.scene.toml", scenes)
        if character_source is not None:
            from impact import bake_impact
            bake_impact(character_source, staging, maps)
        shutil.copy2(example / "render.toml", staging)
        (staging / "deren.toml").write_text(
            '[project]\nname = "Training Arena"\nmain_scene = "render.toml"\n\n'
            '[paths]\nasset_library = "asset"\n\n'
            f'[scripts]\nassembly = {json.dumps(host.as_posix(), ensure_ascii=False)}\n\n'
            '[game]\nscene = "scenes/arena.scene.toml"\n\n'
            '[input.actions]\nmove_forward = ["w"]\nmove_back = ["s"]\n'
            'move_left = ["a"]\nmove_right = ["d"]\ntoggle_walk = ["left_control"]\nrun = ["left_shift"]\nattack = ["f"]\n',
            encoding="utf-8",
        )
        staging.rename(destination)


def main() -> None:
    root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("motion", type=Path, help="compatible local motion.gltf")
    parser.add_argument("--build", type=Path, default=root / "build")
    parser.add_argument("--output", type=Path, default=root / "build/training-arena")
    parser.add_argument("--character-source", type=Path, help="local bundle with attachments.json and _weapons")
    parser.add_argument("--effects", type=Path, help="collect the authored attack effect and its local dependencies")
    args = parser.parse_args()
    if args.effects and not args.character_source:
        parser.error("--effects requires --character-source")
    try:
        prepare(root, args.build.resolve(), args.output.resolve(), args.motion.resolve(),
                args.character_source.resolve() if args.character_source else None, args.effects)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.error(str(error))
    print(f'Training arena ready. Run "{args.build.resolve() / "deren.exe"}" run "{args.output.resolve()}".')


if __name__ == "__main__":
    main()
