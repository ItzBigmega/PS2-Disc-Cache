#!/usr/bin/env python3
"""Builds build/ps2_disc_cache.prx (unsigned): ONE module with the copy plugin (src/plugin.c) and the overlay
(overlay/overlay.c, the hook build). Uses a powerpc64 cross toolchain (powerpc64-linux-gnu-gcc/ld) and PSL1GHT
headers. Set PSL1GHT to your checkout (PSL1GHT_INCLUDE overrides the include folder, for a stand-in)."""
import subprocess, sys, os
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_prx import build

root = Path(__file__).resolve().parent
out = root / 'build'
out.mkdir(exist_ok=True)
psl = Path(os.environ.get('PSL1GHT', root.parent / 'PSL1GHT'))
inc = os.environ.get('PSL1GHT_INCLUDE', str(psl / 'ppu/include'))
cc = 'powerpc64-linux-gnu-gcc'
ld = 'powerpc64-linux-gnu-ld'
gi = subprocess.run([cc, '-print-file-name=include'], capture_output=True, text=True).stdout.strip()
flags = ['-nostdinc', '-isystem', gi, '-I' + str(root / 'shim'), '-I' + inc,
         '-O2', '-mcpu=cell', '-m64', '-mabi=elfv1', '-mcmodel=small', '-fPIC', '-ffreestanding', '-fno-builtin',
         '-fno-stack-protector', '-fno-asynchronous-unwind-tables', '-Wall', '-Wextra', '-Werror']

def compile_part(name, src, extra):
    """C -> assembly; the code label of plugin_start/plugin_stop becomes entry_<name>_start/_stop (module.S runs both)."""
    subprocess.run([cc, *flags, *extra, '-S', str(src), '-o', str(out / (name + '.s'))], check=True)
    s = (out / (name + '.s')).read_text()
    for what in ('start', 'stop'):
        label = f'.L.{name}_{what}:'
        assert s.count(label) == 1, label
        s = s.replace(label, f'.globl entry_{name}_{what}\nentry_{name}_{what}:\n' + label)
    (out / (name + '.s')).write_text(s)

compile_part('plugin', root / 'src/plugin.c', ['-Dplugin_start=plugin_start', '-Dplugin_stop=plugin_stop'])
# both files define plugin_start/plugin_stop; the overlay's are renamed so that the names (and labels) differ
compile_part('overlay', root / 'overlay/overlay.c',
             ['-DOVERLAY_HOOK', '-Wno-misleading-indentation', '-Dplugin_start=overlay_start', '-Dplugin_stop=overlay_stop'])
subprocess.run([sys.executable, str(root / 'overlay/gen_module.py'), str(out / 'module.S')], check=True)
for src, dst in [(out / 'plugin.s', out / 'plugin.o'), (out / 'overlay.s', out / 'overlay.o'), (out / 'module.S', out / 'module.o')]:
    subprocess.run([cc, '-m64', '-mabi=elfv1', '-c', str(src), '-o', str(dst)], check=True)
subprocess.run([ld, '-T', str(root / 'src/module.ld'), '--emit-relocs', '-Map=' + str(out / 'plugin.map'),
                '-o', str(out / 'plugin.elf'), str(out / 'module.o'), str(out / 'plugin.o'), str(out / 'overlay.o')], check=True)
build(out / 'plugin.elf', out / 'ps2_disc_cache.prx')
