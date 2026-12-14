"""Collect the first attack's authored effect, preset and exact local dependencies."""

import argparse
import json
from pathlib import Path
import shutil


def load(path):
    return json.loads(path.read_bytes())


def read_attack(source):
    battle = load(source / "battle.json")
    skill = battle["skills"][battle["bundle"]["allNormalAttackId"][0]]
    action, = [a for a in skill["actions"] if a["kind"] == "effect"]
    return skill, action


def collect(source, bundle, output):
    skill, action = read_attack(source)
    data = load(bundle)
    effect = data["effects"][action["effect"]]
    preset = data["presets"][effect["preset"]]
    meshes = {s["renderer"]["mesh"] for s in effect["systems"] if s["renderer"].get("mesh")}
    textures = {"textures/" + filename for material in preset["materials"].values()
                for filename in material.get("textures", {}).values()}
    root = (source / "_vfx").resolve()
    hit = root / "packs/_unowned.P_laevat_attack_01_hit.json"
    if hit.is_file():
        contact = load(hit)
        for preset_entry in contact["presets"].values():
            textures.update("textures/" + filename for material in preset_entry["materials"].values()
                            for filename in material.get("textures", {}).values())
    dependencies = sorted(meshes | textures)
    missing = []
    output.mkdir(parents=True, exist_ok=True)
    if hit.is_file():
        shutil.copy2(hit, output / "contact.json")
    for name in dependencies:
        path = (root / name).resolve()
        if not path.is_relative_to(root) or path.relative_to(root).as_posix() != name:
            raise ValueError(f"Expected a relative effect asset path: {name}")
        if not path.is_file() or not path.stat().st_size:
            missing.append(name)
            continue
        target = output / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)
    timeline = dict(clip="strike", frameRate=skill["frameRate"], startFrame=action["start"],
                    endFrame=action["end"], effect=effect, preset=preset, missing=missing)
    (output / "strike.json").write_text(json.dumps(timeline, indent=2), encoding="utf-8")
    for file, names in (("dependencies", dependencies), ("missing", missing)):
        (output / (file + ".txt")).write_text("".join(f"_vfx/{name}\n" for name in names), encoding="utf-8")
    print(f'{action["effect"]}: {len(meshes)} meshes, {len(textures)} textures, {len(missing)} missing.')
    return missing


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.output.exists():
        parser.error("Choose a new output directory.")
    collect(args.source, args.bundle, args.output)
