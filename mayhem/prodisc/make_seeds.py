#!/usr/bin/env python3
"""Writes the `prodisc` target's seeds: xRIT files (primary header type 0 + annotation record type 4
holding the file name, then data), the layout plugins/xrit_support/xrit/xrit_file.cpp parses."""
import os
import struct
import sys


def xrit(name, data, file_type=0):
    ann = bytes([4]) + struct.pack(">H", 3 + len(name)) + name.encode()
    hlen = 16 + len(ann)
    prim = bytes([0]) + struct.pack(">HBIQ", 16, file_type, hlen, len(data) * 8)
    return prim + ann + data


out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "testsuite")
os.makedirs(out, exist_ok=True)
seeds = {
    "msg_hrit.bin": xrit("H-000-MSG4__-MSG4________-IR_108___-000001___-202312011200-__", bytes(range(256))),
    "gk2a_lrit.bin": xrit("IMG_FD_001_IR105_20231201_120006_01.lrit", bytes(128)),
    "goes_lrit.bin": xrit("OR_ABI-L2-CMIPF-M6C13_G16_s20233351200207.lrit", bytes(range(64)), 2),
}
for n, d in seeds.items():
    with open(os.path.join(out, n), "wb") as f:
        f.write(d)
