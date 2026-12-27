#!/usr/bin/python3
# SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""forge-signature.py UNSIGNED SIGNED OUTPUT

Copies the signature of the package SIGNED into the package UNSIGNED, as an old
signature of header and payload. It matches neither, but librpm only finds out
when it reads the payload. For the tests: this must not pass for signed.
"""
import struct
import sys

LEAD = 96
REGION, PGP, RSA = 62, 1002, 268


def signature_header(package):
    count, size = struct.unpack(">II", package[LEAD + 8:LEAD + 16])
    start = LEAD + 16
    entries = [struct.unpack(">iIiI", package[start + 16 * i:start + 16 * (i + 1)]) for i in range(count)]
    data = package[start + 16 * count:start + 16 * count + size]
    end = start + 16 * count + size
    return entries, data, end + -end % 8


unsigned, signed = (open(name, "rb").read() for name in sys.argv[1:3])
entries, data, _ = signature_header(signed)
_, _, offset, length = next(entry for entry in entries if entry[0] == RSA)
stolen = data[offset:offset + length]

entries, data, end = signature_header(unsigned)
region = entries[0]
assert region[0] == REGION
# the data has to be in the order of the index
offsets = sorted(entry[2] for entry in entries)
values = [(tag, kind, count, data[offset:offsets[offsets.index(offset) + 1]]) for tag, kind, offset, count in entries[1:]]
body = b""
others = []
for tag, kind, count, value in sorted(values + [(PGP, 7, len(stolen), stolen)]):
    alignment = {3: 2, 4: 4, 5: 8}.get(kind, 1)
    body += bytes(-len(body) % alignment)
    others.append((tag, kind, len(body), count))
    body += value
trailer = struct.pack(">iIiI", REGION, 7, -16 * (len(others) + 1), 16)
index = b"".join(struct.pack(">iIiI", *entry) for entry in [(REGION, 7, len(body), 16)] + others)
size = len(body) + 16
header = unsigned[:LEAD + 8] + struct.pack(">II", len(others) + 1, size) + index + body + trailer
# what followed the region, padding that newer versions of rpm reserve, is left out
with open(sys.argv[3], "wb") as output:
    output.write(header + bytes(-len(header) % 8) + unsigned[end:])
