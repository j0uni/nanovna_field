# Local test and original STM32F072xB firmware targets.
HOSTCC ?= cc
HOSTFLAGS ?= -O2 -g
TESTFLAGS = -std=gnu11 -Wall -Wextra -Werror -Ifirmware -Itests $(HOSTFLAGS)
OUT ?= build/host
ARM_BIN ?= $(HOME)/.platformio/packages/toolchain-gccarmnoneeabi/bin

.PHONY: test firmware sanitize previews flasher flasher-serve flasher-standalone
test: $(OUT)/calibration $(OUT)/dsp $(OUT)/measure $(OUT)/wire $(OUT)/screen
	$(OUT)/calibration
	$(OUT)/dsp
	$(OUT)/measure
	$(OUT)/wire
	$(OUT)/screen
	node tests/test_flasher.cjs

$(OUT):
	mkdir -p $@

# Compile the original board calibration routines without linking the RTOS.
# Extract by symbol boundaries so there is no second copy of the equations.
$(OUT)/calibration: tests/test_calibration.c tests/calibration.awk firmware/main.c firmware/nanovna.h firmware/field_reflection.h firmware/field_screen.h firmware/field_measure.c Makefile | $(OUT)
	sed -n '/^#define VNA_PI /,/^#define ETERM_EX /p; /^#define REDRAW_CAL_STATUS /p; /^#define DOMAIN_MODE /p; /^#define FREQ_MODE_CENTER_SPAN /p' firmware/nanovna.h > $(OUT)/cal_defs.inc
	awk -f tests/calibration.awk firmware/main.c > $(OUT)/cal_code.inc
	$(HOSTCC) $(TESTFLAGS) -fno-strict-aliasing -I$(OUT) $< firmware/field_measure.c -lm -o $@

$(OUT)/dsp: tests/test_dsp.c firmware/dsp.c | $(OUT)
	$(HOSTCC) $(TESTFLAGS) -DFIELD_HOST $^ -lm -o $@

$(OUT)/measure: tests/test_measure.c firmware/field_measure.c firmware/field_measure.h | $(OUT)
	$(HOSTCC) $(TESTFLAGS) $(filter %.c,$^) -lm -o $@

$(OUT)/wire: tests/test_wire.c firmware/field_wire.c firmware/field_wire.h | $(OUT)
	$(HOSTCC) $(TESTFLAGS) $(filter %.c,$^) -lm -o $@

$(OUT)/screen: tests/test_screen.c tests/field_mock.h firmware/field_screen.c firmware/field_screen.h firmware/field_gfx.c firmware/field_gfx.h firmware/field_reflection.h firmware/field_measure.c firmware/field_measure.h firmware/field_wire.c firmware/field_wire.h firmware/field_font.inc firmware/field_icons.inc | $(OUT)
	$(HOSTCC) $(TESTFLAGS) -DFIELD_HOST $(filter %.c,$^) -lm -o $@

# Render every screen of the C display code to previews/firmware/*.png.
previews: $(OUT)/screen
	mkdir -p $(OUT)/snap previews/firmware
	FIELD_SNAPSHOTS=$(OUT)/snap $(OUT)/screen
	cd $(OUT)/snap && for f in *.rgb; do magick -size 320x240 -depth 8 rgb:$$f $(CURDIR)/previews/firmware/$${f%.rgb}.png; done

sanitize:
	$(MAKE) test OUT=build/sanitize HOSTFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"

firmware:
	PATH="$(ARM_BIN):$$PATH" $(MAKE) -C firmware BUILDDIR=build-cuf

# Bundle the built image with the browser installer in flasher/.
flasher:
	node tools/flasher_meta.cjs firmware/build-cuf/ch.bin > flasher/firmware.js

# WebUSB needs https or localhost.
flasher-serve:
	python3 -m http.server 8137 --bind 127.0.0.1 --directory flasher

# One self-contained file to upload to a web host (https is required).
flasher-standalone: flasher
	mkdir -p dist/nanovna
	node tools/flasher_standalone.cjs > dist/nanovna/index.html
