#!/usr/bin/env python3
"""Writes the pipeline-proba1-cadu seeds: Proba-1 CADU streams carrying whole CHRIS/HRC packets.

Layout follows plugins/proba_support/proba/module_proba_instruments.cpp: 1279-byte CADUs, ASM at 0..3,
VCDU header at 4..9 (VCID 1 = replay), M-PDU first-header pointer in cadu[8..9], 1103 data bytes from
cadu[10]. Packets are APID 0 with payload[9]&3 selecting CHRIS (0) or HRC (1/2), and the 16-bit CRC
(poly 0x0001, MSB-first) over header+payload[:-2] that check_proba_crc() verifies. Each packet starts
in a fresh CADU so the demuxer hands the payload over unchanged.

Usage: make_seeds.py <outdir>
"""
import os
import sys

CADU, DATA = 1279, 1103


def crc16(data):
    rem = 0
    for b in data:
        rem ^= b << 8
        for _ in range(8):
            rem = ((rem << 1) ^ 0x0001) if rem & 0x8000 else (rem << 1)
            rem &= 0xFFFF
    return rem


def packet(payload_len, mode, count, img_id, seq):
    pl = bytearray((i * 7 + count) & 0xFF for i in range(payload_len))
    pl[0:4] = img_id.to_bytes(4, 'big')
    pl[9] = (pl[9] & 0xFC) | mode
    pl[10:12] = count.to_bytes(2, 'big')
    pl[16] = 0
    hdr = bytes([0x08, 0x00, 0xC0 | (seq >> 8) & 0x3F, seq & 0xFF]) + (payload_len - 1).to_bytes(2, 'big')
    pl[-2:] = crc16(hdr + bytes(pl[:-2])).to_bytes(2, 'big')
    return hdr + bytes(pl)


def cadus(pkts, vcid=1):
    out, counter = bytearray(), 0
    for p in pkts:
        for off in range(0, len(p), DATA):
            chunk = p[off:off + DATA].ljust(DATA, b'\0')
            fhp = 0 if off == 0 else 2047
            f = bytearray(CADU)
            f[0:4] = b'\x1a\xcf\xfc\x1d'
            f[4] = 0x40
            f[5] = (vcid & 7) << 1
            f[6] = (counter >> 8) & 0xFF
            f[7] = counter & 0xFF
            f[8] = (fhp >> 8) & 7
            f[9] = fhp & 0xFF
            f[10:10 + DATA] = chunk
            out += f
            counter += 1
    return bytes(out)


def main(outdir):
    os.makedirs(outdir, exist_ok=True)
    seeds = {
        'chris_2pkts.cadu': cadus([packet(11600, 0, c, 0x02000101, c) for c in (3, 4)]),
        'hrc_1pkt.cadu': cadus([packet(21500, 1, 12, 0x03000201, 0)]),
        'mixed_vcids.cadu': cadus([packet(11600, 0, 60, 0x02000102, 1)]) + cadus([b'\0' * 64], vcid=2),
    }
    for name, data in seeds.items():
        with open(os.path.join(outdir, name), 'wb') as f:
            f.write(data)


if __name__ == '__main__':
    main(sys.argv[1])
