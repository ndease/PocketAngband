# PocketAngband
#
#   make            build the desktop simulator (needs SDL2)
#   make run        build and run the simulator
#   make test       run the unit tests (controls, file system)
#   make fonts      regenerate src/fonts/*.c from Angband's .fon files
#
# The Pocket (RISC-V / openfpga-litex) build is described in docs/DESIGN.md.

ANGBAND  := vendor/angband
ANGSRC   := $(ANGBAND)/src
BUILD    := build
CC       ?= cc

# Angband's own list of game objects (ZFILES + ANGFILES0) from Makefile.src.
ANG_LIST := $(shell sed -n -e '/^ZFILES = /,/^$$/p' -e '/^ANGFILES0 = /,/^$$/p' \
                $(ANGSRC)/Makefile.src | grep -o '[a-z0-9/_-]*\.o') buildid.o
VERSION  := $(shell sed -n 's/^VERSION = //p' $(ANGSRC)/Makefile.src)

SDL_CFLAGS := $(shell sdl2-config --cflags)
SDL_LIBS   := $(shell sdl2-config --libs)

WARN     := -Wall -Wno-unused-parameter
CFLAGS   ?= -O2 -g
CFLAGS   += $(WARN) -std=c99 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE
# PRIVATE_USER_PATH: keep prefs and character dumps in the RAM file system's
# /user (saved with the game) instead of Angband's Unix default ~/.angband.
ANG_CFLAGS := $(CFLAGS) -w -I$(ANGSRC) -DBUILD_ID=$(VERSION) \
              -DPRIVATE_USER_PATH='"/user"'
POCKET_CFLAGS := $(CFLAGS) -I$(ANGSRC) -Isrc $(SDL_CFLAGS)

ANG_OBJS := $(addprefix $(BUILD)/angband/,$(ANG_LIST))
POCKET_SRCS := src/pocket-main.c src/pocket-term.c src/pocket-input.c \
               src/controls.c src/vfs.c src/script.c src/hal-sdl.c \
               src/fonts/font_5x8.c src/fonts/font_8x12.c src/fonts/font_12x24.c
POCKET_OBJS := $(patsubst src/%.c,$(BUILD)/pocket/%.o,$(POCKET_SRCS))

EXE := pocketangband

# The game data archive: the part of Angband's lib/ the game reads.
PAK_DIRS := gamedata customize help screens
PAK      := $(BUILD)/game.pak

all: $(EXE) $(PAK)

$(PAK): tools/mkpak.py $(shell find $(addprefix $(ANGBAND)/lib/,$(PAK_DIRS)) -type f)
	@mkdir -p $(BUILD)
	python3 -I tools/mkpak.py pack $@ $(ANGBAND)/lib $(PAK_DIRS)

$(EXE): $(ANG_OBJS) $(POCKET_OBJS)
	$(CC) -o $@ $^ $(SDL_LIBS) -lm

# z-file.c is Angband's only file-system code: point it at the RAM file
# system (src/vfs.h) instead of the C library.
$(BUILD)/angband/z-file.o: ANG_EXTRA := -include src/vfs-redirect.h -Isrc
$(BUILD)/angband/z-file.o: src/vfs-redirect.h src/vfs.h

$(BUILD)/angband/%.o: $(ANGSRC)/%.c
	@mkdir -p $(dir $@)
	@echo "  CC  $<"
	@$(CC) $(ANG_CFLAGS) $(ANG_EXTRA) -c -o $@ $<

$(BUILD)/pocket/%.o: src/%.c src/*.h
	@mkdir -p $(dir $@)
	$(CC) $(POCKET_CFLAGS) -c -o $@ $<

run: $(EXE) $(PAK)
	@mkdir -p run
	./$(EXE)

test: $(BUILD)/test_controls $(BUILD)/test_vfs
	./$(BUILD)/test_controls
	./$(BUILD)/test_vfs

$(BUILD)/test_vfs: tests/test_vfs.c src/vfs.c src/vfs.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -o $@ tests/test_vfs.c src/vfs.c

$(BUILD)/test_controls: tests/test_controls.c src/controls.c src/controls.h src/hal.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -o $@ tests/test_controls.c src/controls.c

FONTS := 5x8 8x12 12x24
fonts:
	@for f in $(FONTS); do \
		python3 -I tools/fon2c.py $(ANGBAND)/lib/fonts/$${f}x.fon font_$$f > src/fonts/font_$$f.c; \
	done

# --- RISC-V builds: QEMU and the Pocket --------------------------------------
#
#   make qemu                 build/rv/qemu.elf, for QEMU's "virt" machine
#   make qemu-run             run it headless; SCRIPT=file drives the buttons,
#                             ARGS=-n starts a new character
#   make pocket               build/pocket-sd/: the program, game data and
#                             data.json laid out as on the SD card
#
# Both use the Pocket's CPU target and newlib, and share every object except
# the HAL. The toolchain is the xPack riscv-none-elf-gcc unpacked into
# toolchain/riscv (not in git; see README).

RISCV_PREFIX ?= toolchain/riscv/bin/riscv-none-elf-
RV_CC     := $(RISCV_PREFIX)gcc
RV_ARCH   := -march=rv32imafdc_zicsr_zifencei -mabi=ilp32d -mcmodel=medany
RV_CFLAGS := -O2 -g $(WARN) -std=c99 -D_DEFAULT_SOURCE $(RV_ARCH) \
             -ffunction-sections -fdata-sections
RV_ANG_CFLAGS := $(RV_CFLAGS) -w -I$(ANGSRC) -DBUILD_ID=$(VERSION) \
                 -DPRIVATE_USER_PATH='"/user"'
RV_LDFLAGS := $(RV_ARCH) -nostartfiles -Lsrc/rv -Wl,--gc-sections \
              -Wl,--no-warn-rwx-segments
RV_DIR    := $(BUILD)/rv
RV_COMMON := src/pocket-main.c src/pocket-term.c src/pocket-input.c \
             src/controls.c src/vfs.c src/newlib-stubs.c \
             src/fonts/font_5x8.c src/fonts/font_8x12.c src/fonts/font_12x24.c
RV_OBJS   := $(addprefix $(RV_DIR)/angband/,$(ANG_LIST)) \
             $(patsubst src/%.c,$(RV_DIR)/pocket/%.o,$(RV_COMMON)) \
             $(RV_DIR)/pocket/rv/start.o

$(RV_DIR)/angband/z-file.o: RV_EXTRA := -include src/vfs-redirect.h -Isrc
$(RV_DIR)/angband/z-file.o: src/vfs-redirect.h src/vfs.h

$(RV_DIR)/angband/%.o: $(ANGSRC)/%.c
	@mkdir -p $(dir $@)
	@echo "  RV  $<"
	@$(RV_CC) $(RV_ANG_CFLAGS) $(RV_EXTRA) -c -o $@ $<

$(RV_DIR)/pocket/%.o: src/%.c src/*.h
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_CFLAGS) -I$(ANGSRC) -Isrc -c -o $@ $<

$(RV_DIR)/pocket/rv/start.o: src/rv/start.S
	@mkdir -p $(dir $@)
	$(RV_CC) $(RV_ARCH) -c -o $@ $<

# QEMU: files, screenshots and the button script go through semihosting.
QEMU_ELF  := $(RV_DIR)/qemu.elf
QEMU_OBJS := $(RV_OBJS) $(RV_DIR)/pocket/script.o $(RV_DIR)/pocket/hal-qemu.o

qemu: $(QEMU_ELF) $(PAK)

$(QEMU_ELF): $(QEMU_OBJS) src/rv/qemu.ld src/rv/sections.ld
	$(RV_CC) $(RV_LDFLAGS) -specs=semihost.specs -T qemu.ld \
		-o $@ $(QEMU_OBJS) -lm
	@$(RISCV_PREFIX)size $@

comma := ,
QEMU_SAVE ?= run/qemu-save.pak
QEMU_ARGS = -machine virt -m 64M -bios none -nographic -monitor none \
	-serial none -kernel $(QEMU_ELF) \
	-device loader,file=$(PAK),addr=0x83000000,force-raw=on \
	$(if $(wildcard $(QEMU_SAVE)),-device loader$(comma)file=$(QEMU_SAVE)$(comma)addr=0x83800000$(comma)force-raw=on) \
	-semihosting-config enable=on,target=native,arg=pocketangband$(foreach a,$(ARGS),$(comma)arg=$(a))$(if $(SCRIPT),$(comma)arg=script=$(SCRIPT))$(comma)arg=save=$(QEMU_SAVE)

qemu-run: qemu
	@mkdir -p run
	qemu-system-riscv32 $(QEMU_ARGS)

# Pocket: an SD card tree to copy onto the card's root. The program is the
# raw image the core copies to 0x40000000; pkg/data.json defines the slots.
# The core itself (core.json, video.json, bitstream) comes from the forked
# openfpga-litex gateware build; see docs/DESIGN.md, "Hardware bring-up".
POCKET_ELF     := $(RV_DIR)/pocket.elf
POCKET_OBJS    := $(RV_OBJS) $(RV_DIR)/pocket/hal-pocket.o \
                  $(RV_DIR)/pocket/rv/pocket-syscalls.o
POCKET_CORE_ID ?= PocketAngband.Angband
POCKET_SD      := $(BUILD)/pocket-sd
POCKET_ASSETS  := $(POCKET_SD)/Assets/riscv/$(POCKET_CORE_ID)

pocket: $(POCKET_ASSETS)/pocketangband.bin $(POCKET_ASSETS)/pocketangband.pak \
        $(POCKET_SD)/Cores/$(POCKET_CORE_ID)/data.json
	@find $(POCKET_SD) -type f | sort

$(POCKET_ELF): $(POCKET_OBJS) src/rv/pocket.ld src/rv/sections.ld
	$(RV_CC) $(RV_LDFLAGS) -specs=nosys.specs -T pocket.ld \
		-Wl,-Map,$@.map -o $@ $(POCKET_OBJS) -lm
	@$(RISCV_PREFIX)size $@

$(POCKET_ASSETS)/pocketangband.bin: $(POCKET_ELF)
	@mkdir -p $(dir $@)
	$(RISCV_PREFIX)objcopy -O binary $< $@

$(POCKET_ASSETS)/pocketangband.pak: $(PAK)
	@mkdir -p $(dir $@)
	cp $< $@

$(POCKET_SD)/Cores/$(POCKET_CORE_ID)/data.json: pkg/data.json
	@mkdir -p $(dir $@)
	cp $< $@

clean:
	rm -rf $(BUILD) $(EXE)

.PHONY: all run test fonts clean qemu qemu-run pocket
