# Builds installer/ps2_disc_cache_installer.pkg (PSL1GHT toolchain: PS3DEV and PSL1GHT set, as for any PSL1GHT sample).
#   1. python3 build_payload.py --sprx <signed ps2_disc_cache.sprx> --rco 4.93=<system_plugin.rco with the 3 sounds>
#   2. make pkg      # builds ps2_disc_cache_installer.gnpdrm.pkg (the one to install): strip + sprxlinker + package_finalize as PSL1GHT's ppu_rules do
# Not run by the author (no PSL1GHT where this was written): the names of the tools are the ones of PSL1GHT's ppu_rules.
ifeq ($(strip $(PSL1GHT)),)
$(error "Set PSL1GHT (and PS3DEV) as for any PSL1GHT project")
endif
TITLE     := PS2 Disc Cache Installer
APPID     := PS2DCINST
CONTENTID := UP0001-$(APPID)_00-0000000000000000
TARGET    := ps2_disc_cache_installer
PKGDIR    := build/pkg
CC        := ppu-gcc
MACHDEP   := -mhard-float -fmodulo-sched -ffunction-sections -fdata-sections   # as PSL1GHT's ppu_rules
CFLAGS    := -O2 -Wall -mcpu=cell $(MACHDEP) -Isrc -I$(PSL1GHT)/ppu/include -I$(PORTLIBS)/include
LDFLAGS   := -L$(PSL1GHT)/ppu/lib -lrsx -lgcm_sys -lio -lsysutil -lsysmodule -lrt -llv2 -lm
# The tools of PSL1GHT are installed in $(PS3DEV)/bin (PSL1GHT itself when PS3DEV is not set): sfo, pkg, make_self_npdrm,
# sprxlinker, package_finalize, sfo.xml (as PSL1GHT's ppu_rules uses them).
TOOLS     := $(if $(strip $(PS3DEV)),$(PS3DEV),$(PSL1GHT))/bin
SFO       := $(TOOLS)/sfo
PKG       := $(TOOLS)/pkg
SELF      := $(TOOLS)/make_self_npdrm
STRIP     := ppu-strip
SPRXLINK  := $(TOOLS)/sprxlinker
FINALIZE  := $(TOOLS)/package_finalize
SFOXML    := $(TOOLS)/sfo.xml

.PHONY: pkg clean test
pkg: $(TARGET).pkg

build/$(TARGET).elf: src/main.c src/ins.h src/sha1.h ../src/rco.h
	@mkdir -p build
	$(CC) $(CFLAGS) -o build/$(TARGET).full.elf src/main.c $(LDFLAGS)
	$(STRIP) build/$(TARGET).full.elf -o $@
	$(SPRXLINK) $@

$(TARGET).pkg: build/$(TARGET).elf pkgfiles/USRDIR/payload/ps2_disc_cache.sprx
	rm -rf $(PKGDIR) && mkdir -p $(PKGDIR)/USRDIR
	$(SELF) build/$(TARGET).elf $(PKGDIR)/USRDIR/EBOOT.BIN $(CONTENTID)
	$(SFO) --title "$(TITLE)" --appid "$(APPID)" -f $(SFOXML) $(PKGDIR)/PARAM.SFO
	cp -r pkgfiles/USRDIR/payload $(PKGDIR)/USRDIR/payload
	[ ! -f pkgfiles/ICON0.PNG ] || cp pkgfiles/ICON0.PNG $(PKGDIR)/ICON0.PNG
	$(PKG) --contentid $(CONTENTID) $(PKGDIR)/ $@
	cp $@ $(TARGET).gnpdrm.pkg
	$(FINALIZE) $(TARGET).gnpdrm.pkg

test:
	sh tests/run_tests.sh

clean:
	rm -rf build $(TARGET).pkg $(TARGET).gnpdrm.pkg
