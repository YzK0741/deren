"""Bake local Attack01 mesh and sprite layers into the arena's two animation players."""

import math
from pathlib import Path
import random
import struct
import subprocess

import numpy as np
from PIL import Image

from arena_visuals import BIND_HEIGHT, BIND_SCALE, add_track, mesh_primitive, open_glb, read
from bake_humanoid_motion import IDENTITY, from_to, multiply, rotate
from impact import sample, value


def images(folder, tools, scratch):
    files = sorted((folder / "textures").glob("*.ktx2"))
    result = {}
    if files:
        (scratch / "decode.json").write_text('{"viewList": []}', encoding="utf-8")
        subprocess.run(["node", str(Path(__file__).with_name("decode_assets.cjs")), tools, scratch, *files],
                       check=True)
        for i, path in enumerate(files):
            size = struct.unpack_from("<II", path.read_bytes(), 20)
            result[path.name] = Image.frombytes("RGBA", size, (scratch / f"{i}.rgba").read_bytes())
    for path in (folder / "textures").glob("*.png"):
        with Image.open(path) as image:
            result[path.name] = image.convert("RGBA")
    return result


def geometry(folder, renderer):
    if not renderer.get("mesh"):
        points = np.array([[-.5, -.5, 0], [.5, -.5, 0], [.5, .5, 0], [-.5, .5, 0]])
        return np.array([0, 1, 2, 0, 2, 3]).reshape(-1, 1), dict(
            POSITION=points, TEXCOORD_0=points[:, :2] + .5,
            NORMAL=np.tile([0, 0, 1], (4, 1)), TANGENT=np.tile([1, 0, 0, 1], (4, 1)))
    doc, payload = open_glb(folder / renderer["mesh"])
    primitive, = doc["meshes"][0]["primitives"]

    def rows(index):
        a = doc["accessors"][index]
        view = doc["bufferViews"][a["bufferView"]]
        dtype = np.dtype({5123: "<u2", 5126: "<f4"}[a["componentType"]])
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        return np.ndarray((a["count"], width), dtype, buffer=payload,
                          offset=view.get("byteOffset", 0) + a.get("byteOffset", 0),
                          strides=(view.get("byteStride", width * dtype.itemsize), dtype.itemsize))

    return rows(primitive["indices"]), {k: rows(i) for k, i in primitive["attributes"].items()}


def material(buffer, name, preset, system, maps):
    slots = preset["textures"]
    main = maps[slots["_MainTex"]]
    raw = np.asarray(main, dtype=float) / 255
    if "_DisturbTex1" in slots:
        noise = np.asarray(maps[slots["_DisturbTex1"]].resize(main.size))[:, :, 0] / 255
        rows, cols = np.indices(noise.shape)
        raw = raw[rows, (cols + np.rint((noise - .5) * main.width * .035).astype(int)) % main.width]
    # Convert additive intensity to coverage for the glTF transparency pass.
    strength = raw[:, :, 3] if raw[:, :, 3].min() < .5 else raw[:, :, :3].max(axis=2)
    for slot in ("_MaskTex", "_DissolveTex", "_BlendTex", "_MainTex2"):
        if slot in slots:
            channel = np.asarray(maps[slots[slot]].resize(main.size))[:, :, 0] / 255
            if slot in ("_BlendTex", "_MainTex2"):
                strength = np.maximum(strength, channel * .55)
            else:
                strength *= .35 + .65 * channel
    start = system["startColor"]
    tint = np.array(start.get("color", start.get("min")), dtype=float)
    gradient = system.get("colorOverLifetime", {})
    if gradient.get("kind") == "gradient":
        tint[:3] *= sample(gradient, .28)[:3]
    gain = preset["floats"].get("_TintColorIntensity", 1)
    if system["renderer"]["mode"] == "mesh":
        # Keep a transparent shoulder around the bright core of overlapping ribbons.
        strength = strength ** 1.45
        x = np.linspace(0, 1, main.width)
        strength *= np.minimum(1, np.minimum(x, 1 - x) * 14)
        alpha = .91 * (1 - np.exp(-strength * min(5, math.sqrt(gain)))) * tint[3]
    else:
        alpha = np.clip(strength * tint[3] * math.sqrt(gain), 0, 1)
    rgb = raw[:, :, :3]
    chroma = rgb / np.maximum(.01, rgb.max(axis=2, keepdims=True))
    pixels = np.dstack((chroma, alpha))
    texture = buffer.texture(Image.fromarray(np.uint8(pixels * 255)), name)
    colour = np.clip(tint[:3] * gain ** .23, 0, 1).tolist()
    materials = buffer.doc["materials"]
    materials.append(dict(name=name, doubleSided=True, alphaMode="BLEND",
                          pbrMetallicRoughness=dict(baseColorTexture=texture, baseColorFactor=[*colour, 1],
                                                   metallicFactor=0, roughnessFactor=1),
                          emissiveTexture=texture, emissiveFactor=colour))
    return len(materials) - 1


def node_pose(effect, index):
    if index < 0:
        return np.zeros(3), IDENTITY, np.ones(3)
    n = effect["nodes"][index]
    p, q, size = node_pose(effect, n["parent"])
    return p + rotate(q, size * n["position"]), multiply(q, n["rotation"]), size * n["scale"]


def particles(effect, system, offset):
    rng = random.Random(system["seed"])
    renderer = system["renderer"]
    mode = renderer["mode"]
    p, q, size = node_pose(effect, system["node"])
    emission = system["emission"]
    rate = value(emission["rateOverTime"], rng)
    births = [i / rate for i in range(math.ceil(rate * system["duration"]))]
    for burst in emission["bursts"]:
        births.extend([burst["time"]] * int(value(burst["count"], rng)))
    for birth in births:
        start = offset + birth + value(system["startDelay"], rng)
        life = value(system["startLifetime"], rng)
        steps = max(2, round(life * 60))
        sizes = system["startSize"]
        dims = size * [value(sizes.get(axis, sizes["x"]), rng) for axis in "xyz"]
        initial = system["startRotation"]
        angle = value(initial.get("z", initial["x"]), rng)
        speed = value(system["startSpeed"], rng)
        origin, velocity = p.copy(), np.zeros(3)
        if mode == "billboard":
            dims = np.minimum(dims, 3.0)
        if mode == "stretched":
            shape = system.get("shape", {})
            angle = rng.random() * shape.get("arc", math.tau)
            direction = np.array([math.cos(angle), math.sin(angle), 0])
            if shape:
                direction = np.array(rotate(q, direction))
                origin += direction * shape["radius"]
                angle = math.atan2(direction[1], direction[0])
            else:
                speed += value(system["velocityOverLifetime"]["linear"]["z"], rng)
            velocity = direction * speed
            dims[1] = dims[1] * min(2, renderer["lengthScale"]) + abs(speed) * renderer["velocityScale"]
            angle -= math.pi / 2
            if not shape:
                dims[0] *= .48
        spin = system.get("rotationOverLifetime", {})
        curve = spin.get("z", spin.get("x"))
        gain = system.get("sizeOverLifetime", {}).get("x")
        gradient = system.get("colorOverLifetime", {})
        positions, rotations, scales = [], [], []
        for age in np.linspace(0, 1, steps + 1):
            if curve and age:
                angle += sample(curve, age) * life / steps
            turn = (0, 0, math.sin(angle / 2), math.cos(angle / 2))
            rot = multiply(q, turn) if mode == "mesh" else turn
            pos = origin + velocity * life * age
            # Reflect the authored local transform into the model's glTF frame.
            positions.append((-pos[0], pos[1], pos[2]))
            rotations.append((rot[0], -rot[1], -rot[2], rot[3]))
            fade = min(1, age * steps, (1 - age) * steps)
            if gradient.get("kind") == "gradient":
                fade *= max(0, sample(gradient, age)[3])
            magnitude = sample(gain, age) if gain else 1
            scales.append(np.maximum(1e-5, dims * magnitude * math.sqrt(fade)))
        yield np.linspace(start, start + life, steps + 1), positions, rotations, scales


def trail_tracks(system, heads, clock):
    # For each particle, align the trailing strip with its own recent positions.
    settings = system["trails"]
    for points, _, sizes in heads:
        centers, turns, scales = [], [], []
        for i, (age, size) in enumerate(sizes):
            history = max(0, sample(settings["lifetime"], age))
            earlier = max(0, i - min(6, round(history * 60)))
            delta = points[i] - points[earlier]
            length = np.linalg.norm(delta)
            centers.append((points[i] + points[earlier]) / 2)
            turns.append(from_to((0, 1, 0), delta) if length > 1e-6 else IDENTITY)
            width = size[0] * sample(settings["widthOverTrail"], .15)
            scales.append((width, length, width) if width > 1e-6 and length > 1e-6 else (1e-5,) * 3)
        yield clock, centers, turns, scales


def sprite_batch(model, joints, primitives, mat, name, attrs, indices, tracks):
    # Pack identical quads into one draw per material, each with a separate joint.
    base = len(joints)
    for times, positions, rotations, scales in tracks:
        node = len(model.doc["nodes"])
        joints.append(node)
        model.doc["nodes"][0]["children"].append(node)
        model.doc["nodes"].append(dict(name=f"{name}_{node}"))
        add_track(model, model.doc["animations"][0], node, times, positions, rotations, scales)
    count = len(joints) - base
    if not count:
        return
    attributes = {k: model.accessor(np.tile(v, (count, 1)), bounds=k == "POSITION") for k, v in attrs.items()}
    ids = np.zeros((count * 4, 4), dtype=np.uint16)
    ids[:, 0] = np.repeat(np.arange(base, len(joints)), 4)
    attributes["JOINTS_0"] = model.accessor(ids, integer=True)
    attributes["WEIGHTS_0"] = model.accessor(np.tile([1, 0, 0, 0], (4 * count, 1)))
    triangles = np.concatenate([indices + i * 4 for i in range(count)])
    primitives.append(dict(attributes=attributes, indices=model.accessor(triangles, integer=True), material=mat))


def append_layers(folder, maps, model, motion, joints, primitives, opening, heads=None, clock=None):
    if opening:
        record = read(folder / "strike.json")
        effect, preset = record["effect"], record["preset"]
        offset = record["startFrame"] / record["frameRate"]
    else:
        record = read(folder / "contact.json")
        effect = record["effects"]["P_laevat_attack_01_hit"]
        preset = record["presets"][effect["preset"]]
        offset = 0
        model.doc.update(images=[], textures=[])
    for system in effect["systems"]:
        renderer = system["renderer"]
        name = renderer["material"]
        settings = preset["materials"][name]
        if renderer.get("trailMaterial") and heads is not None:
            name = renderer["trailMaterial"]
            settings = preset["materials"][name]
            indices, attrs = geometry(folder, renderer)
            mat = material(model, name, settings, system, maps)
            sprite_batch(model, joints, primitives, mat, name, attrs, indices, trail_tracks(system, heads, clock))
            continue
        if "_MainTex" not in settings["textures"]:
            continue  # Screen refraction needs the scene colour buffer.
        mat = material(model, name, settings, system, maps)
        indices, attrs = geometry(folder, renderer)
        tracks = particles(effect, system, offset)
        if not opening:
            sprite_batch(model, joints, primitives, mat, name, attrs, indices, tracks)
            continue
        for times, positions, rotations, scales in tracks:
            label = f"{name}_{len(joints)}"
            node = len(model.doc["nodes"])
            joints.append(node)
            rest = dict(name=label, translation=[0, BIND_HEIGHT, 0], scale=[BIND_SCALE] * 3)
            for doc in (model.doc, motion.doc):
                root, = doc["scenes"][0]["nodes"]
                doc["nodes"][root]["children"].append(len(doc["nodes"]))
                doc["nodes"].append(rest.copy())
            target = len(motion.doc["nodes"]) - 1
            motion.doc["extras"]["deren_motion"]["joints"].append(target)
            for clip in motion.doc["animations"]:
                if clip["name"] == "strike":
                    add_track(motion, clip, target, times, positions, rotations, scales)
                else:
                    add_track(motion, clip, target, [0], [positions[0]], [rotations[0]], [[1e-5]*3])
            primitives.append(mesh_primitive(model, indices, attrs, mat, len(joints)-1))
