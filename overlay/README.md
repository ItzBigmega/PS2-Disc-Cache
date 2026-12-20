# Progress overlay (experimental)

A second VSH plugin that shows the copy progress as text in the XMB. It reads
`/dev_hdd0/tmp/ps2_disc_cache/progress.txt`, written by the copy plugin (`status_write`
in `src/plugin.c`), and draws it with `PhText` widgets and a few planes on `page_notification`.

File format, one fixed-width line: `Phase pct sectors_done sectors_total start #TYPE [name]`, for
example `Copying     35    1234567    3500000 1795000000 #DVD Buzz! Junior - Jungle Party`; `start` is the time (Unix
seconds) when the copy began, `#TYPE` is `#CD` or `#DVD` (the kind of disc; without it, an older copy plugin, the overlay draws the CD disc) and `name` (optional, up to 80 characters, the rest of the line) is the
name of the game, which the overlay shows in full (without it: "PS2 disc"). The copy plugin rewrites the file only when the
percentage or phase changes, plus a heartbeat every 5 s, and updates it in place.
The overlay keeps its own clock (`now - start`), reads the whole file every 3 s, and also at once whenever its time stamp or size changes (it looks every 250 ms with one `stat`, so a copy that starts and its end marker show up within about 250 ms), and
the config files only when their time stamp changes. A file it cannot read for a
moment (being rewritten) keeps the last state. When a copy ends the line is a single
word: `done` (copied and verified), `failed` (error) or `idle` (cancelled by
ejecting the disc). Those show no text, and a progress line older than 45 s counts as gone.

## Layout (the install screen of the XMB, in small)

The panel is in the **bottom-right corner** of the screen (so it does not overlap the system notifications, which appear at
the top-right). Two columns, like the XMB's installation screen:

```
+--------------------------------------------------------------------+
|                                                                    |
|     (disc)             Copying...                                  |
|                        Do not remove the disc                      |
|  Name of the game      ==============----------------------        |
|       3.4 GB                          35%                          |
+--------------------------------------------------------------------+
```

On the left, the picture of the disc with the **name of the game and its size in GB centred under it**. On the right, the message
on **two lines** (`MSG_COPY` = "Copying..." or `MSG_CHECK` = "Verifying copy..." while the copy is checked, and `MSG_WARN` = "Do not remove the
disc" under it), the progress bar and the percentage under the bar. The name is written a little smaller (down to `NAME_MIN`)
when it is too long for the left column, and cut with `...` only when even that does not fit (about 57 characters).

**The disc picture is the XMB's own for the kind of disc**: `item_tex_disc_dvd` (gold) for a DVD and `item_tex_disc_cd_ps2` (blue)
for a CD, both from `explore_plugin`, by name; the one that does not fit the disc is kept hidden. The kind of disc comes from the
`#CD` / `#DVD` mark of the status line **and from the size**: an image bigger than `DVD_MIN_SECTORS` (450 000 sectors, about 880 MB)
is a DVD whatever the line says (an older copy plugin writes no mark at all). If `item_tex_disc_dvd` cannot be had, the silver
`item_tex_disc_icon` tinted gold stands in for it, so a DVD never shows the blue CD disc; only if neither exists the CD picture is used.
The log says what happened: `box: DVD disc texture handle ...` (00000000 = not found), `box: DVD disc missing; silver disc handle ...`
and `disc shown: DVD, picture N` (1 = CD picture, 2 = DVD picture). The background is nearly transparent by default (15 %,
`SYS_BA` / `DEF_BA`). Without a disc texture (another firmware) everything else is drawn. The panel has a **fixed size**; see `geo()`
in `overlay.c`.

Coordinates are in the XMB's virtual 1280x720 screen: origin at the screen centre, x to the right, y upwards. `x y` is the top-right
corner of the **panel**.

`/dev_hdd0/plugins/ps2_disc_cache/overlay.pos`, one line: `x y size [width height]`.
Defaults `590 -186 18 756 140` (text height 18 is the base that the sizes scale with, panel 756 wide and 140 tall: 50 px from the right edge, 34 px
above the bottom one; the 756 are the 660 of the content plus 48 on each side for the fade, see below). **A `overlay.pos` left from an earlier version overrides the new default (and is too small for this layout): delete it.** It is
re-read within 3 s of being changed, so tune it over FTP while the text is on screen (create `overlay.test` to show a test text without a
copy). Smaller y moves the box down, smaller x moves it left. Delete the file for the defaults. The defaults are an estimate, not measured on a
console. If a text is not exactly in the middle of its column on your console, the estimate of the width of a letter (`EST_CW`, `EST_SP`) is off.

A paf `PhPlane` is an image widget and no published plugin uses one, so the box is still **experimental** and meant to be tuned on the console. A
plane draws a whole texture, with no nine-slice, so only flat textures can be used on it (the disc is a square texture on a square plane). With a
radius above 0 the corners are a staircase of nine stacked planes (one plane if the radius is 0).
`/dev_hdd0/plugins/ps2_disc_cache/overlay.box`, one line: `radius alpha texture [plugin]`. **Without this file the default is
`0 15 system`.** A `.box` file without a texture word is the classic tinted panel (as in earlier versions).

| Field | Meaning | Default |
|---|---|---|
| radius | corner radius in virtual px, 0 to 20 (0 = square, as the system's dialogs are) | 0 |
| alpha | opacity in %; with a texture 100 is the texture's own opacity; 0 = no background | 100 |
| texture | `system` = the dialog textures (below); `none` = the classic dark blue-grey tinted plane; or the name of any texture to put on the planes | system |
| plugin | paf view that owns the texture | system_plugin |

Changing the radius, texture or plugin rebuilds the box live. If the planes draw nothing, try a texture, for example
`6 70 tex_3x3_focus`. The log shows each step of the box (`box: ...`), including whether the texture was found (`box: texture handle`,
`box: disc texture handle`; 00000000 = not found). `overlay.nobox` turns the box off.

The look is the one of the XMB's own message dialogs (the ones of an installation), built from the textures that
are in `system_plugin.rco` (see "Look" below). A paf `PhPlane` is an image widget and no published plugin uses one,
so the box is still **experimental** and meant to be tuned on the console. A plane draws a whole texture, with no
nine-slice, so only flat textures can be used on it. With a radius above 0 the corners are a staircase of nine
stacked planes (one plane if the radius is 0).
`/dev_hdd0/plugins/ps2_disc_cache/overlay.box`, one line: `radius alpha texture [plugin]`. **Without this file the default is
`0 15 system`.** A `.box` file without a texture word is the classic tinted panel (as in earlier versions).

| Field | Meaning | Default |
|---|---|---|
| radius | corner radius in virtual px, 0 to 20 (0 = square, as the system's dialogs are) | 0 |
| alpha | opacity in %; with a texture 100 is the texture's own opacity; 0 = no background | 100 |
| texture | `system` = the dialog textures (below); `none` = the classic dark blue-grey tinted plane; or the name of any texture to put on the planes | system |
| plugin | paf view that owns the texture | system_plugin |

Changing the radius, texture or plugin rebuilds the box live. If the planes draw nothing, try a texture, for example
`6 70 tex_3x3_focus`. The log shows each step of the box (`box: ...`), including whether the texture was found.
`overlay.nobox` turns the box off.

## Look (like the XMB's own dialogs)

`system` (the default) is made of what the system's message dialogs are made of, all of it in `system_plugin.rco`:
the panel is **`tex_msgdialog_bg_deep`** (a flat dark blue-grey, 87 % opaque, so it stretches without any
distortion), the thin light line with faded ends that those dialogs have at their top and bottom edge is
**`tex_msgdialog_bar`** (2 px, `LINE_H`), and the progress bar has the colours of the system's progress bar: the track
is the light grey at 41 % of `tex_default_progress_base`, the fill a light, slightly blue white, 5 px thick. The
text is soft white (0.96 0.97 1.0). The bar is made of plain planes of those colours and not of the progress
textures themselves because those have round ends that a plane would stretch into a blurred lens (they need a
nine-slice, which a plane does not have). The colours are the `SYS_*` constants at the top of `overlay.c`.

If `system_plugin` has no `tex_msgdialog_bg_deep` (another firmware) the **classic** look is used by itself, no
need to change anything: a rounded panel of dark blue-grey glass (tint 0.05 0.08 0.14 at 62 %), soft white text and a
thin progress bar (a translucent white track at 22 %, a light-blue fill, 4 px; the `PNL_*`, `TRK_A` and `FIL_*`
constants). `overlay.box` with `8 62 none` asks for it. If only `tex_msgdialog_bar` is missing, the panel has
no lines. A texture of your own choice in the `.box` file that is not found switches the box off, as before.
A `.pos` or `.box` file left over from an older version overrides these defaults: delete it. The texts are centred on the middle of their
column with text-align value 1 (`TXT_ALIGN` in `overlay.c`) and an estimate of their width.

## White border

`/dev_hdd0/plugins/ps2_disc_cache/overlay.border`, one line: `thickness [alpha]`. Off by default (the rounded panel is the
frame); for example `2 90` (2 virtual px, 90 % white) adds one. The border is four thin white bars
just outside the box. With a border the box is square (the rounded-corner
staircase would not match straight bars); without it the rounded box is used.

`/dev_hdd0/plugins/ps2_disc_cache/overlay.fade`, one line: `width`, in virtual px. The left and the right edge of the panel fade out to
transparent over this width (default 80; 0 = no fade, maximum 200; a narrow panel keeps at least a quarter of its width
unfaded). It is made of vertical strips of growing opacity (20 on each side, 4 px each at the default, so that no step of
opacity can be seen; if the VSH has not the memory for all of them the ones it can make are used, down to 8 a side), so a
`.border` (which needs one square panel) switches it off. The disc, the texts and the bar start 0.6 of a fade (48 px) inside
the edge of the panel, where it is no longer almost transparent (`FADE_IN`), so the end of the bar is inside the box; with
the fade off they start at the edge as before. The width of the panel can be up to 900.

`/dev_hdd0/plugins/ps2_disc_cache/overlay.rate`, one line: seconds between text updates, 1 to 10
(default 1). Raise it to save a little more.

## If the display disappears

The log (`overlay.log`) now says why: `status: active -> none (stale file, file
age N s)` when the progress line stopped being refreshed, `widget gone ... will
recreate`, `heal: text alpha was ...` when the XMB reset the colour (put back each
second), and `text updates: N` every 25 updates. Send the log if it still happens.

## Sounds

**The overlay plays no sounds.** The copy plugin plays them with its notifications (start, end and
failure of a copy; see its README), so the overlay is only the picture and the two work without each
other. The overlay used to play them itself, but a system notification shown at the same moment
silenced them, and the copy plugin is the one that knows when a copy starts and ends. The old code (XMB
sounds by name, and the experimental WAV playback through `cellAudio` / `libaudio.sprx`, which crashed the
XMB on a console) is still in `overlay.c` but is only built with `-DOVERLAY_SOUNDS=1`
(`python3 build.py` does not set it), so nothing plays twice. A `overlay.snd`,
`.nosound`, `.loadaudio` or WAV files left from earlier versions are ignored: you can delete them.

## One module with the copy plugin

The overlay is no longer a PRX of its own: `python3 build.py` (in the folder above) builds **one** module, `ps2_disc_cache.prx`, with the copy plugin and the overlay, and it is always the hook build (the widget is drawn from the XMB framework thread through a detour on paf's `pafFrameworkBegin`, the VshFpsCounter method; it needs the `sys_dbg_write_process_memory` syscall of Cobra CFW). `overlay/gen_module.py` adds the overlay's imports (the `paf` library, `sys_malloc`) to the module's import table and the detour stubs. `module_start` starts both parts and fails only if both fail. The two still talk through `progress.txt`, as before. The separate build scripts and the `ps2dc_overlay.prx` are gone: remove it from `boot_plugins.txt`.

Sign the PRX as for the copy plugin, copy the SPRX to `/dev_hdd0/plugins/` and add it to `boot_plugins.txt` (one line).

## Files in `/dev_hdd0/plugins/ps2_disc_cache/` and `/dev_hdd0/tmp/ps2_disc_cache/`

| File | Meaning |
|---|---|
| `overlay.off` | create it to disable the overlay |
| `overlay.test` | create it to draw a fixed test text without a copy running |
| `overlay.pos` | `x y size [width height]`, see above |
| `overlay.border` | `thickness [alpha]`, see above |
| `overlay.fade` | width of the fade of the left and right edges (0 = none) |
| `overlay.rate` | seconds between text updates |
| `overlay.box` | `radius alpha texture [plugin]`, see above |
| `overlay.nobox` | create it to turn the box off |
| `overlay.boxcrash` | left behind if creating the box did not finish; the box stays off until you delete it (the text keeps working) |
| `overlay.crash` | left behind if drawing did not finish; drawing stays off until you delete it |
| `overlay.hookcrash` | same, for installing the detour (hook build only) |
| `overlay.log` | every step, including the first four instructions of the patched function |

## Lessons

- A function descriptor built on the stack and called through a cast pointer
  has its stores deleted by GCC unless something tells it they are read.
  `DT_FENCE` in `detour.h` does that; `vcall3` and `hook_main` use it. Without
  it every virtual call jumps through uninitialised memory.
- `build_prx.py` wants the TOC base (`.toc + 0x8000`) inside the data segment,
  so `overlay.c` reserves 32 KB of `.bss`.

## Tests

`tests/test_overlay.c` drives the overlay on the host with a made-up clock and a sandbox file system.
It is built twice, for the two configurations of the overlay:

```sh
F="-std=gnu11 -O1 -fno-builtin -fno-pie -no-pie -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -Wall -Wextra -Werror -Wno-misleading-indentation -Itests"
cc $F -o test_overlay tests/test_overlay.c -lm                    # as shipped: the picture only, no sounds
cc $F -DOVERLAY_SOUNDS=1 -o test_overlay_s tests/test_overlay.c -lm   # with the old sound code, a simulated cellAudio port
```

Both cover read frequency, the 250 ms watch of the status file, long runs, empty reads, colour reset,
re-creation, border, rate and position. The first also checks that nothing plays whatever happens to the
copy and whatever files are lying around; the second the old sound code: the played signal compared
sample by sample, the order of the cellAudio calls and the fallbacks when something fails.
`-fno-pie -no-pie` is needed because the overlay keeps 32-bit addresses in `u32`.

`tests/run_hook_test.sh` patches real ppc64 functions under `qemu-user`
(prologues with `b`, `bc` and `bl`, wrong TOC on entry, unhook). It needs
`gcc-powerpc64-linux-gnu`, `libc6-dev-ppc64-cross` and `qemu-user`.

## Game start blocked during a copy (hook build, experimental, OFF by default)

An attempt to stop the XMB from opening the PS2 disc while the copy runs: the hook build can detour the paf function that
looks a plugin up by name (0xf21655f3) and answer "none" to `game_plugin` / `game_ext_plugin` during a copy. The first
clicks on the disc icon then do nothing, but the console crashes after a few of them, so it is **off**; it is only
installed while `/dev_hdd0/plugins/ps2_disc_cache/overlay.execblock` exists. `overlay.noexec` turns it off for good,
`overlay.execlog` logs the names looked up, `overlay.execpass` lists chains to answer truthfully. Do not
click the disc icon during a copy: the copy plugin says "do not start the game yet".
