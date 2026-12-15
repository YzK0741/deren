"""Read the buffer views and animation accessors of a local motion GLB."""

import ctypes
import json
from pathlib import Path
import struct
import subprocess


def open_glb(path: Path):
    data = path.read_bytes()
    magic, version, length, json_size, json_kind = struct.unpack_from("<4sIIII", data)
    if magic != b"glTF" or version != 2 or length != len(data) or json_kind != 0x4E4F534A:
        raise ValueError(f"Invalid GLB header: {path}")
    bin_header = 20 + json_size
    size, kind = struct.unpack_from("<II", data, bin_header)
    payload = data[bin_header + 8:]
    if kind != 0x004E4942 or size != len(payload):
        raise ValueError(f"Expected one embedded GLB buffer: {path}")
    return json.loads(data[20:bin_header]), payload


class motion_decoder:
    """Use the repository's Meshoptimizer vertex decoder for compressed animation data."""

    def __init__(self, compiler: str, scratch: Path):
        source = Path(__file__).resolve().parents[2] / "source/third_party/meshoptimizer/src"
        library = scratch / "motion_meshopt.dll"
        subprocess.run([compiler, "-std=c++17", "-O2", "-shared", "-static-libgcc", "-static-libstdc++",
                        "-Wl,--export-all-symbols", str(source / "vertexcodec.cpp"),
                        str(source / "vertexfilter.cpp"), "-o", str(library)], check=True)
        self.library = ctypes.CDLL(str(library))
        self.decode = self.library.meshopt_decodeVertexBuffer
        self.decode.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_size_t,
                                ctypes.c_char_p, ctypes.c_size_t]

    @staticmethod
    def view_bytes(payload, view):
        start = view.get("byteOffset", 0)
        length = view["byteLength"]
        if view["buffer"] != 0 or not 0 <= start <= start + length <= len(payload):
            raise ValueError("GLB buffer view lies outside its embedded buffer")
        return payload[start:start + length]

    def unpack(self, document, payload):
        views = []
        for view in document["bufferViews"]:
            compressed = view.get("extensions", {}).get("EXT_meshopt_compression")
            if compressed is None:
                views.append((self.view_bytes(payload, view), view.get("byteStride")))
                continue
            stride = compressed["byteStride"]
            count = compressed["count"]
            if (compressed["mode"] != "ATTRIBUTES" or stride not in (4, 8, 12, 16)
                    or count <= 0 or count * stride != view["byteLength"]
                    or view["byteLength"] > 64 * 1024 * 1024):
                raise ValueError("Unsupported compressed animation buffer layout")
            encoded = self.view_bytes(payload, compressed)
            decoded = ctypes.create_string_buffer(count * stride)
            if self.decode(decoded, count, stride, encoded, len(encoded)):
                raise ValueError("Meshoptimizer rejected the animation buffer")
            filter_name = compressed.get("filter", "NONE")
            if filter_name != "NONE":
                filters = {"QUATERNION": ("Quat", (8,)), "EXPONENTIAL": ("Exp", (4, 8, 12, 16))}
                if filter_name not in filters or stride not in filters[filter_name][1]:
                    raise ValueError(f"Unsupported animation filter: {filter_name}")
                method = getattr(self.library, "meshopt_decodeFilter" + filters[filter_name][0])
                method.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_size_t]
                method(decoded, count, stride)
            views.append((decoded.raw, stride))
        return views


def accessor_values(document, views, index):
    entry = document["accessors"][index]
    width = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[entry["type"]]
    kind = entry["componentType"]
    if kind == 5122 and not entry.get("normalized", False):
        raise ValueError("Expected a normalized short animation accessor")
    layout = struct.Struct("<" + width * {5122: "h", 5126: "f"}[kind])
    data, stride = views[entry["bufferView"]]
    stride = stride or layout.size
    start = entry.get("byteOffset", 0)
    for i in range(entry["count"]):
        value = layout.unpack_from(data, start + i * stride)
        yield tuple(max(-1.0, n / 32767.0) for n in value) if kind == 5122 else value
