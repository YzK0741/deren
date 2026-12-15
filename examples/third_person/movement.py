"""Build synchronized gait samples for the arena's seekable glTF player."""
import json
import math

import numpy as np

from arena_visuals import Buffer, animation_views
from motion_glb import accessor_values

GAITS = ("idle", "walk", "run", "sprint")
# A multiple of the source cycles' 64, 40 and 32 intervals.
PHASES = 640


def tuning(source):
    settings = json.loads((source / "_global/movement.json").read_text(encoding="utf-8-sig"))["settings"]["Default"]
    character = json.loads((source / "battle.json").read_text(encoding="utf-8-sig"))["movement"]["data"]
    values = [[0, 0, 0, 0]]
    for gait in GAITS[1:]:
        prefix = "_" + gait
        speed = settings[prefix + "Speed"] * character.get(prefix + "SpeedMultiplier", 1)
        if speed <= values[-1][0]:
            raise ValueError("Expected strictly increasing gait speeds")
        values.append([speed, settings[prefix + "Acceleration"], settings[prefix + "Friction"],
                       settings["_rotationSmoothTime" + gait.title()]])
    curve = settings["_rotationSmoothMultiplierByMoveTime"]["m_Curve"]
    if any(k["weightedMode"] for k in curve):
        raise ValueError("Expected unweighted ground turn keys")
    return values, settings["_maxDeceleration"], settings["_noInputFriction"], curve


def resample(clock, values, duration, rotation):
    # SG_TimeRef is linear from 0 to 1 on the three supplied Lady cycles.
    sample = np.arange(PHASES) * (duration / PHASES)
    if len(clock) == 1:
        return np.repeat(values, PHASES, axis=0)
    right = np.clip(np.searchsorted(clock, sample), 1, len(clock) - 1)
    left = right - 1
    u = np.clip((sample - clock[left]) / (clock[right] - clock[left]), 0, 1)[:, None]
    a, b = values[left], values[right]
    if not rotation:
        return a + (b - a) * u
    dots = (a * b).sum(axis=1, keepdims=True)
    b = np.where(dots < 0, -b, b)
    theta = np.arccos(np.clip(abs(dots), 0, 1))
    # The common sine denominator cancels on normalization.
    q = np.where(theta < 1e-5, a + u * (b - a), a * np.sin((1-u)*theta) + b * np.sin(u*theta))
    return q / np.linalg.norm(q, axis=1, keepdims=True)


def stage_movement(source, path, generated):
    doc = json.loads(path.read_text(encoding="utf-8"))
    gait, decel, drag, curve = tuning(source)
    views = animation_views(doc, path)
    clips = {a["name"]: a for a in doc["animations"]}
    inputs = {}
    layers, durations = [], []
    for name in GAITS:
        clip = clips[name]
        tracks = {}
        for c in clip["channels"]:
            sample = clip["samplers"][c["sampler"]]
            if sample.get("interpolation", "LINEAR") != "LINEAR":
                raise ValueError("The gait sampler requires linear animation tracks")
            key = c["target"]["node"], c["target"]["path"]
            if sample["input"] not in inputs:
                inputs[sample["input"]] = np.array(list(accessor_values(doc, views, sample["input"]))).ravel()
            tracks[key] = (inputs[sample["input"]], sample["output"])
        durations.append(max(float(clock[-1]) for clock, _ in tracks.values()))
        layers.append(tracks)

    # Each four-key row contains the same stride phase. The runtime seeks
    # within that row, letting the native player interpolate TRS by speed.
    storage = Buffer(doc, index=len(doc["buffers"]))
    clip = dict(name="locomotion", samplers=[], channels=[])
    doc["animations"].append(clip)
    clock = storage.accessor(np.arange(PHASES * 4).reshape(-1, 1), bounds=True)
    single = storage.accessor([[0.0]], bounds=True)
    for key in sorted(set().union(*layers)):
        node, prop = key
        rotation = prop == "rotation"
        samples = []
        for tracks, duration in zip(layers, durations, strict=True):
            if key in tracks:
                times, output = tracks[key]
                values = np.array(list(accessor_values(doc, views, output)))
            else:
                default = dict(rotation=[0, 0, 0, 1], translation=[0]*3, scale=[1]*3)
                times, values = np.array([0]), np.array([doc["nodes"][node].get(prop, default[prop])])
            samples.append(resample(times, values, duration, rotation))
        rows = np.stack(samples, axis=1).reshape(PHASES * 4, -1)
        if rotation:
            signs = np.where((rows[1:] * rows[:-1]).sum(axis=1) < 0, -1, 1)
            rows[1:] *= np.cumprod(signs)[:, None]
        constant = np.max(abs(rows - rows[0])) < 1e-7
        output = storage.accessor(rows[:1] if constant else rows)
        clip["channels"].append(dict(sampler=len(clip["samplers"]), target=dict(node=node, path=prop)))
        clip["samplers"].append(dict(input=single if constant else clock, output=output, interpolation="LINEAR"))
    binary = path.with_name("locomotion.bin")
    binary.write_bytes(storage.data)
    doc["buffers"].append(dict(uri=binary.name, byteLength=len(storage.data)))
    path.write_text(json.dumps(doc, separators=(",", ":")), encoding="utf-8")

    def literal(x):
        if not math.isfinite(x):
            raise ValueError("Non-finite movement parameter")
        return f"{float(x):.9g}F"

    def args(values):
        return ", ".join(map(literal, values))

    entries = [f"new({args([*g, d])})" for g, d in zip(gait, durations, strict=True)]
    keys = ["new(" + args(k[field] for field in ("time", "value", "inSlope", "outSlope")) + ")" for k in curve]
    generated.write_text(f"""namespace training_arena;
public sealed partial class player_controller {{
    partial void load_motion() {{
        gaits = [{', '.join(entries)}];
        turn_keys = [{', '.join(keys)}];
        brake = {literal(decel)};
        drag = {literal(drag)};
        phase_count = {PHASES};
    }}
}}
""", encoding="utf-8")
    print(f"Movement speeds {args(g[0] for g in gait)}. Durations {args(durations)}. {PHASES} phases.")
