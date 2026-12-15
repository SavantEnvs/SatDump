#!/usr/bin/env python3
"""Writes the pipeline-inmarsat-stdc-frm seeds: Inmarsat STD-C frame files carrying valid packets.

Layout follows plugins/inmarsat_support/stdc: the parser reads 640-byte frames (FRAME_SIZE_BYTES,
decode_utils.h) and walks packets from byte 0 until a 0x00 descriptor (pkt_parser.cpp). Each packet
starts with a descriptor (packets_structs.h PacketDescriptor): short = 0tttllll (type, length-1),
medium = 10tttttt + length-2 byte. Its last two bytes are the Fletcher-style checksum that
PacketBase::compute_crc() verifies. A 0xBD/0xBE pair carries one inner packet split over two frames;
the inner packet's own checksum bytes are not sent (parse_pkt_bd/parse_pkt_be).

Usage: make_seeds.py <outdir>
"""
import os
import sys

FRAME = 640


def crc(pkt):
    c0 = c1 = 0
    for i in range(len(pkt)):
        b = pkt[i] if i < len(pkt) - 2 else 0
        c0 = (c0 + b) & 0xFFFF
        c1 = (c1 + c0) & 0xFFFF
    return bytes([(c0 - c1) & 0xFF, (c1 - 2 * c0) & 0xFF])


def short(ptype, body):
    """Short descriptor packet; body excludes the descriptor and checksum."""
    n = len(body) + 3
    assert n <= 16
    p = bytes([(ptype & 7) << 4 | (n - 1)]) + body + b'\0\0'
    return p[:-2] + crc(p)


def medium(ptype, body):
    n = len(body) + 4
    p = bytes([0x80 | (ptype & 0x3F), n - 2]) + body + b'\0\0'
    return p[:-2] + crc(p)


def frame(*pkts):
    f = b''.join(pkts)
    assert len(f) < FRAME
    return f.ljust(FRAME, b'\0')


def bulletin(frame_no):
    # network version, frame number, signalling channels, frame-2 count, TDM descriptor, services
    return short(0x07, bytes([0x01, frame_no >> 8, frame_no & 0xFF, 0x0C, 0x20,
                              0x48, 0x44, 0xF8, 0x7E, 0x10, 0x07]))


def signalling():
    return short(0x06, bytes([0x5C, 0x17, 0x70, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE]))


def announcement(lcn):
    return medium(0x01, bytes([0x00, 0x43, 0x21, 0x0F, 0x44, 0x2E, 0xE0, 0x24, lcn,
                               0x00, 0x12, 0x34, 0x00, 0x00, 0x02, 0x05]))


def message_data(lcn, seq, text):
    return medium(0x2A, bytes([0x44, lcn, seq]) + text)


def egc(ptype, service, seqno, pkt_seq, text, cont=False):
    hdr = bytes([service, (0x80 if cont else 0) | 0x21, seqno >> 8, seqno & 0xFF, pkt_seq, 0x00])
    addr = bytes(range(1, 1 + {0x00: 3, 0x11: 4, 0x31: 4, 0x02: 5, 0x13: 6, 0x14: 7}.get(service, 3)))
    return medium(ptype, hdr + addr + text)


def multiframe_pair(inner_type, inner_body, split):
    """Inner medium packet without its checksum, split into a 0xBD start and a 0xBE end."""
    inner_len = len(inner_body) + 4
    inner = bytes([0x80 | inner_type, inner_len - 2]) + inner_body  # inner_len - 2 bytes
    return medium(0x3D, inner[:split]), medium(0x3E, inner[split:])


def seeds():
    text = b'SECURITE NAVAREA III 123/26 GALE WARNING SEA AREA 7 WINDS NW 8 TO 9\r\n'
    yield 'bulletin_announce_msg.frm', frame(
        bulletin(1000), signalling(), announcement(0x21),
        message_data(0x21, 1, text[:40]), message_data(0x21, 2, text[40:]))
    yield 'egc_double.frm', frame(
        bulletin(1001),
        egc(0x31, 0x13, 0x0102, 1, text[:30], cont=True),
        egc(0x32, 0x13, 0x0102, 1, text[30:]))
    egc_body = bytes([0x00, 0x21, 0x02, 0x03, 0x01, 0x00, 0x01, 0x02, 0x03]) + text
    bd, be = multiframe_pair(0x30, egc_body, 40)
    yield 'multiframe_egc.frm', frame(bulletin(1002), signalling(), bd) + frame(be, bulletin(1003))


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for name, data in seeds():
        with open(os.path.join(out, name), 'wb') as f:
            f.write(data)


if __name__ == '__main__':
    main()
