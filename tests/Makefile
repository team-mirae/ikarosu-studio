# Host tests for every spec test vector that can run without hardware. `make -C tests` runs them all.
CC      ?= cc
CFLAGS  ?= -O1 -g -Wall -Wextra -Werror -std=c11 -D_DEFAULT_SOURCE -fsanitize=address,undefined -fno-omit-frame-pointer
B       := build
H       := ../host
C       := ../common
FW      := ../firmware

HDRS  := $(wildcard *.h $(H)/*.h $(C)/*.h $(FW)/*/*.h)

TESTS := test_image test_firmup test_console test_failsafe test_keyboard test_console_kbd test_crypto test_vial test_eeprom test_pointer test_stick test_bt tide

all: $(addprefix run-,$(TESTS)) $(B)/stickemu

$(B):
	mkdir -p $@

$(B)/test_image: test_image.c $(H)/image.c $(H)/container.c $(H)/util.c $(C)/crc32.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)

$(B)/test_firmup: test_firmup.c $(H)/firmup.c $(H)/image.c $(H)/container.c $(C)/crc32.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)

$(B)/test_console: test_console.c sim.c $(FW)/console/console.c $(FW)/console/fmt.c $(FW)/i2c/i2c.c $(C)/crc32.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)

$(B)/test_failsafe: test_failsafe.c $(FW)/platform/failsafe_logic.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)

$(B)/test_keyboard: test_keyboard.c $(FW)/keyboard/debounce.c $(FW)/keyboard/keymap.c $(FW)/keyboard/keys.c $(FW)/keyboard/leds_pattern.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)

$(B)/test_console_kbd: test_console_kbd.c sim.c $(FW)/console/console.c $(FW)/console/fmt.c $(FW)/i2c/i2c.c $(C)/crc32.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -DIK_CONSOLE_BUS=0 -DIK_CONSOLE_EEREAD=1 -DIK_CONSOLE_MATRIX=1 -o $@ $(filter %.c,$^)

$(B)/test_eeprom: test_eeprom.c sim.c $(FW)/console/console.c $(FW)/console/fmt.c $(FW)/i2c/i2c.c $(FW)/i2c/eeprom.c $(FW)/keyboard/storage.c $(C)/crc32.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -DIK_CONSOLE_BUS=0 -DIK_CONSOLE_EEREAD=1 -DIK_CONSOLE_EEWRITE=1 -o $@ $(filter %.c,$^)

$(B)/test_bt: test_bt.c $(FW)/bt/bt.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -Wno-gnu-statement-expression -o $@ $(filter %.c,$^)

$(B)/test_crypto: test_crypto.c $(FW)/tide/crypto.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)

$(B)/tide_cli: tide_cli.c $(FW)/tide/tide.c $(FW)/tide/crypto.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)

$(B)/test_pointer: test_pointer.c $(FW)/keyboard/pointer.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) -lm

$(B)/test_stick: test_stick.c $(FW)/keyboard/stick.c $(FW)/keyboard/pointer.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)

$(B)/stickemu: stickemu.c $(FW)/keyboard/pointer.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) -lm

run-tide: $(B)/tide_cli tide_harness.py
	python3 -I tide_harness.py $(B)/tide_cli

$(B)/vial_def.h: ../docs/spec/vial.json ../scripts/gen_vial_def.py | $(B)
	python3 ../scripts/gen_vial_def.py $< $@ >/dev/null

$(B)/test_vial: test_vial.c $(FW)/vial/vial.c $(FW)/keyboard/presence.c $(FW)/keyboard/storage.c $(FW)/keyboard/keys.c $(FW)/keyboard/keymap.c $(C)/crc32.c $(HDRS) $(B)/vial_def.h | $(B)
	$(CC) $(CFLAGS) -I$(B) -o $@ $(filter %.c,$^)

run-%: $(B)/%
	./$<

clean:
	rm -rf $(B)

.PHONY: all clean
