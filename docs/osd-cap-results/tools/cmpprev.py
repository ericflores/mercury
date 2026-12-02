#!/usr/bin/env python3
"""Check that the BP-failed class-0 frames of a .frm file are bit-identical
(payload and channel LLRs) to the previous run's .bin of BP failures.
usage: cmpprev.py NEW.frm OLD.bin [OLD.bin ...]"""
import struct, sys
FRM = 2600; REC = 8352
new = open(sys.argv[1], 'rb').read()
fails = []
for i in range(len(new) // FRM):
    b = new[i*FRM:(i+1)*FRM]
    snr, ber, cls, trial, got, bpok = struct.unpack('<ffiiii', b[:24])
    if cls == 0 and not bpok:
        fails.append((b[24:40], b[40:40+2560]))
old = b''.join(open(p, 'rb').read() for p in sys.argv[2:])
olds = [(old[i*REC+16:i*REC+32], old[i*REC+32+640:i*REC+32+640+2560]) for i in range(len(old) // REC)]
same = sum(1 for a, b in zip(fails, olds) if a == b)
print(f"{sys.argv[1]}: new BP failures {len(fails)}, previous {len(olds)}, identical payload+LLRs in order {same}")
