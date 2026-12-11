# Firmware images.
#   make            diagnostic image (milestone 1, 1209:494B): build/ikarosu-diag.img
#   make KBD=1      keyboard firmware (1209:494C):             build/kbd/ikarosu-kbd.img
#   make both
# Toolchain: arm-none-eabi-gcc. No C library, no ST or ARM CMSIS code (DECISIONS.md).
CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size
KBD     ?= 0
QEMU    ?= 0
ifeq ($(QEMU),1)
NAME    := ikarosu-kbd-qemu
B       ?= build/qemu
KBD     := 1
else ifeq ($(KBD),1)
NAME    := ikarosu-kbd
B       ?= build/kbd
else
NAME    := ikarosu-diag
B       ?= build
endif
TUSB    := ../third_party/tinyusb/src
IKPACK  := ../host/build/ikpack

VERSION := $(shell git describe --always --dirty --match none 2>/dev/null || echo unknown)
ESC_CHECK ?= 1
B_EXTRA   ?=

ARCH    := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft
CFLAGS  := $(ARCH) -std=gnu11 -Os -g3 -ffreestanding -fno-builtin -fno-common -ffunction-sections -fdata-sections \
           -fno-tree-loop-distribute-patterns -Wall -Wextra -Werror -Wno-unused-parameter \
           -DSTM32L433xx -DIK_VERSION='"0.1.0+g$(VERSION)"' -DIK_ESC_CHECK=$(ESC_CHECK) -DIK_KEYBOARD=$(KBD) -DIK_QEMU=$(QEMU) -DIK_CONSOLE_BUS=$(if $(filter 1,$(KBD)),0,1) -DIK_CONSOLE_MATRIX=$(KBD) -DIK_CONSOLE_EEREAD=1 -DIK_CONSOLE_EEWRITE=$(KBD) -DIK_CONSOLE_BT=$(KBD) $(B_EXTRA) \
           -isystem include/libc -Iusb -I$(TUSB) -I$(B)/gen
LDFLAGS := $(ARCH) -nostdlib -nostartfiles -Wl,-T,link.ld -Wl,--gc-sections -Wl,-Map,$(B)/$(NAME).map \
           -Wl,--no-warn-rwx-segments -Wl,-z,max-page-size=8

SRC := main.c \
       platform/startup.c platform/platform.c platform/failsafe_logic.c platform/libc.c \
       console/console.c console/fmt.c \
       i2c/i2c.c $(if $(filter 1,$(QEMU)),i2c/i2c_hal_qemu.c platform/qemu.c,i2c/i2c_hal_stm32.c) \
       $(if $(filter 1,$(KBD)),keyboard/kbd_usb.c keyboard/matrix_stm32.c keyboard/keys.c keyboard/keymap.c \
         keyboard/debounce.c keyboard/leds_pattern.c keyboard/leds_stm32.c keyboard/presence.c keyboard/storage.c keyboard/pointer.c keyboard/stick.c keyboard/ps2_stm32.c bt/bt.c bt/bt_stm32.c bt/power_stm32.c i2c/eeprom.c vial/vial.c tide/tide.c tide/crypto.c $(TUSB)/class/hid/hid_device.c,usb/usb_descriptors.c) \
       ../common/crc32.c \
       $(TUSB)/tusb.c $(TUSB)/common/tusb_fifo.c \
       $(TUSB)/device/usbd.c \
       $(TUSB)/class/cdc/cdc_device.c \
       $(TUSB)/portable/st/stm32_fsdev/dcd_stm32_fsdev.c $(TUSB)/portable/st/stm32_fsdev/fsdev_common.c

OBJ := $(patsubst %.c,$(B)/obj/%.o,$(subst ../,up/,$(SRC)))

all: $(B)/$(NAME).img

both:
	$(MAKE) KBD=0
	$(MAKE) KBD=1

$(B)/obj/up/%.o: ../%.c
	@mkdir -p $(dir $@)
	@echo "  CC  $<"
	@$(CC) $(CFLAGS) -MMD -c $< -o $@

$(B)/gen/vial_def.h: ../docs/spec/vial.json ../scripts/gen_vial_def.py
	@mkdir -p $(dir $@)
	python3 ../scripts/gen_vial_def.py $< $@

$(B)/obj/vial/vial.o: $(B)/gen/vial_def.h

$(B)/obj/%.o: %.c
	@mkdir -p $(dir $@)
	@echo "  CC  $<"
	@$(CC) $(CFLAGS) -MMD -c $< -o $@

$(B)/$(NAME).elf: $(OBJ) link.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJ) -lgcc
	$(SIZE) $@

$(IKPACK):
	$(MAKE) -C ../host build/ikpack

# Budgets: flash = what PFU's updater may install (image.md: 158,718 bytes with the trailer); RAM = 64 KiB less the
# 16 reserved bytes, of which at least STACK_RESERVE must stay free for the stack (the linker asserts 4 KiB).
FLASH_BUDGET  := 158718
RAM_BUDGET    := 65520
STACK_RESERVE := 8192

$(B)/$(NAME).img: $(B)/$(NAME).elf $(IKPACK)
	$(IKPACK) pack $< -o $@
	@flash=$$(stat -f %z $@ 2>/dev/null || stat -c %s $@); \
	 ram=$$($(SIZE) -A $< | awk '$$1==".data"||$$1==".bss"{s+=$$2} END{print s}'); \
	 echo "Budget: flash $$flash / $(FLASH_BUDGET) B ($$((flash*100/$(FLASH_BUDGET)))%), RAM $$ram / $$(( $(RAM_BUDGET) - $(STACK_RESERVE) )) B ($$((ram*100/($(RAM_BUDGET)-$(STACK_RESERVE))))%) + $(STACK_RESERVE) B stack reserve"; \
	 test $$flash -le $(FLASH_BUDGET) && test $$ram -le $$(( $(RAM_BUDGET) - $(STACK_RESERVE) )) || \
	 { echo "over budget"; rm -f $@; exit 1; }

clean:
	rm -rf $(B)

-include $(OBJ:.o=.d)

.PHONY: all both clean
