#!/usr/bin/env python3
"""Generates the module's assembly: src/module.S (module info, exports, the copy plugin's imports, and the
start/stop that run both parts) plus the imports of the overlay, which this script adds to it.
Usage: gen_module.py out.S
The overlay's imports are the paf library (the XMB's own functions, resolved by NID) and sys_malloc, which goes
into the sysPrxForUser entry that module.S already has (slot_imp_sys_malloc is declared there). The hook stubs
(the detours on pafFrameworkBegin, "Remove Disc" and the plugin lookup) are appended at the end."""
import sys
from pathlib import Path
here = Path(__file__).resolve().parent
src = here.parent / 'src'
PAF = [('imp_view_find', 0xf21655f3), ('imp_view_findwidget', 0x794ceacb),
       ('imp_text_ctor', 0x7f0930c6), ('imp_sstext_setstyle', 0x165ad4a6),
       ('imp_update_prepare', 0x384f93fc), ('imp_update_layoutpos', 0xbf4b155c),
       ('imp_killtimer', 0x2cba5a33), ('imp_surf_w', 0xf476e8aa), ('imp_surf_h', 0xac984a12), ('imp_play_sound', 0xb93afe7e),
       ('imp_plane_ctor', 0xd0197a7d), ('imp_update_layoutsize', 0xdf031edd), ('imp_get_texture', 0x3a8454fc),
       # PhWidget::FindChild(const char*, int) and the paf export pafFrameworkBegin, which the loader resolves for
       # us: its slot then holds the export's {function, TOC} descriptor.
       ('imp_findchild', 0xd557f850), ('imp_framework_begin', 0x59bda198),
       # paf export 0x55f2c2a6: the VSH function behind the XMB's "Remove Disc" (opens the optical drive, START STOP
       # UNIT with LoEj). Resolved like pafFrameworkBegin: its slot holds the export's {function, TOC} descriptor.
       ('imp_eject', 0x55f2c2a6)]
TRAMP = '''.section .opd,"aw"
.balign 8
.globl %(n)s
%(n)s: .quad .%(n)s,.TOC.@tocbase,0
.text
.balign 4
.%(n)s:
 mflr 0
 std 0,16(1)
 std 2,40(1)
 stdu 1,-128(1)
 lis 12,slot_%(n)s@ha
 lwz 12,slot_%(n)s@l(12)
 lwz 0,0(12)
 lwz 2,4(12)
 mtctr 0
 bctrl
 addi 1,1,128
 ld 2,40(1)
 ld 0,16(1)
 mtlr 0
 blr'''
base = (src / 'module.S').read_text()
assert base.count('/*@IMPORTS@*/') == 1 and 'slot_imp_sys_malloc' in base
entry = ' .long 0x2c000001\n .short 0x0009,%d\n .long 0,0\n .long ovlibname,ovfnids,ovstubs\n .long 0,0,0,0' % len(PAF)
o = [base.replace('/*@IMPORTS@*/', entry)]
w = o.append
w('.section .rodata.sceFNID,"a"\n.balign 4\novfnids:')
for n, f in PAF:
    w(' .long 0x%08x' % f)
w('.section .rodata.sceResident,"a"\novlibname: .asciz "paf"')
w('.section .data.sceFStub,"aw"\n.balign 4\novstubs:')
for n, f in PAF:
    w('.globl slot_%s\nslot_%s: .long 0' % (n, n))
for n, f in PAF + [('imp_sys_malloc', 0)]:
    w(TRAMP % {'n': n})
for h in ('hook_stub.S', 'hook_stub_eject.S', 'hook_stub_exec.S'):
    w((here / h).read_text())
Path(sys.argv[1]).write_text('\n'.join(o) + '\n')
