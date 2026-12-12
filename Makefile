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

# The simulator shows openfpgaOS's 320x240 screen, as the Pocket build does.
# make SCREEN=400 builds pocketangband-400 instead, the 400x360 layout of
# the earlier openfpga-litex route.
SCREEN ?= 320
ifeq ($(SCREEN),400)
POCKET_OBJDIR := $(BUILD)/pocket-400
EXE := pocketangband-400
else
POCKET_CFLAGS += -DPOCKET_SCREEN_320 -DPOCKET_SCALE=3
POCKET_OBJDIR := $(BUILD)/pocket-320
EXE := pocketangband
endif

ANG_OBJS := $(addprefix $(BUILD)/angband/,$(ANG_LIST))
POCKET_SRCS := src/pocket-main.c src/pocket-term.c src/pocket-input.c \
               src/controls.c src/vfs.c src/script.c src/hal-sdl.c \
               src/fonts/font_4x8.c src/fonts/font_6x8.c src/fonts/font_11x16.c \
               src/fonts/font_5x8.c src/fonts/font_8x12.c src/fonts/font_12x24.c
POCKET_OBJS := $(patsubst src/%.c,$(POCKET_OBJDIR)/%.o,$(POCKET_SRCS))

# The game data archive: the part of Angband's lib/ the game reads.
PAK_DIRS := gamedata customize help screens
PAK      := $(BUILD)/game.pak

all: $(EXE) $(PAK)

# Tilesets, converted for the frontend (tools/mktiles.py).
TILES := $(BUILD)/tiles/list.txt

$(TILES): tools/mktiles.py $(shell find $(ANGBAND)/lib/tiles -type f)
	python3 -I tools/mktiles.py $(ANGBAND)/lib $(BUILD)/tiles

$(PAK): tools/mkpak.py $(TILES) $(shell find $(addprefix $(ANGBAND)/lib/,$(PAK_DIRS)) -type f)
	@mkdir -p $(BUILD)
	python3 -I tools/mkpak.py pack $@ $(ANGBAND)/lib $(PAK_DIRS) tiles=$(BUILD)/tiles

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

$(POCKET_OBJDIR)/%.o: src/%.c src/*.h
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

# Angband's own fonts (GPL v2 only, 400x360 builds), then ours (see LICENSE).
FONTS := 5x8 8x12 12x24
fonts:
	@for f in $(FONTS); do \
		python3 -I tools/fon2c.py $(ANGBAND)/lib/fonts/$${f}x.fon font_$$f > src/fonts/font_$$f.c; \
	done
	python3 -I tools/mkfont4x8.py > src/fonts/font_4x8.c
	python3 -I tools/mkfont6x8.py 1 > src/fonts/font_6x8.c
	python3 -I tools/mkfont6x8.py 2 > src/fonts/font_11x16.c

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

# --- openfpgaOS (github.com/openfpgaOS) ------------------------------------
#
#   make ofos                 build/ofos-sd/: an SD card tree for a core of
#                             our own on the prebuilt openfpgaOS runtime
#
# Apps for openfpgaOS are static ELFs linked against the musl the SDK
# bundles (rv32imafc/ilp32f), with the SDK's app.ld and of_init.c. The SDK
# is cloned into toolchain/openfpgaSDK (not in git; see README); we use the
# same xPack compiler as the other RISC-V builds instead of its container.
# The screen is 320x240 (POCKET_SCREEN_320).

OF_SDK_ROOT ?= toolchain/openfpgaSDK
OF_SDK    := $(OF_SDK_ROOT)/src/sdk
OF_RT     := $(OF_SDK_ROOT)/runtime/pocket
OF_ARCH   := -march=rv32imafc -mabi=ilp32f
# Link-time optimisation inlines Angband's small per-grid helpers (square(),
# flag_has()...) into the line-of-sight code that dominates each turn.
OF_LTO    ?= -flto
OF_CFLAGS := -O2 -g $(OF_LTO) $(WARN) -std=c99 -D_GNU_SOURCE $(OF_ARCH) \
             -ffunction-sections -fdata-sections \
             -fno-tree-loop-distribute-patterns \
             -nostdinc -I$(OF_SDK)/include -isystem $(OF_SDK)/musl/include \
             -DPOCKET_SCREEN_320 -DPOCKET_FOPENCOOKIE
# -DNDEBUG drops Angband's assert()s, as its own 3DS and DS builds do: two
# bounds checks in every square() lookup are a large part of a turn here.
OF_ANG_CFLAGS := $(OF_CFLAGS) -w -I$(ANGSRC) -DBUILD_ID=$(VERSION) \
                 -DPRIVATE_USER_PATH='"/user"' -DNDEBUG
OF_DIR    := $(BUILD)/ofos
OF_SRCS   := src/pocket-main.c src/pocket-term.c src/pocket-input.c \
             src/controls.c src/vfs.c src/hal-ofos.c \
             src/fonts/font_4x8.c src/fonts/font_6x8.c src/fonts/font_11x16.c
OF_OBJS   := $(addprefix $(OF_DIR)/angband/,$(ANG_LIST)) \
             $(patsubst src/%.c,$(OF_DIR)/pocket/%.o,$(OF_SRCS)) \
             $(OF_DIR)/sdk/of_init.o
OF_CRT    := $(addprefix $(OF_SDK)/musl/lib/,crt1.o crti.o crtn.o)
OF_ELF    := $(OF_DIR)/pocketangband.elf

$(OF_DIR)/angband/z-file.o: OF_EXTRA := -include src/vfs-redirect.h -Isrc
$(OF_DIR)/angband/z-file.o: src/vfs-redirect.h src/vfs.h

$(OF_DIR)/angband/%.o: $(ANGSRC)/%.c
	@mkdir -p $(dir $@)
	@echo "  OF  $<"
	@$(RV_CC) $(OF_ANG_CFLAGS) $(OF_EXTRA) -c -o $@ $<

$(OF_DIR)/pocket/%.o: src/%.c src/*.h
	@mkdir -p $(dir $@)
	$(RV_CC) $(OF_CFLAGS) -I$(ANGSRC) -Isrc -c -o $@ $<

$(OF_DIR)/sdk/of_init.o: $(OF_SDK)/of_init.c
	@mkdir -p $(dir $@)
	$(RV_CC) $(OF_CFLAGS) -c -o $@ $<

$(OF_ELF): $(OF_OBJS) $(OF_SDK)/app.ld
	$(RV_CC) $(OF_ARCH) -O2 $(OF_LTO) -nostdlib -static -T $(OF_SDK)/app.ld \
		-L$(OF_SDK)/musl/lib -Wl,--gc-sections -Wl,--no-warn-rwx-segments \
		-Wl,-Map,$@.map -o $@ $(OF_CRT) $(OF_OBJS) \
		-Wl,--start-group -lc -lm \
		$(shell $(RV_CC) $(OF_ARCH) -print-libgcc-file-name) -Wl,--end-group
	@$(RISCV_PREFIX)size $@

# The SD card tree: our own core (Cores/) wrapping openfpgaOS's prebuilt
# bitstream, loader and kernel from the SDK's runtime/. The core's JSON
# comes from the SDK's templates; only the instance (which files go into
# which slots) is ours, in pkg/openfpgaos/.
OF_CORE_ID  ?= PocketAngband.Angband
OF_PLATFORM ?= angband
OF_VARIANT  ?= os25
OF_VERSION  ?= 0.1.0
OF_SD       := $(BUILD)/ofos-sd
OF_COREDIR  := $(OF_SD)/Cores/$(OF_CORE_ID)
OF_COMMON   := $(OF_SD)/Assets/$(OF_PLATFORM)/common
OF_TMPL     := $(OF_SDK)/platforms/pocket/templates
OF_SUBST    := -e 's/{{APP}}/pocketangband/g' -e 's/{{NAME}}/Angband/g' \
               -e 's/{{SHORT}}/angband/g' -e 's/{{AUTHOR}}/PocketAngband/g' \
               -e 's/{{PLATFORM}}/$(OF_PLATFORM)/g' \
               -e 's/{{BITSTREAM}}/$(OF_VARIANT)/g' \
               -e 's/{{VERSION}}/$(OF_VERSION)/g' \
               -e "s/{{DATE}}/$$(date +%Y-%m-%d)/g" -e "s/{{YEAR}}/$$(date +%Y)/g"

# Licence notices shipped with the build (see LICENSE): Angband's, ours, the
# SDK's and musl's.
OF_LICDIR := $(OF_COMMON)/licenses

ofos: $(OF_ELF) $(PAK) pkg/openfpgaos/instance.json
	@mkdir -p $(OF_COREDIR) $(OF_COMMON) $(OF_SD)/Platforms \
		$(OF_SD)/Assets/$(OF_PLATFORM)/$(OF_CORE_ID) $(OF_LICDIR)
	@for j in core data video audio input interact variants; do \
		sed $(OF_SUBST) $(OF_TMPL)/$$j.json > $(OF_COREDIR)/$$j.json; done
	@sed $(OF_SUBST) $(OF_TMPL)/platform.json \
		> $(OF_SD)/Platforms/$(OF_PLATFORM).json
	cp $(OF_RT)/$(OF_VARIANT).rbf_r $(OF_RT)/loader.bin $(OF_COREDIR)/
	cp $(OF_RT)/os.bin $(OF_COMMON)/
	cp $(OF_ELF) $(OF_COMMON)/pocketangband.elf
	cp $(PAK) $(OF_COMMON)/pocketangband.pak
	cp LICENSE $(OF_LICDIR)/PocketAngband-LICENSE.txt
	cp LICENSE-GPL2 $(OF_LICDIR)/GPL-2.0.txt
	cp $(ANGBAND)/docs/copying.rst $(OF_LICDIR)/Angband-copying.txt
	cp $(OF_SDK_ROOT)/LICENSE $(OF_LICDIR)/openfpgaOS-SDK-LICENSE.txt
	cp $(OF_SDK_ROOT)/NOTICE $(OF_LICDIR)/openfpgaOS-SDK-NOTICE.txt
	cp $(OF_SDK)/musl/COPYRIGHT $(OF_LICDIR)/musl-COPYRIGHT.txt
	python3 -I tools/runtime-provenance.py $(OF_SDK_ROOT) $(OF_COREDIR) \
		$(OF_COMMON) > $(OF_LICDIR)/RUNTIME.txt
	cp pkg/openfpgaos/instance.json \
		$(OF_SD)/Assets/$(OF_PLATFORM)/$(OF_CORE_ID)/Angband.json
	@python3 -I -c 'import json,sys; [json.load(open(f)) for f in sys.argv[1:]]' \
		$$(find $(OF_SD) -name '*.json')
	@find $(OF_SD) -type f | sort

clean:
	rm -rf $(BUILD) pocketangband pocketangband-400

.PHONY: all run test fonts clean qemu qemu-run pocket ofos
