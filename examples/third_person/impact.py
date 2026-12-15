"""Bake the supplied untextured, stretched hit emitter into an independent one-shot clip."""

import json
import math
import random

import numpy as np

from arena_visuals import Buffer, add_track, write_glb
from bake_humanoid_motion import IDENTITY, from_to, multiply, rotate


def value(curve, rng):
    if curve["kind"] == "const":
        return curve["value"]
    if curve["kind"] == "randomConst":
        return rng.uniform(curve["min"], curve["max"])
    raise ValueError("Unexpected hit emitter distribution")


def sample(curve, age):
    values = np.asarray(curve["samples"]).reshape(-1, 4 if curve["kind"] == "gradient" else 1)
    index = min(1, max(0, age)) * (len(values) - 1)
    lo = int(index)
    result = values[lo] + (values[math.ceil(index)] - values[lo]) * (index - lo)
    return result if len(result) > 1 else float(result[0]) * curve["scale"]


def trajectories(effect, emitter, times):
    rng = random.Random(emitter["seed"])
    emission = emitter["emission"]
    rate = value(emission["rateOverTime"], rng)
    births = [i / rate for i in range(math.ceil(emitter["duration"] * rate))]
    for burst in emission["bursts"]:
        births.extend([burst["time"]] * int(value(burst["count"], rng)))
    shape = emitter["shape"]
    renderer = emitter["renderer"]
    limit = emitter["limitVelocityOverLifetime"]
    delay = value(emitter["startDelay"], rng)
    rotation, scale = IDENTITY, 1.0
    node = emitter["node"]
    while node >= 0:
        part = effect["nodes"][node]
        rotation = multiply(part["rotation"], rotation)
        scale *= part["scale"][0]
        node = part["parent"]
    for birth in births[:emitter["maxParticles"]]:
        lifetime = value(emitter["startLifetime"], rng)
        radius, azimuth = math.sqrt(rng.random()), rng.random() * shape["arc"]
        angle = radius * shape["angle"]
        direction = np.array(rotate(rotation, (math.sin(angle) * math.cos(azimuth),
                                               math.sin(angle) * math.sin(azimuth), math.cos(angle))))
        velocity = direction * (value(emitter["startSpeed"], rng) +
                                value(emitter["velocityOverLifetime"]["radial"], rng))
        size = value(emitter["startSize"]["x"], rng)
        gravity = 9.81 * value(emitter["gravityModifier"], rng)
        position = np.zeros(3)
        positions, rotations, sizes = [], [], []
        for t in times:
            age = (t - birth - delay) / lifetime
            if 0 <= age < 1:
                velocity[1] -= gravity / 60
                speed = np.linalg.norm(velocity)
                cap = sample(limit["speed"]["x"], age)
                velocity *= 1 - limit["dampen"] * max(0, 1 - cap / max(speed, 1e-6))
                position = position + velocity / 60
                width = size * sample(emitter["sizeOverLifetime"]["x"], age)
                length = width * renderer["lengthScale"] + speed * renderer["velocityScale"]
                opacity = sample(emitter["colorOverLifetime"], age)[3]
                dimensions = np.array([width, length, width]) * scale * opacity
            else:
                dimensions = np.zeros(3)
            positions.append(position * scale)
            rotations.append(from_to((0, 1, 0), velocity))
            sizes.append((age, dimensions))
        yield positions, rotations, sizes


def bake_impact(source, staging, maps):
    preset = source / "_vfx/packs/_unowned.P_laevat_attack_01_hit.json"
    if not preset.is_file():
        return
    data = json.loads(preset.read_bytes())
    effect = data["effects"]["P_laevat_attack_01_hit"]
    emitter, = [s for s in effect["systems"] if effect["nodes"][s["node"]]["name"] == "lizi001_chong"]
    mat = data["presets"][effect["preset"]]["materials"][emitter["renderer"]["material"]]
    if mat["textures"] or emitter["renderer"]["mode"] != "stretched":
        raise ValueError("Expected the untextured stretched hit particles")
    times = np.linspace(0, effect["logic"]["duration"], round(60 * effect["logic"]["duration"]) + 1)
    particles = list(trajectories(effect, emitter, times))
    animation = dict(name="contact", channels=[], samplers=[])
    primitives = []
    doc = dict(asset={"version": "2.0"}, scene=0, scenes=[{"nodes": [0]}], buffers=[{}], accessors=[],
               bufferViews=[], materials=[], animations=[animation], meshes=[{"primitives": primitives}],
               nodes=[dict(name="Contact", children=[1]), dict(name="Streaks", mesh=0, skin=0)])
    buffer = Buffer(doc)
    # A narrow bipyramid keeps a stretched silhouette at any camera angle.
    vertices = np.array([[0, 0.5, 0], [0, -0.5, 0], [0.5, 0, 0], [0, 0, 0.5], [-0.5, 0, 0], [0, 0, -0.5]])
    indices = np.array([[0, 3, 2], [0, 4, 3], [0, 5, 4], [0, 2, 5],
                        [1, 2, 3], [1, 3, 4], [1, 4, 5], [1, 5, 2]])
    count = len(particles)
    points = np.tile(vertices, (count, 1))
    pos = buffer.accessor(points, bounds=True)
    normal = buffer.accessor(points * 2)
    weights = buffer.accessor(np.tile((1, 0, 0, 0), (len(points), 1)))
    triangles = buffer.accessor(np.concatenate([indices + 6 * i for i in range(count)]).reshape(-1, 1), integer=True)
    joints = []
    # The glTF path has static materials. Sample three colours and switch
    # the active set per particle according to its own normalized lifetime.
    for phase in range(3):
        rgb = sample(emitter["colorOverLifetime"], (phase + 0.5) / 3)[:3]
        rgb *= np.asarray(emitter["startColor"]["color"][:3]) * mat["floats"]["_TintColorIntensity"]
        doc["materials"].append(dict(name=f"Ember {phase}", emissiveFactor=rgb.tolist(), doubleSided=True,
                                     pbrMetallicRoughness=dict(baseColorFactor=[*rgb, 1], metallicFactor=0)))
        ids = np.zeros((len(points), 4), dtype=np.uint16)
        for i, (positions, rotations, sizes) in enumerate(particles):
            ids[i * 6:i * 6 + 6, 0] = len(joints)
            node = len(doc["nodes"])
            joints.append(node)
            doc["nodes"][0]["children"].append(node)
            doc["nodes"].append(dict(name=f"Ember_{phase}_{i}"))
            scales = [np.maximum(dims, 1e-5) if phase <= age * 3 < phase + 1 else (1e-5,) * 3
                      for age, dims in sizes]
            add_track(buffer, animation, node, times, positions, rotations, scales)
        attributes = dict(POSITION=pos, NORMAL=normal, JOINTS_0=buffer.accessor(ids, integer=True), WEIGHTS_0=weights)
        primitives.append(dict(attributes=attributes, indices=triangles, material=phase))
    if maps:
        from effect_layers import append_layers
        append_layers(staging / "effects", maps, buffer, buffer, joints, primitives, False, particles, times)
    doc["skins"] = [dict(joints=joints, skeleton=0,
                         inverseBindMatrices=buffer.accessor([np.eye(4).flatten()] * len(joints)))]
    out = staging / "asset/arena_contact"
    out.mkdir()
    write_glb(out / "contact.glb", doc, buffer.data)
    (out / "asset.toml").write_text('id = "arena_contact"\nname = "Contact"\ntype = "pbr"\nmodel = "contact.glb"\n',
                                     encoding="utf-8")
    with (staging / "scenes/arena.scene.toml").open("a", encoding="utf-8") as scene:
        scene.write("""
[[node]]
uid = "62fdbac7-34da-4ed3-b238-5d774d092b14"
name = "Contact"
asset = "arena_contact"
script = "scripts_assemble.dll:training_arena.contact_effect"
position = [0, -20, 0]
""")
    print(f'Baked {count} particles from {preset.name} ({len(times)} frames).')
