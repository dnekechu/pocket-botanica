ifneq ($(strip $(PVSNESLIB_HOME)),)
$(error "Please create an environment variable PVSNESLIB_HOME by following this guide: https://github.com/alekmaul/pvsneslib/wiki/Installation")
endif

export PVSNESLIB_HOME := $(CURDIR)/../pvsneslib-home/pvsneslib

# ROMNAME is used in snes_rules file (game name: see README.md)
export ROMNAME := musiclab
export ROMTITLE := MUSIC LAB

# Music playground: every .it listed here becomes one module in the soundbank
# (symbol MOD_<FILENAME> = <name without extension>, index = position listed;
# spcLoad(index) switches tracks at runtime).
# To add a track: drop the .it into res/, list it here (order = track number),
# then add its MOD_ symbol + display name to the tables in src/main.c.
# NOTE: the soundbank lives in bank 5 (32 KB). Each module costs roughly
# 7-10 KB of .bnk data — see README.md before adding many tracks.
AUDIOFILES := ../game/res/pocket_botanica_garden.it res/dawn_flute.it res/pollen.it
export SOUNDBANK := soundbank
SMCONVFLAGS := -s -o $(SOUNDBANK) -V -b 5

# See game/Makefile: soundbank.asm incbin's soundbank.bnk; without this chain
# a stale .bnk (equal/newer mtimes after checkout) skips smconv and the new
# module never reaches the ROM.
$(SOUNDBANK).asm: $(SOUNDBANK).bnk
$(SOUNDBANK).bnk: $(AUDIOFILES)
	@echo Compiling Soundbank ...
	$(SMCONV) $(SMCONVFLAGS) $^

include $(PVSNESLIB_HOME)/devkitsnes/snes_rules

# snes_rules provides the %.sfc link rule and the $(SOUNDBANK).asm rule
# (smconv runs automatically from AUDIOFILES); the default goal must be
# defined here (snes_rules has no `all` target).
.PHONY: all clean

all: $(ROMNAME).sfc

clean: cleanBuildRes cleanRom cleanAudio