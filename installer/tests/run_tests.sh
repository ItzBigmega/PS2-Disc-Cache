#!/bin/sh
# Host tests of the installer: builds a payload from the RCO fixtures (the stock one is the patched one without our names)
# and runs installer/tests/test_installer.c against a folder that stands for the console's disks.
set -e
cd "$(dirname "$0")/../.."
F=tests/fixtures
python3 tests/make_rco_fixtures.py >/dev/null
P=$(mktemp -d)
printf 'SCE\0\0\0\0\2' > $P/signed.sprx; head -c 200 /dev/zero >> $P/signed.sprx
printf 'not a signed sprx' > $P/rco_as_sprx.sprx
! python3 installer/build_payload.py --sprx $P/rco_as_sprx.sprx --rco 4.93=$F/rco_all.rco --out $P/x >/dev/null 2>&1
! python3 installer/build_payload.py --sprx $P/signed.sprx --out $P/x >/dev/null 2>&1
python3 installer/build_payload.py --sprx $P/signed.sprx --rco 4.93=$F/rco_all.rco --out $P/payload
cc -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function -o $P/ti installer/tests/test_installer.c
$P/ti $P/box $P/payload $F/rco_stock.rco $F/rco_all.rco $F/rco_other.rco
rm -rf $P
# the text drawing of the installer's own screen (ui.h) and the font
U=$(mktemp -d)
cc -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -o $U/tui installer/tests/test_ui.c
$U/tui $U
rm -rf $U
