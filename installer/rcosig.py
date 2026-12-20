"""Signature of an RCO's table of names, the same that src/rco.h computes on the console (rco_probe_sig).
The table is a zlib stream in the first 1 KB of the file. Every run of at least 6 characters of [A-Za-z0-9_.] in it is a token;
FNV-1a 64 of each token, without the plugin's own three sound names, added up (mod 2^64), xored and counted."""
import re, zlib
OWN = (b'snd_ps2dc_start', b'snd_ps2dc_done', b'snd_ps2dc_cancel')
M = (1 << 64) - 1

def fnv(b):
    h = 0xcbf29ce484222325
    for c in b:
        h = ((h ^ c) * 0x100000001b3) & M
    return h

def signature(data):
    """-> (sum, xor, count, names_found_mask), or None if no zlib stream with a table was found"""
    s = x = n = 0
    mask = 0
    streams = 0
    own = {fnv(o) for o in OWN}
    head = data[:1024]
    for i in range(len(head) - 2):
        if head[i] != 0x78 or ((head[i] << 8) | head[i + 1]) % 31:
            continue
        try:
            out = zlib.decompressobj().decompress(data[i + 2 - 2:], 1 << 21)
        except zlib.error:
            continue
        if len(out) < 4096:
            continue
        streams += 1
        for k, o in enumerate(OWN):
            if o in out:
                mask |= 1 << k
        for t in re.findall(rb'[A-Za-z0-9_.]{6,}', out):
            h = fnv(t)
            if h in own:
                continue
            s = (s + h) & M
            x ^= h
            n += 1
    return (s, x, n, mask) if streams else None
