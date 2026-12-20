#!/bin/sh
# Makes the payload of the installer from the project's own files, from any folder:
#   plugin: build/ps2_disc_cache.sprx (the signed plugin, if you sign into build/), else ps2_disc_cache.sprx in the root
#   RCO:    system_plugin.rco in the root (with the three sounds), tagged 4.93
# build/ps2_disc_cache.prx is the UNSIGNED output of build.py: it has to be signed first (the installer refuses an unsigned one).
set -e
R="$(cd "$(dirname "$0")/.." && pwd)"
if [ -f "$R/build/ps2_disc_cache.sprx" ]; then S="$R/build/ps2_disc_cache.sprx"
elif [ -f "$R/ps2_disc_cache.sprx" ]; then S="$R/ps2_disc_cache.sprx"
else echo "No signed plugin: sign $R/build/ps2_disc_cache.prx and save it as $R/build/ps2_disc_cache.sprx (or $R/ps2_disc_cache.sprx)"; exit 1; fi
[ -f "$R/system_plugin.rco" ] || { echo "No $R/system_plugin.rco"; exit 1; }
echo "plugin: $S"
python3 "$R/installer/build_payload.py" --sprx "$S" --rco "${1:-4.93}=$R/system_plugin.rco"
