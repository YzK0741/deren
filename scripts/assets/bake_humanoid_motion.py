"""Bake locally supplied Humanoid clips to Deren's motion-only glTF format."""

import argparse
from bisect import bisect_right
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib
from _ctypes import FreeLibrary

from convert_mmd_motion import binding_nodes, from_to, inverse, multiply, normalize, read_model, rotate, slerp
from motion_glb import accessor_values, motion_decoder, open_glb


IDENTITY = (0.0, 0.0, 0.0, 1.0)
ZERO = (0.0, 0.0, 0.0)
FPS = 60
CLIPS = {"idle": "idle_loop_additive_Cloth", "walk": "walk_loop_entry_pose", "strike": "battle_attack_01"}

# Avatar joint axes are twist, secondary swing, primary swing.
MUSCLES = {
    "Spine": ("Spine", "Twist Left-Right", "Left-Right", "Front-Back"),
    "Spine1": ("Chest", "Twist Left-Right", "Left-Right", "Front-Back"),
    "Spine2": ("UpperChest", "Twist Left-Right", "Left-Right", "Front-Back"),
    "Neck": ("Neck", "Turn Left-Right", "Tilt Left-Right", "Nod Down-Up"),
    "Head": ("Head", "Turn Left-Right", "Tilt Left-Right", "Nod Down-Up"),
}
for side, label in (("L", "Left"), ("R", "Right")):
    for bone, part, x, y, z in (
        ("Clavicle", "Shoulder", None, "Front-Back", "Down-Up"),
        ("UpperArm", "Arm", "Twist In-Out", "Front-Back", "Down-Up"),
        ("Forearm", "Forearm", "Twist In-Out", None, "Stretch"),
        ("Hand", "Hand", None, "In-Out", "Down-Up"),
        ("Thigh", "Upper Leg", "Twist In-Out", "In-Out", "Front-Back"),
        ("Calf", "Lower Leg", "Twist In-Out", None, "Stretch"),
        ("Foot", "Foot", None, "Twist In-Out", "Up-Down"),
        ("Toe0", "Toes", None, "Up-Down", None),
    ):
        MUSCLES[f"{side}_{bone}"] = (f"{label} {part}", x, y, z)


def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def subtract(a, b):
    return tuple(x - y for x, y in zip(a, b))


def scale(v, s):
    return tuple(x * s for x in v)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def reflect(rotation):
    x, y, z, w = rotation
    return (x, -y, -z, w)


def hierarchy(nodes):
    parents = {j: i for i, n in enumerate(nodes) for j in n.get("children", [])}

    def path(i):
        name = nodes[i]["name"]
        return path(parents[i]) + "/" + name if i in parents else name

    keys = [path(i).split("/", 1)[-1] for i in range(len(nodes))]
    if len(set(keys)) != len(nodes):
        raise ValueError("Duplicate relative skeleton paths")
    return parents, {name: i for i, name in enumerate(keys)}


def sampler(document, views, animation, index):
    entry = animation["samplers"][index]
    if entry.get("interpolation", "LINEAR") != "LINEAR":
        raise ValueError("Only LINEAR animation samplers are supported")
    times = [row[0] for row in accessor_values(document, views, entry["input"])]
    values = list(accessor_values(document, views, entry["output"]))
    if not times or len(times) != len(values) or any(a >= b for a, b in zip(times, times[1:])):
        raise ValueError(f"Invalid sampler timeline at index {index}")

    def sample(t):
        index = bisect_right(times, t)
        if index == 0:
            return values[0]
        if index == len(times):
            return values[-1]
        weight = (t - times[index - 1]) / (times[index] - times[index - 1])
        a, b = values[index - 1:index + 1]
        return slerp(a, b, weight) if len(a) == 4 else add(a, scale(subtract(b, a), weight))

    return sample, times[-1]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def reflect_position(position):
    return (-position[0], position[1], position[2])


def muscle_rotation(axes, names, values):
    tangent = []
    for index, name in enumerate(names):
        value = values[name] if name else 0.0
        limit = axes["limitMax"][index] if value >= 0 else -axes["limitMin"][index]
        tangent.append(math.tan(0.5 * axes["sgn"][index] * limit * value))
    x, y, z = tangent
    swing_twist = normalize((x, y + x * z, z - x * y, 1.0))
    return normalize(multiply(multiply(axes["preQ"], swing_twist), inverse(axes["postQ"])))


def avatar_world_pose(skeleton, locals_):
    world = []
    for node, (position, rotation) in zip(skeleton, locals_, strict=True):
        if node["parent"] >= 0:
            parent_position, parent_rotation = world[node["parent"]]
            position = add(parent_position, rotate(parent_rotation, position))
            rotation = multiply(parent_rotation, rotation)
        world.append((position, normalize(rotation)))
    return world


def avatar_body_frame(skeleton, world, human_bones):
    center = ZERO
    for bone in human_bones.values():
        index = bone["skeletonIndex"]
        if index < 0 or not bone["mass"]:
            continue
        position, rotation = world[index]
        axes = skeleton[index].get("axes")
        if axes:
            axis = multiply(rotation, axes["postQ"])
            position = add(position, rotate(axis, (0.5 * axes["length"], 0.0, 0.0)))
        center = add(center, scale(position, bone["mass"]))

    left_leg, right_leg, left_arm, right_arm = (
        world[human_bones[bone]["skeletonIndex"]][0] for bone in (1, 2, 14, 15)
    )
    up = normalize(subtract(add(left_arm, right_arm), add(left_leg, right_leg)))
    across = add(subtract(right_leg, left_leg), subtract(right_arm, left_arm))
    forward = normalize(cross(across, up))
    right = cross(up, forward)
    lean = from_to((0, 1, 0), up)
    tilted_right = rotate(lean, (1, 0, 0))
    half_twist = 0.5 * math.atan2(dot(up, cross(tilted_right, right)), dot(tilted_right, right))
    twist = (*scale(up, math.sin(half_twist)), math.cos(half_twist))
    return center, normalize(multiply(twist, lean))


def solve_avatar_pose(avatar, binding, values, body_position, body_rotation, rest, rest_body, human_bones):
    skeleton = avatar["skeleton"]
    locals_ = list(rest)
    for index, node in enumerate(skeleton):
        joint = node["path"].rsplit("/", 1)[-1].removeprefix("Bip001_")
        if joint not in MUSCLES:
            continue
        prefix, *components = MUSCLES[joint]
        names = [prefix + " " + key if key else None for key in components]
        locals_[index] = (rest[index][0], muscle_rotation(node["axes"], names, values))

    # The authored root describes the body center and facing, rather than the hips.
    world = avatar_world_pose(skeleton, locals_)
    center, facing = avatar_body_frame(skeleton, world, human_bones)
    rest_center, rest_facing = rest_body
    center = add(subtract(center, rest_center), avatar["rootX"][:3])
    facing = multiply(facing, inverse(rest_facing))
    correction = multiply(body_rotation, inverse(facing))
    hips = human_bones[0]["skeletonIndex"]
    hip_position, hip_rotation = world[hips]
    parent_position, parent_rotation = world[skeleton[hips]["parent"]]
    inv_parent = inverse(parent_rotation)
    position = add(scale(body_position, avatar["scale"]), rotate(correction, subtract(hip_position, center)))
    locals_[hips] = (rotate(inv_parent, subtract(position, parent_position)),
                    normalize(multiply(inv_parent, multiply(correction, hip_rotation))))

    result = {}
    for index, (node, bind) in enumerate(zip(skeleton, binding["nodes"], strict=True)):
        parent = node["parent"]
        if parent < 0:
            continue
        position, rotation = locals_[index] if index == hips else (bind["local"]["translation"], locals_[index][1])
        if not node.get("axes"):
            rotation = bind["local"]["rotation"]
        frame = bind["frame"]
        parent_frame = binding["nodes"][parent]["frame"]
        rotation = reflect(rotation)
        position = add(reflect_position(position), rotate(rotation, frame["translation"]))
        parent_inverse = inverse(parent_frame["rotation"])
        result[node["path"]] = (
            rotate(parent_inverse, subtract(position, parent_frame["translation"])),
            normalize(multiply(parent_inverse, multiply(rotation, frame["rotation"]))),
        )
    return result


def world_pose(nodes, parents, tracks, frame):
    world = {}

    def bind(i):
        if i not in world:
            offset, basis = bind(parents[i]) if i in parents else (ZERO, IDENTITY)
            n = nodes[i]
            positions = tracks.get((i, "translation"))
            rotations = tracks.get((i, "rotation"))
            p = positions[frame] if positions is not None else n.get("translation", ZERO)
            q = rotations[frame] if rotations is not None else n.get("rotation", IDENTITY)
            world[i] = add(offset, rotate(basis, p)), multiply(basis, q)
        return world[i]

    for i in range(len(nodes)):
        bind(i)
    return world


def correct_feet(nodes, parents, target_paths, tracks, goals, ankle_rotations=None, shared=False):
    """Match ankle goals in the model frame without changing either segment length."""
    ids = {side: [next(i for key, i in target_paths.items() if key.endswith(f"/Bip001_{side}_{part}"))
                  for part in ("Thigh", "Calf", "Foot")] for side in ("L", "R")}
    rest = world_pose(nodes, parents, {}, 0)
    neutral_lateral = {side: rest[leg[-1]][0][0] for side, leg in ids.items()}
    low = {side: min(p[1] for p in path) for side, path in goals.items()}
    center = {
        side: (sum(p[0] for p in path) / len(path), (min(p[2] for p in path) + max(p[2] for p in path)) / 2)
        for side, path in goals.items()
    }
    report = {side: {"goal": [], "before": [], "after": []} for side in ids}
    root_i = target_paths["Root/Bip001"]
    root_positions = tracks[root_i, "translation"]
    targets, drops, chains = [], [], []
    for frame in range(len(goals["L"])):
        before = world_pose(nodes, parents, tracks, frame)
        desired_by_side = {}
        chain = {}
        for side, (thigh, calf, ankle) in ids.items():
            gx, gy, gz = goals[side][frame]
            desired = (gx, gy, gz) if ankle_rotations is not None else (neutral_lateral[side] + gx - center[side][0],
                       rest[ankle][0][1] + gy - low[side], rest[ankle][0][2] + gz - center[side][1])
            if shared:
                # The common goals describe sole contact, not the ankle in flight.
                # Follow the retargeted swing and constrain the support foot only.
                foot = before[ankle][0]
                u = min(1.0, (gy - low[side]) / .12)
                flight = u * u * (3 - 2 * u)
                ground = (desired[0], desired[1], gz)
                _, y, z = add(ground, scale(subtract(foot, ground), flight))
                desired = (ground[0], y, z)
            desired_by_side[side] = desired
            hip, knee, foot = (before[i][0] for i in (thigh, calf, ankle))
            chain[side] = hip, math.dist(hip, knee) + math.dist(knee, foot) - .008
            report[side]["before"].append(foot)
        targets.append(desired_by_side)
        chains.append(chain)

    period = max(1, len(targets) - 1)
    if shared:
        # Filter the fore/aft path across toe-off. A symmetric kernel preserves
        # constant stance velocity and keeps the vertical ground contact intact.
        for side in ids:
            path = [row[side][2] for row in targets]
            for _ in range(2):
                path = [(path[(i-1) % period] + 2 * z + path[(i+1) % period]) / 4
                        for i, z in enumerate(path)]
            for row, z in zip(targets, path, strict=True):
                row[side] = (*row[side][:2], z)

    for row, chain in zip(targets, chains, strict=True):
        pelvis_drop = 0.0
        for side, (hip, length) in chain.items():
            dx, _, dz = subtract(row[side], hip)
            available_y = math.sqrt(max(0.0, length * length - dx * dx - dz * dz))
            pelvis_drop = max(pelvis_drop, hip[1] - row[side][1] - available_y)
        drops.append(min(pelvis_drop, .16))

    # Ease the release of the reach limit at toe-off. Never lift the pelvis
    # beyond reach. The final sample duplicates the first on this loop.
    for _ in range(10):
        drops = [max(d, .25 * drops[(i - 1) % period] + .5 * d + .25 * drops[(i + 1) % period])
                 for i, d in enumerate(drops)]
    for frame, desired_by_side in enumerate(targets):
        root_positions[frame] = add(root_positions[frame], (0, -drops[frame], 0))
        adjusted = world_pose(nodes, parents, tracks, frame)
        for side, (thigh, calf, ankle) in ids.items():
            hip, _ = adjusted[thigh]
            knee, _ = adjusted[calf]
            foot, old_ankle = adjusted[ankle]
            desired = desired_by_side[side]
            upper, lower = math.dist(hip, knee), math.dist(knee, foot)
            ray = subtract(desired, hip)
            length = math.sqrt(dot(ray, ray))
            if length < 1e-6 or min(upper, lower) < 1e-6:
                raise ValueError("Degenerate hip, knee, or ankle chain")
            axis = scale(ray, 1 / length)
            reach = max(abs(upper - lower) + .001, min(upper + lower - .001, length))
            along = (upper * upper - lower * lower + reach * reach) / (2 * reach)
            # The source knee belongs to the pre-IK ankle. Projecting it onto
            # the new ray can send a nearly straight knee across the other leg.
            # Walk goals are in model space, with +Z along the stride.
            pole = (math.copysign(.045, neutral_lateral[side]), 0, 1)
            bend = subtract(pole, scale(axis, dot(pole, axis)))
            if shared:
                # A tucked heel may align the hip-ankle ray with forward.
                # Keep the hinge in the sagittal plane through that singularity.
                bend = (0, axis[2], -axis[1])
            knee_new = add(add(hip, scale(axis, along)),
                           scale(normalize(bend), math.sqrt(max(0.0, upper * upper - along * along))))
            foot_new = add(hip, scale(axis, reach))
            # Swing both segments from the same bind pose to avoid carrying
            # independent axial twists into a single knee hinge.
            thigh_bind = subtract(rest[calf][0], rest[thigh][0])
            calf_bind = subtract(rest[ankle][0], rest[calf][0])
            thigh_world = multiply(from_to(thigh_bind, subtract(knee_new, hip)), rest[thigh][1])
            calf_world = multiply(from_to(calf_bind, subtract(foot_new, knee_new)), rest[calf][1])
            if ankle_rotations is not None:
                old_ankle = ankle_rotations[side][frame]
            for bone, parent_pose, pose in ((thigh, adjusted[parents[thigh]][1], thigh_world),
                                            (calf, thigh_world, calf_world), (ankle, calf_world, old_ankle)):
                tracks[bone, "rotation"][frame] = normalize(multiply(inverse(parent_pose), pose))
            report[side]["goal"].append(desired)
            report[side]["after"].append(foot_new)
    return report


def body_sampler(document, views, animation, human):
    root_translation, _ = sampler(document, views, animation, human["root"]["translation"])
    root_rotation, _ = sampler(document, views, animation, human["root"]["rotation"])
    motion_translation, _ = sampler(document, views, animation, human["motion"]["translation"])
    motion_rotation, _ = sampler(document, views, animation, human["motion"]["rotation"])

    def sample(t):
        inv_motion = inverse(motion_rotation(t))
        position = rotate(inv_motion, subtract(root_translation(t), motion_translation(t)))
        return position, normalize(multiply(inv_motion, root_rotation(t)))

    return sample


def walk_reference_offsets(decoder, idle_source, samples, times, body_sample):
    document, payload = open_glb(idle_source)
    views = decoder.unpack(document, payload)
    animation, = document["animations"]
    idle_human = animation["extras"]["HGRP_humanoid"]
    idle = idle_human["muscles"]
    offsets = {}
    for key, (read, _) in samples.items():
        if key.startswith(("Left Upper Leg ", "Right Upper Leg ", "Left Lower Leg ", "Right Lower Leg ",
                           "Left Foot ", "Right Foot ", "Left Toes ", "Right Toes ")):
            continue
        idle_read, _ = sampler(document, views, animation, idle[key])
        mean = sum(read(t)[0] for t in times[:-1]) / (len(times) - 1)
        offsets[key] = idle_read(0)[0] - mean
    # Preserve the cycle's body motion around a neutral stance. This local
    # proxy clip was authored with the upper body in a held-hand pose.
    mean_rotation = body_sample(times[0])[1]
    for i, t in enumerate(times[1:-1], start=2):
        mean_rotation = slerp(mean_rotation, body_sample(t)[1], 1 / i)
    idle_rotation = body_sampler(document, views, animation, idle_human)(0)[1]
    return offsets, multiply(idle_rotation, inverse(mean_rotation))


class GaitLayer:
    """Sample the character layer at the normalized phase of a shared cycle."""

    def __init__(self, decoder, file, avatar, base, duration):
        self.doc, data = open_glb(file)
        self.views = decoder.unpack(self.doc, data)
        self.anim, = self.doc["animations"]
        extras = self.anim["extras"]
        self.ref = extras["HGRP_additiveReference"]
        human = extras["HGRP_humanoid"]
        if human["avatar"] != avatar["name"] or human["muscles"].keys() != base["muscles"].keys():
            raise ValueError("Incompatible personality layer")
        self.body = body_sampler(self.doc, self.views, self.anim, human)
        self.muscles = {key: sampler(self.doc, self.views, self.anim, index)
                        for key, index in human["muscles"].items()}
        self.rate = max(end for _, end in self.muscles.values()) / duration

    def apply(self, t, weight, values, position, rotation):
        t *= self.rate
        for key, (read, _) in self.muscles.items():
            values[key] += weight * (read(t)[0] - self.ref["muscles"][key])
        p, q = self.body(t)
        root = self.ref["root"]
        delta = multiply(inverse(root["rotation"]), q)
        return (add(position, scale(subtract(p, root["translation"]), weight)),
                normalize(multiply(rotation, slerp(IDENTITY, delta, weight))))

    def apply_nodes(self, nodes, target_paths, tracks, times, weights):
        refs = {row["node"]: row for row in self.ref["nodes"]}
        _, paths = hierarchy(self.doc["nodes"])
        names = {i: path for path, i in paths.items()}
        for channel in self.anim["channels"]:
            entry = channel["target"]
            path, prop = names[entry["node"]], entry["path"]
            if path not in refs or path not in target_paths or prop not in ("rotation", "translation"):
                continue
            i = target_paths[path]
            read, _ = sampler(self.doc, self.views, self.anim, channel["sampler"])
            default = nodes[i].get(prop, IDENTITY if prop == "rotation" else ZERO)
            rows = tracks.setdefault((i, prop), [default] * len(times))
            ref = refs[path][prop]
            for frame, (t, weight) in enumerate(zip(times, weights, strict=True)):
                value = read(t * self.rate)
                if prop == "rotation":
                    delta = multiply(inverse(ref), value)
                    rows[frame] = normalize(multiply(rows[frame], slerp(IDENTITY, delta, weight)))
                else:
                    rows[frame] = add(rows[frame], scale(subtract(value, ref), weight))


def bake(decoder, source, avatar, binding, nodes, parents, target_paths, name, use_ik, walk_reference=None, overlay=None):
    document, payload = open_glb(source)
    views = decoder.unpack(document, payload)
    animation, = document["animations"]
    extras = animation["extras"]
    human = extras["HGRP_humanoid"]
    # Shared Lady cycles are authored on Aurora. Only the named muscle
    # channels and matching auxiliary node paths transfer to the target.
    expected = "SK_actor_aurora_01Avatar" if overlay else avatar["name"]
    if human["avatar"] != expected or avatar["name"] != binding["avatar"]:
        raise ValueError("Clip and binding declare different Avatars")
    if "HGRP_additiveReference" in extras:
        raise ValueError("An additive clip needs a separately supplied base animation")
    samples = {key: sampler(document, views, animation, index) for key, index in human["muscles"].items()}
    defaults = dict(zip(samples, binding["defaults"]["muscles"], strict=True))
    duration = max(end for _, end in samples.values())
    frames = max(1, round(duration * FPS))
    times = [duration * frame / frames for frame in range(frames + 1)]
    tracks = {}
    layer = None
    if overlay:
        layer = GaitLayer(decoder, overlay, avatar, human, duration)
        weight_hash = zlib.crc32(b"LoopBodyAddWeight")
        weight_index = next((p["sampler"] for p in extras.get("HGRP_parameters", []) if p["hash"] == weight_hash), None)
        weights = [1.0] * len(times)
        if weight_index is not None:
            curve, _ = sampler(document, views, animation, weight_index)
            weights = [max(0, min(1, 1 - curve(t)[0])) for t in times]
    sample_body = body_sampler(document, views, animation, human)
    offsets, facing_offset = ({}, IDENTITY)
    if walk_reference is not None:
        offsets, facing_offset = walk_reference_offsets(decoder, walk_reference, samples, times, sample_body)
    skeleton = {node["path"]: node for node in avatar["skeleton"]}
    if tuple(skeleton) != tuple(node["path"] for node in binding["nodes"]):
        raise ValueError("Avatar binding paths do not match the skeleton")
    if any(node["tPose"][7:] != [1.0, 1.0, 1.0] for node in avatar["skeleton"]):
        raise ValueError("Only unit-scale Avatar bones are supported")
    rest = [(node["tPose"][:3], node["tPose"][3:7]) for node in avatar["skeleton"]]
    human_bones = {bone["humanBone"]: bone for bone in avatar["humanBones"]}
    rest_body = avatar_body_frame(avatar["skeleton"], avatar_world_pose(avatar["skeleton"], rest), human_bones)
    neutral = binding["defaults"]["root"]
    default_pose = solve_avatar_pose(avatar, binding, defaults, neutral["translation"], neutral["rotation"],
                                     rest, rest_body, human_bones)
    rotation_offsets = {
        path: multiply(nodes[target_paths[path]].get("rotation", IDENTITY), inverse(rotation))
        for path, (_, rotation) in default_pose.items()
    }
    hips_path = avatar["skeleton"][human_bones[0]["skeletonIndex"]]["path"]
    hips_node = target_paths[hips_path]
    hip_offset = subtract(nodes[hips_node].get("translation", ZERO), default_pose[hips_path][0])
    for frame, t in enumerate(times):
        body_position, body_rotation = sample_body(t)
        body_rotation = normalize(multiply(facing_offset, body_rotation))
        values = {key: read(t)[0] + offsets.get(key, 0.0) for key, (read, _) in samples.items()}
        if layer:
            body_position, body_rotation = layer.apply(t, weights[frame], values, body_position, body_rotation)
        pose = solve_avatar_pose(avatar, binding, values, body_position, body_rotation, rest, rest_body, human_bones)
        for path, (position, rotation) in pose.items():
            node = target_paths[path]
            rotation = normalize(multiply(rotation_offsets[path], rotation))
            tracks.setdefault((node, "rotation"), []).append(rotation)
            if path == hips_path:
                tracks.setdefault((hips_node, "translation"), []).append(add(position, hip_offset))

    _, source_paths = hierarchy(document["nodes"])
    by_index = {i: path for path, i in source_paths.items()}
    for channel in animation["channels"]:
        entry = channel["target"]
        i, prop = entry["node"], entry["path"]
        path = by_index[i]
        target = target_paths.get(path)
        if target is None or path in skeleton or prop not in ("translation", "rotation"):
            continue
        default = IDENTITY if prop == "rotation" else ZERO
        before = document["nodes"][i].get(prop, default)
        after = nodes[target].get(prop, default)
        read, _ = sampler(document, views, animation, channel["sampler"])
        if prop == "rotation":
            correction = multiply(after, inverse(before))
            tracks[target, prop] = [normalize(multiply(correction, read(t))) for t in times]
        else:
            offset = subtract(after, before)
            tracks[target, prop] = [add(read(t), offset) for t in times]

    report = None
    if layer:
        layer.apply_nodes(nodes, target_paths, tracks, times, weights)
        for rows in tracks.values():
            rows[-1] = rows[0]
    if use_ik and (name == "walk" or layer):
        root_translation, _ = sampler(document, views, animation, human["root"]["translation"])
        root_rotation, _ = sampler(document, views, animation, human["root"]["rotation"])
        goals = {}
        for side, key in (("L", "LeftFoot"), ("R", "RightFoot")):
            read, _ = sampler(document, views, animation, human["goals"][key]["translation"])
            goals[side] = []
            for t in times:
                p = scale(add(root_translation(t), rotate(root_rotation(t), read(t))), avatar["scale"])
                goals[side].append((-p[0], p[1], p[2]))
        if layer:
            for path in goals.values():
                path[-1] = path[0]
        report = correct_feet(nodes, parents, target_paths, tracks, goals, shared=layer is not None)
    return times, tracks, report


def run_step(phase, stride):
    """Ankle forward, lift and pitch. Stance cancels controller travel."""
    speed = -stride
    # Cubic keys use derivatives per cycle. Match both sides at touchdown.
    keys = [
        (0, (.34, 0, -5), (speed, 0, 0)),
        (.10, (.34 - .10 * stride, 0, 0), (speed, 0, 0)),
        (.24, (.34 - .24 * stride, 0, 0), (speed, 0, 0)),
        (.32, (.34 - .32 * stride, .036, 26), (speed, .85, 380)),
        (.43, (-.54, .21, 65), (0, 1.7, 180)),
        (.55, (-.38, .34, 70), (2.6, 0, -110)),
        (.72, (.09, .23, 27), (3.0, -.86, -300)),
        (.85, (.40, .105, -3), (1.1, -1.05, -100)),
        (.92, (.44, .04, -8), (0, -.9, 0)),
        (1, (.34, 0, -5), (speed, 0, 0)),
    ]
    for (a, start, da), (b, end, db) in zip(keys, keys[1:]):
        if phase <= b:
            t = (phase - a) / (b - a)
            blend = t * t * (3 - 2 * t)
            return add(add(scale(start, 1 - blend), scale(end, blend)),
                       scale(add(scale(da, 1 - t), scale(db, -t)), (b - a) * t * (1 - t)))
    raise ValueError("Invalid stride phase")


def bake_run(decoder, source, nodes, parents, target_paths, idle, avatar, binding):
    doc, payload = open_glb(source)
    views = decoder.unpack(doc, payload)
    animation, = doc["animations"]
    extras = animation["extras"]
    human = extras["HGRP_humanoid"]
    if human["avatar"] != avatar["name"]:
        raise ValueError("Run layer and binding declare different Avatars")
    refs = {row["node"]: row for row in extras["HGRP_additiveReference"]["nodes"]}
    _, duration = sampler(doc, views, animation, human["root"]["translation"])
    frames = round(duration * FPS)
    times = [duration * frame / frames for frame in range(frames + 1)]
    tracks = {key: [rows[0]] * len(times) for key, rows in idle.items()}
    # Apply secondary movement relative to the supplied additive reference.
    _, paths = hierarchy(doc["nodes"])
    names = {i: path for path, i in paths.items()}
    for channel in animation["channels"]:
        target = channel["target"]
        path = names[target["node"]]
        bone = target_paths.get(path)
        if bone is None or target["path"] != "rotation" or path not in refs:
            continue
        name = nodes[bone]["name"].lower()
        if "_finger" not in name and not name.startswith(("hair_", "dress_", "spring_", "l_bone_", "r_bone_")):
            continue
        read, _ = sampler(doc, views, animation, channel["sampler"])
        base = idle[bone, "rotation"][0] if (bone, "rotation") in idle else nodes[bone].get("rotation", IDENTITY)
        offset = multiply(base, inverse(refs[path]["rotation"]))
        rows = [normalize(multiply(offset, read(t))) for t in times]
        rows[-1] = rows[0]
        tracks[bone, "rotation"] = rows

    ids = {node["name"]: i for i, node in enumerate(nodes)}
    root = target_paths["Root/Bip001"]
    neutral = world_pose(nodes, parents, idle, 0)
    goals = {"L": [], "R": []}

    ankle_rotations = {"L": [], "R": []}

    def turn(axis, degrees):
        half = math.radians(degrees) / 2
        return (*scale(axis, math.sin(half)), math.cos(half))

    for frame in range(frames + 1):
        phase = (frame % frames) / frames
        angle = math.tau * phase
        swing = math.cos(angle + .48)
        bounce = -math.cos(2 * (angle - .14 * math.tau))
        tracks[root, "translation"][frame] = (.018 * math.cos(angle - .8), .957 + .05 * bounce, 0)
        pose = {}

        def orient(i, rotation):
            parent = parents[i]
            basis = pose.get(parent, neutral[parent][1])
            pose[i] = normalize(rotation)
            tracks[i, "rotation"][frame] = normalize(multiply(inverse(basis), pose[i]))

        for name, yaw, tilt in (("Pelvis", -8, 3), ("Spine", -3, 10), ("Spine1", 3, 15),
                                ("Spine2", 9, 18), ("Neck", 3, 8), ("Head", 1, 3)):
            i = ids["Bip001_" + name]
            delta = multiply(turn((0, 1, 0), yaw * swing), turn((1, 0, 0), tilt + bounce))
            orient(i, multiply(delta, neutral[i][1]))
        for side, sign in (("L", 1), ("R", -1)):
            prefix = "Bip001_" + side + "_"
            z, lift, pitch = run_step((phase + (0 if sign == 1 else .5)) % 1, 3.5 * duration)
            goals[side].append((sign * .074, .155 + lift, z))
            foot = ids[prefix + "Foot"]
            # The leg solve preserves this absolute ankle orientation.
            ankle_rotations[side].append(multiply(turn((1, 0, 0), pitch), neutral[foot][1]))
            clavicle, arm, elbow, hand = (ids[prefix + part] for part in ("Clavicle", "UpperArm", "Forearm", "Hand"))
            chest = ids["Bip001_Spine2"]
            pose[clavicle] = multiply(pose[chest], idle[clavicle, "rotation"][0])
            pump = sign * swing
            for bone, child, degrees, outward in ((arm, elbow, 22 + 45 * pump, .49),
                                                    (elbow, hand, -57 + 42 * pump, -.04 + .24 * pump)):
                direction = (sign * outward, -math.cos(math.radians(degrees)), -math.sin(math.radians(degrees)))
                bind = subtract(neutral[child][0], neutral[bone][0])
                orient(bone, multiply(from_to(bind, direction), neutral[bone][1]))

    # Convert local muscle differences to the bound joint axes. Keep a partial
    # overlay on the arm swing and use the full authored wrist movement.
    reference = extras["HGRP_additiveReference"]["muscles"]
    for node, bind in zip(avatar["skeleton"], binding["nodes"], strict=True):
        joint = node["path"].split("/")[-1].removeprefix("Bip001_")
        if joint not in MUSCLES or joint[2:] not in ("UpperArm", "Forearm", "Hand"):
            continue
        prefix, *components = MUSCLES[joint]
        keys = [prefix + " " + part if part else None for part in components]
        reads = {k: sampler(doc, views, animation, human["muscles"][k])[0] for k in keys if k}
        basis = bind["frame"]["rotation"]
        ref = multiply(reflect(muscle_rotation(node["axes"], keys, reference)), basis)
        rows = tracks[target_paths[node["path"]], "rotation"]
        weight = 1.0 if joint.endswith("_Hand") else .45
        for frame, time in enumerate(times[:-1]):
            values = {key: read(time)[0] for key, read in reads.items()}
            current = multiply(reflect(muscle_rotation(node["axes"], keys, values)), basis)
            delta = slerp(IDENTITY, multiply(inverse(ref), current), weight)
            rows[frame] = normalize(multiply(rows[frame], delta))
        rows[-1] = rows[0]
    report = correct_feet(nodes, parents, target_paths, tracks, goals, ankle_rotations)
    return times, tracks, report



def write_bundle(output, engine, model, nodes, roots, joints, baked):
    result = subprocess.run([str(engine), "--skeleton-hash", str(model)], cwd=output,
                            capture_output=True, text=True, check=True)
    fingerprint = next(line.partition("=")[2] for line in result.stdout.splitlines()
                       if line.startswith("skeleton_hash="))
    binary = bytearray()
    views, accessors, animations = [], [], []

    def accessor(rows):
        start = len(binary)
        width = len(rows[0])
        for row in rows:
            binary.extend(struct.pack("<" + "f" * width, *row))
        views.append({"buffer": 0, "byteOffset": start, "byteLength": len(binary) - start})
        entry = {"bufferView": len(views) - 1, "componentType": 5126, "count": len(rows),
                 "type": {1: "SCALAR", 3: "VEC3", 4: "VEC4"}[width]}
        if width == 1:
            entry.update(min=rows[0], max=rows[-1])
        accessors.append(entry)
        return len(accessors) - 1

    for name, (times, tracks, report) in baked.items():
        clock = accessor([(time,) for time in times])
        channels, samplers = [], []
        for (node, prop), rows in sorted(tracks.items()):
            if prop == "rotation":
                for i in range(1, len(rows)):
                    if dot(rows[i - 1], rows[i]) < 0:
                        rows[i] = scale(rows[i], -1)
            channels.append({"sampler": len(samplers), "target": {"node": node, "path": prop}})
            samplers.append({"input": clock, "output": accessor(rows), "interpolation": "LINEAR"})
        animations.append({"name": name, "channels": channels, "samplers": samplers})
        if report:
            (output / f"{name}-foot-trajectories.json").write_text(
                json.dumps({"time": times, "feet": report}, indent=2), encoding="utf-8")
            for side, samples in report.items():
                before = math.sqrt(sum(math.dist(x, y)**2 for x, y in zip(samples["goal"], samples["before"])) / len(times))
                after = math.sqrt(sum(math.dist(x, y)**2 for x, y in zip(samples["goal"], samples["after"])) / len(times))
                print(f"{side} ankle goal RMS: {before:.3f}m before IK, {after:.3f}m after IK")
        print(f"{name}: {len(times)} frames, {times[-1]:.3f}s, {len(channels)} channels")

    file = output / "motion.gltf"
    file.write_text(json.dumps({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": roots}],
                               "nodes": nodes, "buffers": [{"uri": "motion.bin", "byteLength": len(binary)}],
                               "bufferViews": views, "accessors": accessors, "animations": animations,
                               "extras": {"deren_motion": {"binding": "bip001-rest-v1",
                                                           "skeleton_hash": fingerprint, "joints": joints}}}),
                    encoding="utf-8")
    (output / "motion.bin").write_bytes(binary)
    subprocess.run([str(engine), "--verify-motion", str(model), str(file)], cwd=output, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--deren", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--legacy-walk", action="store_true", help="Use the earlier entry clip without foot IK")
    parser.add_argument("--clip", action="append", choices=[*CLIPS, "run", "sprint"])
    args = parser.parse_args()
    model, engine, output = args.model.resolve(), args.deren.resolve(), args.output.resolve()
    source = args.source.resolve()
    avatar = json.loads((source / "avatar.json").read_text(encoding="utf-8"))
    binding = json.loads((source / "avatar.binding.json").read_text(encoding="utf-8"))
    nodes, roots, joints = binding_nodes(read_model(model))
    parents, target_paths = hierarchy(nodes)
    run_source = source / "clips/A_actor_laevat_run_loop_additive.glb"
    shared = source / "_common/lady/clips"
    pairs = {gait: (shared / f"A_actor_lady_{gait}_loop.glb",
                    source / "clips" / f"A_actor_laevat_{gait}_loop_additive.glb")
             for gait in ("walk", "run", "sprint")}
    clips = args.clip or [*CLIPS, *(["run"] if run_source.exists() else []),
                          *(["sprint"] if all(f.exists() for f in pairs["sprint"]) else [])]
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="deren-motion-decoder-") as scratch:
        decoder = motion_decoder(args.cxx, Path(scratch))
        try:
            baked = {}
            for name in clips:
                if name in pairs and not (name == "walk" and args.legacy_walk) and (
                        name == "sprint" or all(f.exists() for f in pairs[name])):
                    file, overlay = pairs[name]
                    print(f"{name}: {file.name} + {overlay.name}")
                    baked[name] = bake(decoder, file, avatar, binding, nodes, parents, target_paths,
                                       name, use_ik=True, overlay=overlay)
                    continue
                if name == "run":
                    base = baked.get("idle") or bake(decoder, source / "clips/A_actor_laevat_idle_loop_additive_Cloth.glb",
                                                     avatar, binding, nodes, parents, target_paths, "idle", False)
                    baked[name] = bake_run(decoder, run_source, nodes, parents, target_paths, base[1], avatar, binding)
                    continue
                label = "walk_loop_entry" if name == "walk" and args.legacy_walk else CLIPS[name]
                file = source / "clips" / f"A_actor_laevat_{label}.glb"
                idle_source = source / "clips" / f"A_actor_laevat_{CLIPS['idle']}.glb"
                baked[name] = bake(decoder, file, avatar, binding, nodes, parents, target_paths, name,
                                   use_ik=not args.legacy_walk, walk_reference=idle_source if name == "walk" else None)
        finally:
            FreeLibrary(decoder.library._handle)
    write_bundle(output, engine, model, nodes, roots, joints, baked)


if __name__ == "__main__":
    main()
