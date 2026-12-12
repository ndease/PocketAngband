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
               src/controls.c src/vfs.c src/hal-sdl.c \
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

clean:
	rm -rf $(BUILD) $(EXE)

.PHONY: all run test fonts clean
