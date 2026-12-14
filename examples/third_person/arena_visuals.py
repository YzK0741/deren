"""Add the local character's attachment to a staged copy, sharing the player's skeleton clock."""

from io import BytesIO
import json
from pathlib import Path
from urllib.parse import unquote
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts/assets"))
from bake_humanoid_motion import (IDENTITY, ZERO, add, dot, from_to, inverse, multiply, normalize, rotate,
                                  sampler, scale, subtract, world_pose)
from motion_glb import open_glb


def read(path):
    return json.loads(path.read_bytes())


def write_glb(path, doc, binary):
    doc["buffers"][0]["byteLength"] = len(binary)
    data = json.dumps(doc, separators=(",", ":")).encode()
    data += b" " * (-len(data) % 4)
    binary += bytes(-len(binary) % 4)
    with path.open("wb") as f:
        f.write(struct.pack("<4sIII4s", b"glTF", 2, 28 + len(data) + len(binary), len(data), b"JSON"))
        f.write(data)
        f.write(struct.pack("<I4s", len(binary), b"BIN\0"))
        f.write(binary)


class Buffer:
    def __init__(self, document, binary=b"", index=0):
        self.doc = document
        self.data = bytearray(binary)
        self.index = index

    def view(self, data):
        self.data.extend(bytes(-len(self.data) % 4))
        views = self.doc["bufferViews"]
        views.append({"buffer": self.index, "byteOffset": len(self.data), "byteLength": len(data)})
        self.data.extend(data)
        return len(views) - 1

    def accessor(self, rows, integer=False, bounds=False):
        values = np.asarray(rows, dtype="<u2" if integer else "<f4")
        count, width = values.shape
        if not count or not np.isfinite(values).all():
            raise ValueError("Invalid attachment data")
        entry = dict(bufferView=self.view(values.tobytes()), count=count,
                     componentType=5123 if integer else 5126,
                     type={1: "SCALAR", 2: "VEC2", 3: "VEC3", 4: "VEC4", 16: "MAT4"}[width])
        if bounds:
            entry.update(min=values.min(axis=0).tolist(), max=values.max(axis=0).tolist())
        self.doc["accessors"].append(entry)
        return len(self.doc["accessors"]) - 1

    def texture(self, image, name):
        image_bytes = BytesIO()
        image.save(image_bytes, format="PNG", compress_level=2)
        self.doc["images"].append(dict(name=name, mimeType="image/png", bufferView=self.view(image_bytes.getvalue())))
        self.doc["textures"].append({"source": len(self.doc["images"]) - 1})
        return {"index": len(self.doc["textures"]) - 1}


def decode(asset, tools, scratch):
    mesh, _ = open_glb(asset / (asset.name + ".glb"))
    textures = read(asset / "preset.json")["materials"][mesh["materials"][0]["name"]]["textures"]

    def texture(key):
        return asset.parent / "textures" / Path(textures[key]).name

    compressed = [v["extensions"]["EXT_meshopt_compression"] for v in mesh["bufferViews"]]
    config = {"viewList": compressed, "input": str(asset / (asset.name + ".glb"))}
    (scratch / "decode.json").write_text(json.dumps(config), encoding="utf-8")
    subprocess.run(["node", str(Path(__file__).with_name("decode_assets.cjs")), str(tools), str(scratch),
                    str(texture("_BaseMap")), str(texture("_BumpMap"))], check=True)

    def pixels(i, key):
        with texture(key).open("rb") as f:
            dimensions = struct.unpack_from("<II", f.read(28), 20)
        return Image.frombytes("RGBA", dimensions, (scratch / f"{i}.rgba").read_bytes())

    def values(index):
        a = mesh["accessors"][index]
        kind = {5121: "u1", 5122: "<i2", 5123: "<u2", 5126: "<f4"}[a["componentType"]]
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        view = a["bufferView"]
        data = (scratch / f"{view}.bin").read_bytes()
        rows = np.ndarray((a["count"], width), kind, buffer=data, offset=a.get("byteOffset", 0),
                          strides=(compressed[view]["byteStride"], np.dtype(kind).itemsize))
        if a.get("normalized"):
            rows = np.maximum(-1, rows.astype(np.float32) / np.iinfo(kind).max)
        return rows

    # The packed normal and tangent rows have padding beyond the accessor width.
    geometry = []
    for node in mesh["nodes"]:
        if "mesh" not in node:
            continue
        primitive, = mesh["meshes"][node["mesh"]]["primitives"]
        attrs = primitive["attributes"]
        geometry.append((values(primitive["indices"]), {k: values(attrs[k]) for k in
                         ("POSITION", "NORMAL", "TEXCOORD_0", "TANGENT")}))
    with Image.open(texture("_MetallicGlossMap")) as packed:
        return geometry, pixels(0, "_BaseMap"), pixels(1, "_BumpMap"), packed.convert("RGBA")


def add_materials(model, diffuse, normal, packed):
    # The source stores tangent XY, metallic in R, smoothness in A and a glow mask in albedo A.
    xy = np.asarray(normal, dtype=np.float32)[:, :, :2] / 127.5 - 1
    blue = np.sqrt(np.maximum(0, 1 - np.sum(xy * xy, axis=2))) * 127.5 + 127.5
    n = Image.merge("RGB", (*normal.split()[:2], Image.fromarray(blue.astype(np.uint8))))
    mr = Image.merge("RGB", (packed.getchannel("G"), packed.getchannel("A").point(lambda x: 255-x),
                             packed.getchannel("R")))
    base = model.texture(diffuse.convert("RGB"), "Signature colour")
    glow = model.texture(diffuse.getchannel("A").convert("RGB"), "Signature highlights")
    materials = model.doc["materials"]
    materials.append(dict(name="Arena signature", doubleSided=True,
                          pbrMetallicRoughness=dict(baseColorTexture=base, metallicFactor=0.82,
                                                   metallicRoughnessTexture=model.texture(mr, "Signature surface")),
                          normalTexture=model.texture(n, "Signature normals"),
                          emissiveTexture=glow, emissiveFactor=[1, 0.1, 0.03]))
    materials.append(dict(name="Arena signature accent", doubleSided=True,
                          pbrMetallicRoughness=dict(baseColorFactor=[0.22, 0.012, 0.006, 1], metallicFactor=0.35),
                          emissiveFactor=[0.8, 0.045, 0.008]))
    return len(materials) - 2


# Mesh positions are Z-up while the local skeleton is Y-up. Store the attachment inside the
# existing bind bounds so the importer's automatic centering leaves the floor contact unchanged.
BIND_SCALE = 0.1
BIND_HEIGHT = 0.95


def mesh_primitive(model, indices, attrs, material, joint):
    if not len(indices) or int(indices.max()) >= len(attrs["POSITION"]) or len(indices) % 3:
        raise ValueError("Invalid attachment triangle list")

    def z_up(rows):
        return rows[:, (0, 2, 1)] * (1, -1, 1)

    vertices = z_up(attrs["POSITION"]) * BIND_SCALE + (0, 0, BIND_HEIGHT)
    count = len(vertices)
    tangent = attrs["TANGENT"]
    attributes = dict(POSITION=model.accessor(vertices, bounds=True),
                      NORMAL=model.accessor(z_up(attrs["NORMAL"])),
                      TANGENT=model.accessor(np.column_stack((z_up(tangent), tangent[:, 3]))),
                      TEXCOORD_0=model.accessor(attrs["TEXCOORD_0"]),
                      JOINTS_0=model.accessor(np.tile([joint, 0, 0, 0], (count, 1)), integer=True),
                      WEIGHTS_0=model.accessor(np.tile([1, 0, 0, 0], (count, 1))))
    return dict(attributes=attributes, indices=model.accessor(indices, integer=True), material=material)


def parent_map(nodes):
    return {child: i for i, n in enumerate(nodes) for child in n.get("children", [])}


def find(nodes, name):
    matches = [i for i, n in enumerate(nodes) if n.get("name") == name]
    if len(matches) != 1:
        raise ValueError(f"Expected one attachment node named {name}")
    return matches[0]


def animation_views(doc, motion):
    payloads = []
    for buf in doc["buffers"]:
        uri = buf["uri"]
        if uri.startswith("data:"):
            import base64
            payloads.append(base64.b64decode(uri.split(",", 1)[1], validate=True))
        else:
            payloads.append((motion.parent / unquote(uri)).read_bytes())
    views = []
    for view in doc["bufferViews"]:
        data = memoryview(payloads[view["buffer"]])
        start = view.get("byteOffset", 0)
        views.append((data[start:start + view["byteLength"]], view.get("byteStride")))
    return views


def socket_track(nodes, socket, motion, views, clip):
    # Match the character's authored rest sockets by name. Its exported mesh root and
    # socket basis corrections cancel in the Y-up space used by the baked poses.
    fight = clip["name"] == "strike"
    mount = socket["mount"]["fight" if fight else "idle"]
    index = find(nodes, mount["node"].split("/")[-1])
    parents = parent_map(nodes)
    if not fight:
        p, q = world_pose(nodes, parents, {}, 0)[index]
        return [0.0], [p], [q]
    hand = parents[index]
    chain = []
    while hand in parents:
        chain.append(find(motion["nodes"], nodes[hand]["name"]))
        hand = parents[hand]
    tracks = {}
    end = 0.0
    for channel in clip["channels"]:
        node, path = channel["target"]["node"], channel["target"]["path"]
        if node in chain:
            sample, last = sampler(motion, views, clip, channel["sampler"])
            end = max(end, last)
            tracks[node, path] = sample
    frames = max(1, round(end * 60))
    times = [end * i / frames for i in range(frames + 1)]
    positions, rotations = [], []
    for t in times:
        p, q = ZERO, IDENTITY
        for i in reversed(chain):
            node = motion["nodes"][i]
            pos = tracks[i, "translation"](t) if (i, "translation") in tracks else node.get("translation", ZERO)
            rot = tracks[i, "rotation"](t) if (i, "rotation") in tracks else node.get("rotation", IDENTITY)
            p, q = add(p, rotate(q, pos)), normalize(multiply(q, rot))
        p = add(p, rotate(q, nodes[index]["translation"]))
        q = normalize(multiply(q, nodes[index]["rotation"]))
        if rotations and dot(rotations[-1], q) < 0:
            q = scale(q, -1)
        positions.append(p)
        rotations.append(q)
    return times, positions, rotations

def clear_floor(positions, rotations, points):
    # Only correct the staged display joint. Keep the sampled hand point fixed.
    # The source mesh's lowest point changes with the pose, so query actual
    # vertices instead of clamping the origin or shortening the attachment.
    up = (0, 1, 0)
    for i, (p, q) in enumerate(zip(positions, rotations)):
        heights = points @ rotate(inverse(q), up)
        low = int(np.argmin(heights))
        if p[1] + heights[low] >= 0.015:
            continue
        ray = np.asarray(rotate(q, points[low]))
        y = 0.015 - p[1]
        lateral = np.hypot(ray[0], ray[2])
        if lateral < 1e-6:
            continue
        factor = np.sqrt(max(0, ray @ ray - y * y)) / lateral
        lifted = (ray[0] * factor, y, ray[2] * factor)
        rotations[i] = normalize(multiply(from_to(ray, lifted), q))


def add_track(motion, clip, node, times, positions, rotations, scales):
    clock = motion.accessor(np.asarray(times).reshape(-1, 1), bounds=True)
    for path, values in (("translation", positions), ("rotation", rotations), ("scale", scales)):
        clip["channels"].append(dict(sampler=len(clip["samplers"]), target=dict(node=node, path=path)))
        clip["samplers"].append(dict(input=clock, output=motion.accessor(values), interpolation="LINEAR"))


def mount_nodes(doc):
    root, = doc["scenes"][doc.get("scene", 0)]["nodes"]
    index = len(doc["nodes"])
    doc["nodes"][root].setdefault("children", []).append(index)
    doc["nodes"].append(dict(name="ArenaMountPivot", children=[index + 1]))
    doc["nodes"].append(dict(name="ArenaSignature", translation=[0, BIND_HEIGHT, 0], scale=[BIND_SCALE] * 3))
    return index, index + 1


def face_fill(model, model_path):
    """Give only the arena face a minimum diffuse weight in backlight."""
    source = "T_actor_common_face_01_RD"
    target = "T_arena_face_RD"
    sidecar = model_path.with_suffix(".glb.toon.tsv")
    table = sidecar.read_text(encoding="utf-8")
    slot = "M_actor_laevat_face_01\tslot\t_DiffRampMap\t"
    if slot + source not in table:
        return
    images = model.doc["images"]
    index = next(i for i, image in enumerate(images) if image.get("name") == source)
    view = model.doc["bufferViews"][images[index]["bufferView"]]
    start = view.get("byteOffset", 0)
    ramp = Image.open(BytesIO(model.data[start:start + view["byteLength"]])).convert("RGBA")
    # Alpha is the lighting blend. Keep the authored ramp tint and lit endpoint.
    ramp.putalpha(ramp.getchannel("A").point(lambda a: 0.48 * 255 + 0.52 * a))
    encoded = BytesIO()
    ramp.save(encoded, format="PNG")
    images.append(dict(name=target, mimeType="image/png", bufferView=model.view(encoded.getvalue())))
    textures = model.doc["textures"]
    original = next((t for t in textures if t.get("source") == index), {})
    textures.append(dict(original, source=len(images) - 1, name=target))
    sidecar.write_text(table.replace(slot + source, slot + target), encoding="utf-8")


def equip(source, model_path, motion_path, executable, scratch, maps):
    weapon = read(source / "attachments.json")["weapon"]
    asset = source / "_weapons" / Path(weapon["signature"]).name
    socket, = weapon["sockets"]
    geometry, diffuse, normal, packed = decode(asset, executable.parent / "arena-import-tools", scratch)

    doc, binary = open_glb(model_path)
    motion_doc = read(motion_path)
    model = Buffer(doc, binary)
    face_fill(model, model_path)
    motion = Buffer(motion_doc, index=len(motion_doc["buffers"]))
    views = animation_views(motion_doc, motion_path)
    material = add_materials(model, diffuse, normal, packed)
    primitives = [mesh_primitive(model, indices, attrs, material + i, 0)
                  for i, (indices, attrs) in enumerate(geometry)]
    binding = motion_doc["extras"]["deren_motion"]
    _, model_joint = mount_nodes(doc)
    joints = [model_joint]
    pivot, target = mount_nodes(motion_doc)
    binding["joints"].append(target)
    for clip in motion_doc["animations"]:
        times, p, q = socket_track(doc["nodes"], socket, motion_doc, views, clip)
        if clip["name"] == "strike":
            clear_floor(p, q, np.concatenate([attrs["POSITION"] for _, attrs in geometry]) * socket["scale"])
        # A direct linear blend between sockets crosses the torso. Factor out
        # a pivot behind the spine so the native slerp carries the prop around
        # the body. In either settled pose the two transforms cancel exactly.
        center = (0.0, 0.0, -0.16)
        turn = normalize((0, 1, 0, 1)) if clip["name"] == "strike" else IDENTITY
        add_track(motion, clip, pivot, [0.0], [center], [turn], [(1, 1, 1)])
        local_p = [rotate(inverse(turn), subtract(point, center)) for point in p]
        local_q = [multiply(inverse(turn), rotation) for rotation in q]
        add_track(motion, clip, target, times, local_p, local_q, [[socket["scale"]] * 3] * len(times))

    if maps:
        from effect_layers import append_layers
        append_layers(model_path.parents[2] / "effects", maps, model, motion, joints, primitives, True)
    root, = doc["scenes"][doc.get("scene", 0)]["nodes"]
    doc["nodes"][root]["children"].append(len(doc["nodes"]))
    doc["nodes"].append(dict(name="Arena visuals", mesh=len(doc["meshes"]), skin=len(doc["skins"])))
    doc["meshes"].append(dict(name="Arena visuals", primitives=primitives))
    s = 1 / BIND_SCALE
    inverse_bind = [s, 0, 0, 0, 0, 0, -s, 0, 0, s, 0, 0, 0, -BIND_HEIGHT*s, 0, 1]
    doc["skins"].append(dict(joints=joints, skeleton=root,
                             inverseBindMatrices=model.accessor([inverse_bind] * len(joints))))
    write_glb(model_path, doc, model.data)
    result = subprocess.run([str(executable), "--skeleton-hash", str(model_path)], cwd=scratch,
                            capture_output=True, text=True, check=True)
    binding["skeleton_hash"] = next(line.partition("=")[2] for line in result.stdout.splitlines()
                                    if line.startswith("skeleton_hash="))
    output = motion_path.with_name("arena-visuals.bin")
    if output.exists():
        raise ValueError("Motion bundle already contains arena-visuals.bin")
    output.write_bytes(motion.data)
    motion_doc["buffers"].append(dict(uri=output.name, byteLength=len(motion.data)))
    motion_path.write_text(json.dumps(motion_doc, separators=(",", ":")), encoding="utf-8")
    print(f'Equipped {asset.name} with {len(primitives)} primitives on the shared character clock.')
