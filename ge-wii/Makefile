# Compiles the GoldenEye source code for the Wii. Run it through ../build.sh or ..\build.ps1
#   all     compile all files
#   missing which parts are still missing
#   checkrom check the ROM addresses against the ROM: checkrom ROM=../baserom.u.z64
#   protos  generate include/wii_protos.h
PREFIX := /opt/devkitpro/devkitPPC/bin/powerpc-eabi-
CC     := $(PREFIX)gcc
GE     := ../ge007-decomp
BUILD  := build

# Left out: N64 hardware drivers, the N64 operating system and Nintendo's own libc.
# Wii versions take their place. vitbl/vimode are tables the game reads itself.
ALL     := $(shell cd $(GE) && find src -name '*.c' | sort)
SKIP    := $(filter src/libultra/io/% src/libultra/os/% src/libultra/libc/% src/libultrare/os/% \
             src/libultrare/libc/%,$(ALL)) \
           $(filter-out %/vitbl.c %/vimode%.c,$(filter src/libultrare/io/%,$(ALL))) src/sprintf.c \
           $(addprefix src/,rmon.c crash.c usb.c tlb_manage.c motor.c)
SOURCES := $(filter-out $(SKIP),$(ALL))
OBJECTS := $(SOURCES:%.c=$(BUILD)/%.o)
WII     := os.o pi.o input.o remote.o nunchuk_link.o switch_pad.o usb_n64.o rcp.o main.o crash_report.o icon.o fast3d_gx.o rdp_texture.o rdp_combiner.o test_script.o audio_mix.o audio_out.o storage.o fast_math.o profile.o wii_video.o
WII     := $(addprefix $(BUILD)/wii/,$(WII))
GLUE    := $(BUILD)/wii/game_glue.o

# The game has its own versions of these functions. Under another name they do not clash
# with the Wii's libraries.
OWN_LIBC := isalpha isdigit isspace strcat strcmp strcpy strncmp strncpy strtol toupper \
            acos acosf asin asinf atan2f guLookAt guOrtho guPerspective
DEFINES  := -DTARGET_WII -DTARGET_N64 -D_LANGUAGE_C -DVERSION_US -DLANG_US -DREFRESH_NTSC \
            -DLEFTOVERDEBUG -DLEFTOVERSPECTRUM -DBUGFIX_R0 \
            $(foreach f,$(OWN_LIBC),-D$(f)=ge_$(f))
# On the N64 an enum is always signed; GCC only does that if it holds a negative
# value. So every enum gets an extra one.
# The library takes square roots in software; the processor can make a good first guess.
DEFINES  += -Dsqrtf=fast_sqrtf
DEFINES  += -D'WII_SIGNED(name)=name=-1'
INCLUDES := -Iinclude -I$(GE) -I$(GE)/include -I$(GE)/include/PR -I$(GE)/src -I$(GE)/src/game \
            -I$(GE)/src/inflate -I$(GE)/src/libultra -I$(GE)/src/libultrare -Isource
# The game code was written for a compiler from the nineties: char is unsigned,
# overflow is allowed, and pointers of different types are mixed.
DIALECT  := -std=gnu11 -fms-extensions -fplan9-extensions -funsigned-char -fwrapv \
            -fno-strict-aliasing -fno-builtin -nostdinc
WARNINGS := -Wno-incompatible-pointer-types -Wno-int-conversion -Wno-error=return-mismatch \
            -Werror=implicit-function-declaration -Werror=implicit-int
# -G0: many names are a ROM address and so are not close to the ordinary data.
# -fno-delete-null-pointer-checks: address 0 is valid too, such as the start of the animations.
# -fno-toplevel-reorder: variables in the order of the source code, as on the N64.
# -fno-data-sections: otherwise the linker drops unused variables and their neighbours move up.
# Parts of the game deliberately write on into the variable that comes next.
CFLAGS   := -g -O2 -mcpu=750 -mrvl -meabi -mhard-float -G0 -fno-toplevel-reorder -fno-data-sections -fno-function-sections -fno-zero-initialized-in-bss -fno-common -fno-delete-null-pointer-checks $(DIALECT) $(WARNINGS) $(DEFINES) $(INCLUDES)
ROM      ?= ../baserom.u.z64
# Files with game data that the code points into. We only build them to find the
# addresses; they do not end up in the program.
TABLES   := $(addprefix $(BUILD)/assets/,font_dl.o font_chardataj.o font_chardatae.o \
              animationtable_entries.o animationtable_data.o oddtextures.o rarewarelogo.o \
              font/fontBankGothic.o font/fontZurichBold.o)
ROMSYMS  := $(BUILD)/rom/rom_symbols.o
PRELUDE  ?= -include wii_prelude.h

OGC      := /opt/devkitpro/libogc
MACHDEP  := -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float
WIIFLAGS := -g -O2 -Wall -Wextra $(MACHDEP) -Isource -I../common -I$(OGC)/include -MMD $(if $(TRACE),-DTRACE)
# A real Wii crashes on a float at an address that is not a multiple of 4; Dolphin does not.
# "tools/mk.sh misaligned" builds build/misaligned/ge-wii.elf, which crashes at every misaligned access.
ifdef MISALIGNED
CFLAGS   += -fsanitize=alignment -fsanitize-trap=alignment
WIIFLAGS += -DMISALIGNED -fsanitize=alignment -fsanitize-trap=alignment
endif
# "tools/mk.sh types" uses LTO to compare whether every file has the same description of a function.
ifdef TYPES
CFLAGS   += -flto
WIIFLAGS += -flto
endif
# "make coop" builds ge-wii-coop.dol, the co-op game. See coop/coop.h.
ifdef COOP
CFLAGS   += -DCOOP -Icoop
WIIFLAGS += -DCOOP
GLUE     += $(BUILD)/wii/coop.o $(BUILD)/wii/coop_hand.o $(BUILD)/wii/coop_film.o
WRAP     := ,--wrap=wiiuse_cleanup
endif
LIBS     := -L$(OGC)/lib/wii -lfat -lwiiuse -lbte -logc -lm

.PHONY: all coop protos missing checkrom clean
all: ge-wii.dol
coop:
	@$(MAKE) COOP=1 BUILD=build/coop ge-wii-coop.dol

ge-wii.dol ge-wii-coop.dol: $(BUILD)/ge-wii.elf
	@/opt/devkitpro/tools/bin/elf2dol $< $@

$(BUILD)/ge-wii.elf: $(OBJECTS) $(ROMSYMS) $(WII) $(GLUE)
	@$(CC) -g $(MACHDEP) $(if $(TYPES),-flto=12 -Wlto-type-mismatch) -Wl,-Map,$(BUILD)/ge-wii.map,--wrap=SYS_Report,--wrap=wiiuse_read_data,--wrap=wiiuse_handshake_expansion_start$(WRAP) $^ $(LIBS) -o $@

$(BUILD)/wii/%.o: source/%.c
	@mkdir -p $(@D)
	$(CC) $(WIIFLAGS) -c $< -o $@

$(BUILD)/wii/%.o: ../common/%.c
	@mkdir -p $(@D)
	$(CC) $(WIIFLAGS) -c $< -o $@

$(BUILD)/wii/game_glue.o: source/game_glue.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Isource $(PRELUDE) -MMD -c $< -o $@

$(BUILD)/wii/coop.o $(BUILD)/wii/coop_hand.o $(BUILD)/wii/coop_film.o: $(BUILD)/wii/%.o: coop/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Isource $(PRELUDE) -MMD -c $< -o $@

$(TABLES): CFLAGS += -fno-zero-initialized-in-bss
$(ROMSYMS): $(TABLES) tools/genrom.py tools/segment.ld $(GE)/scripts/filelist.u.csv
	@python3 tools/genrom.py --ge $(GE) --build $(BUILD)
	@$(PREFIX)as -o $@ $(BUILD)/rom/rom_symbols.s

# Compares the addresses with the ROM byte for byte.
checkrom: $(TABLES)
	@python3 tools/genrom.py --ge $(GE) --build $(BUILD) --rom "$(ROM)"

$(BUILD)/%.o: $(GE)/%.c Makefile
	@mkdir -p $(@D)
	@$(CC) $(CFLAGS) $(PRELUDE) -MMD -c $< -o $@ 2> $@.log; status=$$?; \
	 if [ $$status -ne 0 ]; then echo "FAILED $<"; grep -E 'error:' $@.log | head -5; fi; exit $$status

clean:
	rm -rf $(BUILD) ge-wii.dol ge-wii-coop.dol

-include $(OBJECTS:.o=.d) $(TABLES:.o=.d) $(WII:.o=.d) $(GLUE:.o=.d)

protos:
	@mkdir -p $(BUILD)
	@CC=$(CC) GE=$(GE) FLAGS="$(subst ',,$(filter-out -Werror=% -g -O2,$(CFLAGS)))" bash tools/genprotos.sh

missing: $(OBJECTS) $(ROMSYMS)
	@bash tools/missing.sh $(BUILD)

# Checks the conversation with the N64 controller for the Switch, on the computer itself.
.PHONY: padtest
padtest:
	@gcc -Wall -Wextra -fsanitize=undefined -fno-sanitize-recover source/switch_pad.c tools/test_switch_pad.c -o /tmp/padtest && /tmp/padtest
