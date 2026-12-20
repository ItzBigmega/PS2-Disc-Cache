#!/usr/bin/env python3
"""Makes the small RCO files that tests/test_copy.c reads (tests/fixtures/*.rco) from a real system_plugin.rco that has the
three sounds added (the one at the top of the project): the header and the zlib stream with the table of names, with the
names renamed (same length) where a sound is to be missing. Usage: python3 tests/make_rco_fixtures.py [system_plugin.rco]"""
import sys, zlib, random
from pathlib import Path
root = Path(__file__).resolve().parents[1]
src = Path(sys.argv[1]) if len(sys.argv) > 1 else root / 'system_plugin.rco'
d = src.read_bytes()
o = zlib.decompressobj()
x = o.decompress(d[0xb0:])
used = len(d) - 0xb0 - len(o.unused_data)
head = d[:0xb0]
out = root / 'tests/fixtures'
out.mkdir(exist_ok=True)
names = [b'snd_ps2dc_start', b'snd_ps2dc_done', b'snd_ps2dc_cancel']
assert all(n in x for n in names)
def make(name, drop):
    t = x
    for n in drop:
        t = t.replace(n, n.replace(b'ps2dc', b'xxxxx'))
    (out / name).write_bytes(head + zlib.compress(t, 9))
make('rco_all.rco', [])
make('rco_none.rco', names)
make('rco_start_cancel.rco', [names[1]])
def stock(t, extra=()):
    for n in names:
        t = t.replace(n, bytes(len(n)))
    for a, b in extra:
        t = t.replace(a, b)
    return t
# what the installer's tests need: the console's RCO before the sounds were added (their names removed), and another firmware's
(out / 'rco_stock.rco').write_bytes(head + zlib.compress(stock(x), 9))
(out / 'rco_other.rco').write_bytes(head + zlib.compress(stock(x, [(b'snd_trophy', b'snd_trophx')]), 9))
(out / 'rco_plain.rco').write_bytes(b'RCOF' + bytes(200) + b'snd_ps2dc_done\0snd_trophy\0' + bytes(50) + b'snd_ps2dc_start\0')
random.seed(1)
(out / 'rco_junk.rco').write_bytes(bytes(random.randrange(256) for _ in range(3000)))
print('ok', [p.name for p in sorted(out.glob('*.rco'))])
