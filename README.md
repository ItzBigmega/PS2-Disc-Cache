<h1 align="center">PS2 Disc Cache</h1>

<p align="center">
Copy your original PS2 discs to the PS3's hard drive <b>once</b>, then play them from the XMB like any other game,<br>
on PS3 models without PS2 hardware, with a progress screen that looks like the XMB's own.
</p>

<p align="center">
  <img alt="Version 1.0" src="https://img.shields.io/badge/version-1.0-blue">
  <img alt="Platform: PS3 CFW (Cobra)" src="https://img.shields.io/badge/platform-PS3%20CFW%20(Cobra)-lightgrey">
  <img alt="License: GPL-3.0-or-later" src="https://img.shields.io/badge/license-GPL--3.0--or--later-green">
</p>

<p align="center">
  <img src="docs/images/screenshot-cd.png" alt="The progress panel in the XMB while a PS2 CD is being copied" width="800"><br>
  <sub>A PS2 CD (blue disc icon)</sub>
</p>

<p align="center">
  <img src="docs/images/screenshot-dvd.png" alt="The progress panel in the XMB while a PS2 DVD is being copied" width="800"><br>
  <sub>A PS2 DVD (gold disc icon)</sub>
</p>

> **A fork of [Calyps0man/PS2-on-NON-BC-PS3s](https://github.com/Calyps0man/PS2-on-NON-BC-PS3s).**
> That project (version 0.3, November 2025) came up with the idea and the first working plugin: read a PS2 disc, copy it to an ISO, mount it through webMAN-MOD. Everything it does is still here. This fork adds an installer, a progress screen, notifications with sounds, game names, translations, a faster and safer copy, and more. See [What is new in this fork](#what-is-new-in-this-fork).

> [!WARNING]
> **Experimental software. Use it at your own risk.**
> - **CFW only.** It needs Cobra custom firmware (developed and tested on **Evilnat 4.93 CEX**). It does **not** work on PS3HEN: enabling HEN hangs while this plugin is in `boot_plugins.txt`.
> - It uses the PS3's internal `ps2_netemu` emulator, with all its limitations. It will not make PS2 games run at 60 fps in 4K.
> - The plugin changes things inside the XMB. A mistake can leave the XMB without sounds or, in the worst case, unable to start. The installer and this guide keep a copy of everything they replace, but **keep your own backup of `system_plugin.rco`** too.

## Contents

- [How it works](#how-it-works)
- [Quick start](#quick-start)
- [Features](#features)
- [What is new in this fork](#what-is-new-in-this-fork)
- [Requirements](#requirements)
- [Installation](#installation)
  - [Option A: automatic, with the PKG installer](#option-a-automatic-with-the-pkg-installer)
  - [Option B: manual](#option-b-manual)
  - [Recommended webMAN setting](#recommended-webman-setting)
  - [Checking that it works](#checking-that-it-works)
  - [Uninstalling](#uninstalling)
  - [Updating from an earlier version](#updating-from-an-earlier-version)
- [Using it](#using-it)
- [Configuration](#configuration)
- [Troubleshooting](#troubleshooting)
- [Known limitations](#known-limitations)
- [Experimental features](#experimental-features)
- [Building from source](#building-from-source)
- [Repository layout](#repository-layout)
- [Credits](#credits)
- [License](#license)

## How it works

1. You insert an original PS2 DVD or CD.
2. The plugin reads the disc's serial (for example `SLES_526.70`) and looks for a matching ISO in `/dev_hdd0/PS2ISO`.
3. **If the ISO is there:** it is mounted silently through webMAN-MOD. Start the game from the disc icon in the Game column.
4. **If not:** the disc is copied to the hard drive, the copy is checked, and the ISO is mounted. By default this starts **by itself** (the original asked you to press R3 first, see [Known limitations](#known-limitations)).
5. From then on, inserting that disc again just mounts the ISO. You never have to wait for the copy twice.

The ISO is saved as `<game name> [<serial>].iso`, for example `Buzz! Junior - Jungle Party [SCES_542.19].iso`. Matching is done by content (serial, size and a fingerprint of the disc), not by file name, so you can rename or move ISOs freely (any `.iso` in `/dev_hdd0/PS2ISO`, up to four folders deep, is recognised).

## Quick start

1. Download `ps2_disc_cache_installer.gnpdrm.pkg` from the [Releases](../../releases) page and install it on the PS3.
2. Open **PS2 Disc Cache Installer** from the Game column and choose **Install: Full version**.
3. Restart the console, then insert a PS2 disc.

Details, and the manual method, are in [Installation](#installation).

## Features

### Copying and mounting

- Copies **PS2 DVDs** (single and dual layer) and **PS2 CDs** to an ISO in `/dev_hdd0/PS2ISO`, then mounts it through webMAN-MOD.
- **Dual-layer DVDs are copied whole**: the plugin asks the drive for the real size, because the ISO header of a dual-layer PS2 disc only covers the first layer (tested with Gran Turismo 4, 5.66 GB).
- **CDs** are copied as a 2048-byte ISO of the data track.
- The copy is **checked**: data is hashed while it is copied, then the size is compared and parts of the image are read back from the hard drive (the first, the last and six more spread over the image). Every read, write and fsync is also checked.
- ISOs that are already on the drive are found by content and mounted without copying.

### New in this fork (summary)

- **PKG installer** with its own screen: Install Full, Install Lite or Uninstall.
- **Progress panel in the XMB**, laid out like the XMB's own installation screen: the disc picture (CD or DVD, as the XMB draws them), the name of the game and its size, the message, a progress bar and the percentage.
- **Notifications with the PS2 disc logo, the name of the game and sounds** for start, end, failure and cancel.
- **Game names**: a list of 12,679 PS2 games names the ISOs and the notifications.
- **Translations**: **nine languages** (English, Portuguese, French, Spanish, German, Italian, Japanese, Russian and Polish), following the console's language; more can be added with a text file.
- **Cancel** a copy with **L3 + R3**, or by taking the disc out, with a message that says what happened to the unfinished copy.
- **Pause and resume**: leaving the XMB (opening an application or a game) pauses the copy; it goes on when the XMB is back, and even a copy interrupted by a game start can be continued.
- **Faster copy**: the disc is noticed within 50 ms, the drive is opened at once, no identification reads in the middle of the copy, and the quick check replaces re-reading the whole image.
- **Reliable mount after a copy**: the game's `CONFIG` is copied before the mount, and the mount only counts once the image stays mounted.
- **Taking the disc out of a mounted game**: the console's eject button unmounts the image, and "Remove Disc" in the XMB (triangle menu) ejects the disc and unmounts the game.
- **One plugin file**: copy plugin and overlay are a single `ps2_disc_cache.sprx`.

The full list, with what is inherited and what is not, is in the next section.

## What is new in this fork

| | Original (v0.3) | This fork (v1.0) |
|---|---|---|
| **Installation** | Manual only | **PKG installer** (Full, Lite, Uninstall) **or** manual |
| **Starting a copy** | Notification, you press **R3** within 30 s | Starts **automatically** (the R3 prompt is still in the code, as the `AUTO_COPY` switch in `src/plugin.c`) |
| **Progress display** | Notification text | **Overlay panel** in the XMB with the look and layout of the system's install screen, nearly transparent with faded edges |
| **ISO name** | Volume label of the disc, or the serial | **`<game name> [<serial>].iso`** from a list of 12,679 games |
| **Notifications** | Plain text | **PS2 CD / DVD logo**, game name, and a sound |
| **Sounds** | None | Three XMB sounds (`snd_ps2dc_start`, `snd_ps2dc_done`, `snd_ps2dc_cancel`) added to `system_plugin.rco`; if they are missing, the XMB's own sounds are used |
| **Languages** | English | **Nine languages** (English, Portuguese, French, Spanish, German, Italian, Japanese, Russian, Polish), automatic by console language, extensible through `lang.txt` |
| **Cancelling** | Eject the disc | Eject the disc **or L3 + R3**; separate messages and sound for each |
| **Checking the copy** | Full read-back | **Quick check** by default (regions), `full` or `off` through a settings file |
| **Speed** | Disc noticed after a fixed wait | Disc noticed in 50 ms, 8-byte hashing, no identification reads during the copy |
| **After the copy** | Mounts the ISO | Copies the game's `CONFIG` first and waits until the mount is **stable** |
| **Leaving the XMB** | Not handled | Copy **pauses** and **resumes**; a copy cut by a game start can be continued |
| **Disc icon during a copy** | Can be opened (black screen) | Hidden while copying *(experimental)* |
| **Taking the disc out of a mounted game** | Not handled | Eject button unmounts; XMB "Remove Disc" ejects and unmounts *(experimental)* |
| **Files on the drive** | Loose files in `/dev_hdd0/tmp` | Two tidy folders: `/dev_hdd0/plugins/ps2_disc_cache/` (yours) and `/dev_hdd0/tmp/ps2_disc_cache/` (runtime) |
| **Plugins to load** | One | Still one (the overlay is inside the same file) |
| **Tests** | Host tests of the copy and of the identification | Plus tests of the installer, the overlay layout, the RCO reader and the hooks (host and PowerPC under QEMU) |

## Requirements

- A PS3 model **without PS2 hardware compatibility** (the "non-BC" Fat and Slim models), running **Cobra CFW**. Tested on a **PS3 Fat** and a **PS3 Slim** (developed on **Evilnat 4.93 CEX**). The **Super Slim is not supported**.
- **[webMAN-MOD](https://github.com/aldostools/webMAN-MOD)** installed and working. It mounts the ISO, shows the notifications and plays the sounds. **Recommended: turn off webMAN's mount notifications** (see [below](#recommended-webman-setting)).
- An original **PS2 DVD** (single or dual layer) or **PS2 CD**.
- Free space on the internal hard drive for the whole disc, plus 64 MB.
- For the **Full** install and the sounds: a CFW that lets you write to `/dev_flash` (`/dev_blind`).

## Installation

There are two ways to install it. **Option A** does everything for you. **Option B** is the same thing done by hand, and is also how you add the sounds on a firmware the installer does not know.

Both put the same things on the console:

| What | Where | Needed? |
|---|---|---|
| The plugin, `ps2_disc_cache.sprx` | `/dev_hdd0/plugins/` | Yes |
| **The `ps2_disc_cache` folder**: `lang.txt` (translations) and `ps2disc_cache.titles` (game names) | `/dev_hdd0/plugins/ps2_disc_cache/` | Yes, see the note below |
| One line for the plugin | `/dev_hdd0/boot_plugins.txt` | Yes |
| Three added sounds, inside `system_plugin.rco` | `/dev_flash/vsh/resource/` | Optional (the **Full** install). Without them the XMB's own sounds are used |

> [!NOTE]
> The folder `ps2_disc_cache` is **not** inside the `.sprx`. Without `lang.txt` the plugin falls back to its built-in English texts, and without `ps2disc_cache.titles` your ISOs are named after the disc's volume label or just the serial. The PKG installer copies the folder for you; on a manual install, **do not skip it** (step 3 below).

### Option A: automatic, with the PKG installer

1. **Download** `ps2_disc_cache_installer.gnpdrm.pkg` from the [Releases](../../releases) page.
2. **Copy it to the PS3**: to a USB drive, or to `/dev_hdd0/packages/` (for example over FTP with webMAN).
3. On the XMB go to **Game ▸ Package Manager ▸ Install Package Files ▸ Standard** (on older firmwares: **Game ▸ Install Package Files**) and install it.
4. Open **PS2 Disc Cache Installer** from the Game column. The installer draws its own screen (English or Portuguese, following the console). Use **Up/Down** to choose, **Cross** to confirm and **Circle** to go back or exit:
   - **Install: Full version**: the plugin, the `ps2_disc_cache` folder, the `boot_plugins.txt` line **and** the three sounds in `system_plugin.rco`.
   - **Install: Lite version**: the same without touching `system_plugin.rco`. The plugin then uses the XMB's own sounds.
   - **Uninstall**: asks once more before it does anything.
5. When it finishes, the screen lists what it did. Choose **Exit** and **restart the console**.

What each choice does:

| | Lite | Full |
|---|---|---|
| `/dev_hdd0/plugins/ps2_disc_cache.sprx` | yes | yes |
| `/dev_hdd0/plugins/ps2_disc_cache/` with `lang.txt` and `ps2disc_cache.titles` | yes | yes |
| The plugin's line in `/dev_hdd0/boot_plugins.txt` (added once; the line of the old `ps2dc_overlay.sprx` is removed) | yes | yes |
| The three sounds in `system_plugin.rco` | no | yes, after saving the original to `/dev_hdd0/plugins/ps2_disc_cache/backup/` |

About the Full install and `system_plugin.rco`:

- A stock `system_plugin.rco` is different on every firmware, so the installer does not replace it blindly. It recognises the file by the **table of names** inside it. The package carries the patched RCO for **firmware 4.93** only. If your console's RCO is not exactly that one without our three sounds, the installer **leaves it alone**, installs the plugin as Lite, and says so on the screen.
- Safety: the original is copied first (if that fails nothing is changed), the new file is written under a temporary name, read back and compared, and only then renamed over the old one. If writing fails, the original is put back.
- On any other firmware, use the Lite install and add the sounds yourself with [Option B, step 5](#option-b-manual) (or do not add them).
- If the app closes by itself or something looks wrong, the steps it went through are in `/dev_hdd0/tmp/ps2_disc_cache/installer.log`.

### Option B: manual

You need the release bundle, `ps2_disc_cache_v1.0.zip`, from the [Releases](../../releases) page. It contains:

```
ps2_disc_cache.sprx                 the plugin
ps2_disc_cache/                     the folder that goes next to it
├── lang.txt                          translations
└── ps2disc_cache.titles              game names
rco/4.93/system_plugin.rco          ready-made RCO with the three sounds, for firmware 4.93 only
```

Use any way of copying files to the PS3 (FTP with webMAN, a USB drive with a file manager, multiMAN...).

**1. Remove the old overlay plugin, if you have it.** Delete the line `/dev_hdd0/plugins/ps2dc_overlay.sprx` from `boot_plugins.txt`. The overlay is now inside `ps2_disc_cache.sprx`; with both loaded it would be drawn twice.

**2. Copy the plugin.** Put `ps2_disc_cache.sprx` in `/dev_hdd0/plugins/`.

**3. Copy the folder (this is the step that is easy to forget).** Put the whole `ps2_disc_cache` folder in `/dev_hdd0/plugins/`, so that you end up with:

```
/dev_hdd0/plugins/ps2_disc_cache.sprx
/dev_hdd0/plugins/ps2_disc_cache/lang.txt
/dev_hdd0/plugins/ps2_disc_cache/ps2disc_cache.titles
```

**4. Add the plugin to `/dev_hdd0/boot_plugins.txt`**, keeping webMAN's line:

```
/dev_hdd0/plugins/webftp_server.sprx
/dev_hdd0/plugins/ps2_disc_cache.sprx
```

> [!IMPORTANT]
> Load it **at boot**, through `boot_plugins.txt`. Loading it live from webMAN's VSH menu locks up the XMB.

**5. (Optional) Add the three sounds to the XMB.** They are *added* to `system_plugin.rco`; nothing is replaced, the nine sounds of the XMB stay. Without them the plugin still works and uses the XMB's own sounds (`snd_system_ok` at the start, `snd_trophy` at the end, `snd_cancel` on cancel, `snd_system_ng` on failure).

Always keep a copy of the original `/dev_flash/vsh/resource/system_plugin.rco` somewhere safe first.

*Firmware 4.93 (Evilnat CEX): use the ready-made file.*

1. Copy the original `/dev_flash/vsh/resource/system_plugin.rco` to your computer as a backup.
2. In a browser on the PC or phone open `http://<ps3-ip>/dev_blind?1` (webMAN) to make `/dev_flash` writable.
3. Copy `rco/4.93/system_plugin.rco` over `/dev_flash/vsh/resource/system_plugin.rco`.
4. Open `http://<ps3-ip>/dev_blind?0` to lock `/dev_flash` again.

*Any other firmware: build the RCO from your own file.* The `system_plugin.rco` of each firmware is different, so never copy one from another firmware. On a PC, with [RCOMage](https://github.com/kakaroto/RCOMage) (`./autogen.sh && ./configure && make`), working on a **copy of your own** RCO:

```sh
rcomage dump --ini-dir <RCOMage>/data system_plugin.rco sp.xml    # writes the XML and the resources in the current folder
cp sounds/snd_ps2dc_start.ch0.vag sounds/snd_ps2dc_done.ch0.vag sounds/snd_ps2dc_cancel.ch0.vag .
# In sp.xml, right after the line of snd_trophy, add these three lines
# (the new sounds go last, so no existing sound changes place):
#   <Sound name="snd_ps2dc_start"  src="snd_ps2dc_start.ch*.vag"  format="vag" channels="1" />
#   <Sound name="snd_ps2dc_done"   src="snd_ps2dc_done.ch*.vag"   format="vag" channels="1" />
#   <Sound name="snd_ps2dc_cancel" src="snd_ps2dc_cancel.ch*.vag" format="vag" channels="1" />
rcomage compile --ini-dir <RCOMage>/data --pack-hdr zlib --pack-res zlib --zlib-method default --zlib-level 9 sp.xml system_plugin_new.rco
```

With these options, `dump` followed by `compile` of an unchanged file gives back the original **byte for byte** (check it with `cmp`), so the only change is the three sounds. Then install it as above (back up, `dev_blind?1`, copy over, `dev_blind?0`).

> [!IMPORTANT]
> **Keep the three sounds short.** The ones in `sounds/` are trimmed on purpose (0.9 s, 0.48 s and 0.7 s, 57 KB in all). With the original lengths (1.3 s, 0.8 s and 1.2 s, 90 KB), **every sound of the XMB disappeared** on the console this was developed on, and they came back as soon as the RCO was smaller. The cause is most likely a limit on how much sound data the XMB can load, but that has not been confirmed. If you make your own sounds: mono, 48 kHz, as short as you can, and check after restarting that the XMB's cursor and OK sounds still play.

To test a sound without waiting for a copy: `http://<ps3-ip>/play.ps3?snd_ps2dc_start`. A broken RCO can keep the XMB from starting properly, which is why the original has to be kept.

**6. Restart the console.**

### Recommended webMAN setting

**Turn off webMAN's own notifications for mounting.** The plugin mounts the image quietly and shows its own notification when the game is ready ("PS2 copy complete..."), so webMAN's "... loaded" / mount popups only add a second message at the same moment.

1. Open webMAN's setup page: on the PS3 with **Game → webMAN Games → webMAN Setup → PS3 webMAN [Setup]**, or from a browser on the PC or phone at `http://<ps3-ip>/setup.ps3`.
2. Find the options for the **notifications / info messages shown when a game is mounted** and untick them. The names of the options change a little from one webMAN-MOD version to another, so look for the ones that mention mounting or messages/popups.
3. Press **Save**.

This is only a recommendation: the plugin works with the notifications on, and the notifications of the plugin itself are not affected.

### Checking that it works

After the restart:

- You should see the notification **"PS2 Disc Cache is ready. Insert a PS2 disc."**
- `/dev_hdd0/tmp/ps2_disc_cache/plugin.log` is written. It starts with lines that tell you three things:
  - `console language id N -> code xx` and `lang.txt ... read`: the language that was chosen and that `lang.txt` was found (if it says `NOT FOUND`, the folder of step 3 is missing or misplaced).
  - `system_plugin.rco names 7 (1 start, 2 done, 4 cancel)`: all three sounds were found in the RCO (a smaller number means some are missing and the XMB's sounds stand in for them).
- Insert a PS2 disc. The copy starts by itself and the progress panel appears.

### Uninstalling

**With the installer:** open it again and choose **Uninstall**. It puts the original `system_plugin.rco` back from the copy in `/dev_hdd0/plugins/ps2_disc_cache/backup/` (only if the console's RCO has our sounds and the copy is a valid RCO without them), removes the plugin file and its line in `boot_plugins.txt`, and **keeps** the `ps2_disc_cache` folder (your settings and titles). Restart afterwards.

**By hand:** delete the plugin's line from `boot_plugins.txt`, delete `/dev_hdd0/plugins/ps2_disc_cache.sprx`, and, if you added the sounds, put your backup of `system_plugin.rco` back (`dev_blind?1`, copy, `dev_blind?0`). The `ps2_disc_cache` folder and your ISOs can stay or go. Restart.

### Updating from an earlier version

- Remove the line of `ps2dc_overlay.sprx` from `boot_plugins.txt` (the overlay is part of `ps2_disc_cache.sprx` now).
- Settings and lists moved. Everything you edit lives in `/dev_hdd0/plugins/ps2_disc_cache/`; what the plugin writes while it runs is in `/dev_hdd0/tmp/ps2_disc_cache/`. The old loose files (`/dev_hdd0/tmp/ps2dc_*`, `ps2disc_cache.titles`, `ps2disc_cache.snd`, `ps2disc_cache.verify`) are **not read any more**; move what you want to keep.
- Delete an old `ps2dc_overlay.pos` / `overlay.pos`: the default size and position changed and an old file overrides them.
- Your ISOs keep their names and are still recognised.

## Using it

### Copying a disc

1. Insert the PS2 disc. If its ISO is not on the drive yet, the XMB shows **"Copying PS2 disc: \<game name\>. Press L3 + R3 to cancel."** with the PS2 disc logo (the CD logo for a CD, the DVD disc for a DVD) and the start sound.
2. The **progress panel** appears in the bottom-right corner: the disc picture, the name of the game and its size in GB on the left; "Copying..." / "Do not remove the disc", the progress bar and the percentage on the right. While the copy is checked it says "Verifying copy...".
3. When the image is mounted, you get **"PS2 copy complete: \<game name\>. Start the game from the disc icon in the Game menu."** with the end sound, and the panel goes away.
4. **Start the game from the disc icon in the Game column.** That icon now stands for the mounted image.

> [!IMPORTANT]
> **Do not start the game while it is still copying.** Until the ISO is mounted, the system tries to boot the physical disc, which ends in a black screen on a console without PS2 hardware. The plugin hides the disc icon during the copy to prevent this (an [experimental feature](#experimental-features)); if you can see it, wait for the "PS2 copy complete" notification before using it.

### Cancelling

- **Take the disc out.** The unfinished copy is deleted and you are told so: *"PS2 disc removed. Copy cancelled."*, the name of the game, and *"Unfinished copy deleted. Reinsert the disc to start again."*. The cancel sound plays.
- **Press L3 + R3 together** (on any controller). The unfinished copy is deleted, the disc icon comes back, and the disc is **not** ejected.

If a copy fails (for example the hard drive is full, or the final check does not pass) the unfinished file is removed, the XMB's error sound plays, and the notification says what to do. Technical details only go to the log.

### Leaving the XMB during a copy

Opening an application or a game does not cancel the copy: it **pauses**, and goes on by itself when you are back in the XMB. If the XMB itself is closed (starting a game can do that), the partial file stays on the drive; when the plugin is loaded again and the same disc is in the drive, the copy **continues** from near the end of what was already written (the last 8 MB are read again, the rest is kept and checked at the end).

### Taking the disc out of a mounted game

- **The console's eject button:** the disc comes out and the plugin unmounts the image.
- **"Remove Disc" in the XMB** (triangle menu of the disc icon): the plugin ejects the real disc and unmounts the image. The XMB's own function does not know about the mounted image, so the plugin intercepts it while one of its images is mounted. This is an [experimental feature](#experimental-features); `overlay.noeject` turns it off.

### Speed and checking the copy

How fast it copies is limited by the PS3's optical drive (a DVD reads at roughly 4 to 11 MB/s). The plugin takes care of everything around it: it notices the disc in 50 ms, opens the drive at once, hashes the data while it copies and does not interrupt the drive with identification reads.

The check at the end is **quick** by default: the size is compared and about 128 MB spread over the image (the first and last regions and six in between) are read back from the hard drive and compared with what was read from the disc. To read the whole image back, write `full` in `/dev_hdd0/plugins/ps2_disc_cache/verify`; to skip the read-back, write `off`.

## Configuration

Everything you can edit is in **`/dev_hdd0/plugins/ps2_disc_cache/`**. What the plugin writes while it runs (logs, the progress file, markers) is in `/dev_hdd0/tmp/ps2_disc_cache/`. Settings that do not exist use their defaults, so the folder works as installed.

| File (in `/dev_hdd0/plugins/ps2_disc_cache/`) | What it does |
|---|---|
| `lang.txt` | All the texts of the plugin, per language. See [Languages](#languages) |
| `ps2disc_cache.titles` | Serial to game name list. See [Game names](#game-names) |
| `verify` | `full` or `off` instead of the default quick check |
| `sound` | Which sound plays at start, end, failure and cancel. See [Sounds](#sounds) |
| `overlay.off` | Create it to turn the progress panel off (the copy and its notifications are not affected) |
| `overlay.test` | Create it to draw a test text in the panel without a copy running (to tune the position) |
| `overlay.pos` | `x y size [width height]`: position and size of the panel (re-read within 3 s, so you can tune it over FTP) |
| `overlay.box` | `radius alpha texture [plugin]`: the panel's background. Without the file it is the system dialog look |
| `overlay.nobox` | Create it to turn the background off (the text and the bar stay) |
| `overlay.fade` | Width of the faded left and right edges (default 80, 0 = none) |
| `overlay.border` | `thickness [alpha]`: a white border (off by default) |
| `overlay.rate` | Seconds between text updates |
| `overlay.noeject` | Create it to turn off the "Remove Disc" interception |

The panel's layout, every setting above and the technical notes are in [`overlay/README.md`](overlay/README.md).

### Languages

The plugin speaks the **language of the console** (`language = auto` at the top of `lang.txt`), in nine languages. Write a code, for example `language = fr`, to force one. English is also built into the plugin, so a missing or damaged `lang.txt` still works, and a text missing from a translation keeps its English version. A console in any other language gets English.

| Code | Language | Notes |
|---|---|---|
| `en` | English | Built into the plugin |
| `pt` | Portuguese | European and Brazilian share `pt` |
| `fr` | French | Added in this version |
| `es` | Spanish | Added in this version |
| `de` | German | Added in this version |
| `it` | Italian | Added in this version |
| `ja` | Japanese | Added in this version |
| `ru` | Russian | Added in this version |
| `pl` | Polish | Added in this version |

The French, Spanish, German, Italian, Japanese, Russian and Polish texts are new, and they were written without a native speaker's review and have not been seen on a console yet (only Portuguese has been confirmed there). If a text sounds wrong, edit it in `lang.txt` (it is a plain UTF-8 file) or send a correction. The overlay understands UTF-8, so accents, Cyrillic and Japanese characters are drawn by the XMB's own font. The whole file is read at once (the buffer in `src/lang.h` is 64 KB; the file is about 24 KB). The PKG installer's own screen is separate and is still English or Portuguese only.

To add another language: copy the `[en]` block of `lang.txt`, change the code, translate the texts (`{1}` `{2}` `{3}` are values the plugin fills in, `\n` is a line break), and, if the code is not one of those in `lang_code_of` in `src/lang.h` (`ja en fr es de it pt ru ko zh fi sv da no pl tr`), add it there for the console languages that should use it. Korean, Chinese, Finnish, Swedish, Danish, Norwegian and Turkish are already mapped and only need a section in `lang.txt`.

### Game names

The disc only carries its serial, so the names come from `ps2disc_cache.titles`: one game per line, `SCES54219 Buzz! Junior - Jungle Party` (the serial without separators, upper case, then the title). The first matching line wins, so **put your own lines at the top**; lines starting with `#` are comments. The list that ships has 12,679 games and was built from the [PCSX2](https://github.com/PCSX2/pcsx2) game database with `python3 tools/make_titles.py GameIndex.yaml ps2disc_cache.titles` (or `--download` instead of the file name). Titles are cleaned for file names (`:` becomes ` -`, `[ ]` become `( )`, accents are dropped).

With the list, ISOs are saved as `<name> [<serial>].iso` and the name appears in the notifications and in the panel. For a serial that is not in the list, the disc's volume label is used, and failing that just the serial. The serial always stays in the name; it is what finds the image again. ISOs already on the drive keep their names.

### Sounds

The plugin plays its own sounds together with its notifications: `snd_ps2dc_start` when a copy starts, `snd_ps2dc_done` when the image is mounted, `snd_ps2dc_cancel` when a copy is interrupted, and the XMB's own `snd_system_ng` when it fails. The first three are the sounds [added to `system_plugin.rco`](#installation). If they are not there, the XMB's own sounds stand in for them, so there is always a sound.

To use other sounds, write up to four words in `sound`: `start done fail cancel`. Each one is the name of a sound of the XMB (`snd_system_ok`, `snd_trophy`, `snd_cancel`...), a digit (webMAN's own numbers: 8 is `snd_system_ok`, 9 is `snd_system_ng`), or `-` for silence. A missing word keeps its default.

## Troubleshooting

Start with the logs, in `/dev_hdd0/tmp/ps2_disc_cache/`: `plugin.log` (the copy part: it records the copy speed every 5 %, and the last lines show where something went wrong) and `overlay.log` (the panel).

| Problem | What to check |
|---|---|
| Nothing happens when I insert a disc | Is the plugin line in `boot_plugins.txt`, and did you see "PS2 Disc Cache is ready" after the restart? Look at `plugin.log`. It does not work on PS3HEN |
| The XMB locks up at boot after installing | Remove the plugin's line from `boot_plugins.txt` (webMAN FTP or recovery), and make sure it is not also loaded from webMAN's VSH menu |
| Black screen when I start the game | The copy was still running, or the ISO was not mounted. Wait for "PS2 copy complete" and start from the disc icon |
| The texts are in English although the console is not | `plugin.log` has `console language id N -> code xx` and how many texts `lang.txt` gave. Nine languages are shipped (`en pt fr es de it ja ru pl`); write `language = fr` (or another code) to force one |
| The ISO has the serial in its name, not the game | The list has no line for that serial, or `ps2disc_cache.titles` is not in `/dev_hdd0/plugins/ps2_disc_cache/`. Add your own line at the top of the file |
| No sounds from the plugin | The three sounds are not in `system_plugin.rco` (the XMB's own sounds then play instead). Check `plugin.log`: `system_plugin.rco names 7` means all three were found |
| **All** XMB sounds are gone | The sound data of `system_plugin.rco` is too big. Put your backup RCO back and use the trimmed sounds of `sounds/` (see the note in [Option B](#option-b-manual)) |
| No progress panel | Create `overlay.test` to see a fixed text. Check `overlay.log`. If a crash marker exists in `/dev_hdd0/tmp/ps2_disc_cache/` (`overlay.crash`, `overlay.boxcrash`, `overlay.hookcrash`, `overlay.ejectcrash`), that part turned itself off after a failure: delete the marker to try again |
| The panel is in the wrong place or the text sticks out | Edit `overlay.pos` over FTP while `overlay.test` is on screen. An `overlay.pos` from an older version overrides the defaults: delete it |
| webMAN's own "... loaded" popups appear when it mounts | Turn them off in webMAN's setup page: see [Recommended webMAN setting](#recommended-webman-setting) |

If you open an issue, please attach `plugin.log` (and `overlay.log` for a problem with the panel).

## Known limitations

- **CFW only.** Not compatible with PS3HEN.
- **It uses the PS3's own PS2 emulator** (`ps2_netemu`): compatibility and performance are what that emulator gives.
- **No real Yes/No dialog.** The system message dialog hangs the XMB when a plugin opens it. That is why the original asked for **R3**. This fork copies automatically instead; to bring the R3 question back, set `#define AUTO_COPY` to `0` in `src/plugin.c` and rebuild.
- **PS2 CDs** are copied as a 2048-byte ISO of the data track. CD audio tracks are not copied, so the few CD games that play music from audio tracks will be silent. Not tested on a console.
- **Dual-layer DVDs** are copied whole; this was tested to completion with Gran Turismo 4 (PAL, 5.66 GB) in the original project.
- **Languages:** nine are shipped (English, Portuguese, French, Spanish, German, Italian, Japanese, Russian, Polish); only Portuguese has been seen on a console. Other consoles get English until someone adds a `[xx]` block.
- **The installer replaces `system_plugin.rco` only on firmware 4.93.** Elsewhere it installs the Lite version; add the sounds by hand (or leave them out).
- **Only two consoles and a few games have been tested** so far (a PS3 Fat and a PS3 Slim). The **Super Slim is not supported**. Reports from other firmwares are very welcome.

## Experimental features

These work from analysis of the system software and from console logs, and have had less testing than the rest. Each one **fails safe**: when something does not work as expected, it turns itself off or goes back to the normal behaviour.

| Feature | What it does | If it gives trouble |
|---|---|---|
| **Disc icon hidden during a copy** | Sends Cobra storage events at the start so the disc icon cannot be opened by mistake; it comes back when the copy ends, is cancelled or fails | It checks itself as it goes and brings the icon back at once if anything fails. A leftover hidden icon is shown again at the next start |
| **"Remove Disc" in the XMB** | Intercepts the XMB's eject function while a PS2 image of the plugin is mounted, ejects the disc and unmounts | Create `overlay.noeject` to turn it off. A failed call leaves `overlay.ejectcrash`, which keeps it off until deleted |
| **Pause and resume** | Waits while the XMB is not the foreground, and continues a copy that a game start interrupted | A copy can always be cancelled, and the partial file is then deleted |
| **Console language detection** | Reads the language from the VSH; only Portuguese has been confirmed on a console, so the ids of the other languages (and the new translations) are untested | The plugin falls back to English; force a language in `lang.txt` |
| **PKG installer, Full install** | Replaces `system_plugin.rco` with the patched one and keeps the original | The original is saved to `/dev_hdd0/plugins/ps2_disc_cache/backup/`; Uninstall puts it back. `installer.log` shows what happened |

## Building from source

You need `powerpc64-linux-gnu-gcc` and `-ld` (on Debian/Ubuntu: `gcc-powerpc64-linux-gnu`), Python 3 with `pyelftools`, and a [PSL1GHT](https://github.com/ps3dev/PSL1GHT) checkout for its headers.

```sh
# the plugin and the overlay, as ONE module
PSL1GHT=/path/to/PSL1GHT python3 build.py          # -> build/ps2_disc_cache.prx (unsigned)
```

The `.prx` is unsigned. To load it as `ps2_disc_cache.sprx` it has to be signed the same way as webMAN's `webftp_server.sprx`; save the result as `build/ps2_disc_cache.sprx`.

The installer package needs the PS3 toolchain (`PS3DEV` and `PSL1GHT`, with `ppu-gcc`, `make_self_npdrm`, `sprxlinker`, `package_finalize`):

```sh
sh installer/make_payload.sh                        # plugin + the 4.93 RCO into the package's payload
cd installer && make pkg                            # -> ps2_disc_cache_installer.gnpdrm.pkg
```

To support another firmware in the installer, give `installer/build_payload.py` another `--rco 4.92=other/system_plugin.rco` (an RCO of **that** firmware with the three sounds added by RCOMage). The package then carries one RCO per firmware and picks the one whose names match.

**Tests.** The logic is tested on a computer, without a console (run these from the repository's root):

```sh
python3 tests/verify_prx.py                          # PRX structure, relocations, imports
python3 tests/tocchk.py build/plugin.elf             # TOC-relative accesses
gcc -Itests tests/test_copy.c -o tests/test_copy && tests/test_copy
gcc tests/test_identity.c -o tests/test_identity && tests/test_identity
cc -std=gnu11 -O1 -fno-builtin -fno-pie -no-pie -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -Wno-misleading-indentation -Itests -o tests/test_overlay tests/test_overlay.c -lm && tests/test_overlay
sh installer/tests/run_tests.sh                      # the installer's logic
```

The hook tests (`tests/run_hook_test.sh`, `run_eject_hook_test.sh`, `run_exec_hook_test.sh`) run PowerPC code under `qemu-user`.

## Repository layout

| Path | Contents |
|---|---|
| `src/plugin.c` | The copy part: disc detection, copy, check, mount, notifications, sounds |
| `src/identity.h`, `src/rco.h`, `src/lang.h`, `src/paths.h` | Disc identification (ISO 9660, `SYSTEM.CNF`, fingerprint); the reader of `system_plugin.rco`'s names; translations; the two folders |
| `src/module.S`, `src/module.ld` | Module info, exports and imports, linker script |
| `overlay/` | The progress panel and the hooks (eject, drawing); same module as the plugin. See [`overlay/README.md`](overlay/README.md) |
| `installer/` | The PKG installer (screen, logic, payload builder). See [`installer/README.md`](installer/README.md) |
| `data/ps2_disc_cache/` | The folder that goes to `/dev_hdd0/plugins/`: `lang.txt` (nine languages) and `ps2disc_cache.titles` |
| `docs/images/` | The screenshots used by this README |
| `sounds/` | The three sounds as VAG (and the WAV sources) |
| `system_plugin.rco` | The RCO with the three sounds, for firmware 4.93 |
| `tools/make_titles.py` | Builds the titles list from the PCSX2 game database |
| `build.py`, `build_prx.py`, `shim/` | Build, conversion of the linked ELF into a PRX, minimal libc headers for the PSL1GHT headers |
| `tests/` | Host tests, PRX checks and the PowerPC hook tests |
| `CHANGELOG.md` | What changed, version by version |

## Credits

- **[Calyps0man](https://github.com/Calyps0man)**: the idea, the original project ([PS2-on-NON-BC-PS3s](https://github.com/Calyps0man/PS2-on-NON-BC-PS3s)) and its hardware testing.
- **Claude** (Anthropic): plugin code, overlay, installer, build tooling and tests. **ChatGPT** (OpenAI): the initial prototype the original grew from.
- [PSL1GHT](https://github.com/ps3dev/PSL1GHT): headers and the PRX import layout.
- [webMAN-MOD](https://github.com/aldostools/webMAN-MOD): ISO mounting, notifications and sound playback, and the reference plugin layout.
- [RCOMage](https://github.com/kakaroto/RCOMage): editing `system_plugin.rco`.
- [PCSX2](https://github.com/PCSX2/pcsx2): the game database the titles list comes from (GPL-3.0).
- Liberation Mono (SIL Open Font License): the installer's font.
- Cobra and the Evilnat CFW.
- The three sounds were made from sounds of the PS2 system software.

## License

The code is **GPL-3.0-or-later** (see [`LICENSE`](LICENSE)). The titles list is derived from the PCSX2 game database, which is GPL-3.0.

`system_plugin.rco` (and `rco/4.93/system_plugin.rco` in the release bundle) is a system file of the PS3 firmware, © Sony Interactive Entertainment, with three sounds added. It is **not** covered by the GPL and is only provided so that the installer and the manual install can add the sounds on firmware 4.93.
