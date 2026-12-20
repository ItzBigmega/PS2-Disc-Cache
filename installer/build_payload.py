#!/usr/bin/env python3
"""Puts together the folder that the installer carries (pkgfiles/USRDIR/payload):
  ps2_disc_cache.sprx        the SIGNED plugin (the build gives an unsigned PRX; sign it as for webftp_server.sprx)
  ps2_disc_cache/            the files for /dev_hdd0/plugins/ps2_disc_cache/ (lang.txt, the titles file)
  rco/<tag>.rco, <tag>.sig   a system_plugin.rco WITH the three sounds and the signature of its table of names without
                             them; the installer replaces a console's RCO only if its table of names has that signature
Usage: build_payload.py --sprx signed.sprx --rco 4.93=system_plugin.rco [--rco TAG=file ...] [--data DIR] [--out DIR]"""
import argparse, hashlib, shutil, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from rcosig import signature

root = Path(__file__).resolve().parents[1]
ap = argparse.ArgumentParser()
ap.add_argument('--sprx', required=True)
ap.add_argument('--rco', action='append', default=[], help='TAG=path of a system_plugin.rco that has the three sounds')
ap.add_argument('--data', default=str(root / 'data/ps2_disc_cache'))
ap.add_argument('--out', default=str(Path(__file__).resolve().parent / 'pkgfiles/USRDIR/payload'))
a = ap.parse_args()
out = Path(a.out)
sprx = Path(a.sprx).read_bytes()
if sprx[:4] != b'SCE\0' or len(sprx) < 64:
    sys.exit(f'{a.sprx} is not a signed SPRX (a signed one starts with "SCE"). Sign the PRX that build.py makes; do not pass the RCO here.')
if not a.rco:
    sys.exit('at least one --rco TAG=file is needed (the Full version needs it); the RCO with the three sounds, e.g. --rco 4.93=system_plugin.rco')
if out.exists():
    shutil.rmtree(out)
(out / 'rco').mkdir(parents=True)
shutil.copy(a.sprx, out / 'ps2_disc_cache.sprx')
shutil.copytree(a.data, out / 'ps2_disc_cache')
for item in a.rco:
    tag, _, path = item.partition('=')
    d = Path(path).read_bytes()
    sig = signature(d)
    if not sig or sig[3] != 7:
        sys.exit(f'{path}: the table of names has not got the three sounds (mask {sig and sig[3]}), or no table was found')
    (out / 'rco' / (tag + '.rco')).write_bytes(d)
    (out / 'rco' / (tag + '.sig')).write_text('v1 %016x %016x %d %s %d\n' % (sig[0], sig[1], sig[2], hashlib.sha1(d).hexdigest(), len(d)))
    print(f'{tag}: {len(d)} bytes, {sig[2]} names without ours')
print('payload in', out)
