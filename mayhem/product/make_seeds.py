#!/usr/bin/env python3
"""Writes the `product` target's seeds: product.cbor files as SatDump's Product::save writes them
(nlohmann::json::to_cbor of the product contents). Minimal CBOR encoder, so no extra package."""
import os
import struct
import sys


def head(major, n):
    if n < 24:
        return bytes([major << 5 | n])
    if n < 0x100:
        return bytes([major << 5 | 24, n])
    if n < 0x10000:
        return bytes([major << 5 | 25]) + struct.pack(">H", n)
    return bytes([major << 5 | 26]) + struct.pack(">I", n)


def enc(v):
    if v is True:
        return b"\xf5"
    if v is False:
        return b"\xf4"
    if v is None:
        return b"\xf6"
    if isinstance(v, int):
        return head(0, v) if v >= 0 else head(1, -1 - v)
    if isinstance(v, float):
        return b"\xfb" + struct.pack(">d", v)
    if isinstance(v, str):
        b = v.encode()
        return head(3, len(b)) + b
    if isinstance(v, list):
        return head(4, len(v)) + b"".join(enc(x) for x in v)
    if isinstance(v, dict):
        return head(5, len(v)) + b"".join(enc(k) + enc(x) for k, x in v.items())
    raise TypeError(v)


def image_ch(i):
    return {"file": f"AVHRR-{i}.png", "name": str(i), "abs_index": i - 1, "bit_depth": 10,
            "transform": {"type": 1},
            "wavenumber": 2670.0 + i, "calibration_type": "radiance"}


SEEDS = {
    "image.cbor": {"instrument": "avhrr_3", "type": "image",
                   "images": [image_ch(i) for i in range(1, 4)],
                   "tle": {"norad": 38771, "name": "METOP-B", "line1": "1 38771U", "line2": "2 38771"},
                   "timestamps": [1700000000.0, 1700000000.5]},
    "image_matrix.cbor": {"instrument": "msu_mr", "type": "image", "save_as_matrix": True,
                          "img_matrix_size": 2, "images": [image_ch(i) for i in range(1, 5)]},
    "punctiform.cbor": {"instrument": "mhs", "type": "punctiform",
                        "data": [{"channel_name": "1", "data": [1.0, 2.0, 3.0],
                                  "timestamps": [1700000000.0, 1700000001.0, 1700000002.0]}]},
    "generic.cbor": {"instrument": "unknown", "type": "other", "dataset_name": "x"},
}

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "testsuite")
os.makedirs(out, exist_ok=True)
for name, v in SEEDS.items():
    with open(os.path.join(out, name), "wb") as f:
        f.write(enc(v))
