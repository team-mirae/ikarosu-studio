# Diagnostic image (milestone 1). `make` builds build/ikarosu-diag.elf and the packed build/ikarosu-diag.img.
# Toolchain: arm-none-eabi-gcc. No C library, no ST or ARM CMSIS code (DECISIONS.md).
CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size
B       := build
TUSB    := ../third_party/tinyusb/src
IKPACK  := ../host/build/ikpack

VERSION := $(shell git describe --always --dirty --match none 2>/dev/null || echo unknown)
ESC_CHECK ?= 1
B_EXTRA   ?=

ARCH    := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft
CFLAGS  := $(ARCH) -std=gnu11 -Os -g3 -ffreestanding -fno-builtin -fno-common -ffunction-sections -fdata-sections \
           -fno-tree-loop-distribute-patterns -Wall -Wextra -Werror -Wno-unused-parameter \
           -DSTM32L433xx -DIK_VERSION='"0.1.0+g$(VERSION)"' -DIK_ESC_CHECK=$(ESC_CHECK) $(B_EXTRA) \
           -isystem include/libc -Iusb -I$(TUSB)
LDFLAGS := $(ARCH) -nostdlib -nostartfiles -Wl,-T,link.ld -Wl,--gc-sections -Wl,-Map,$(B)/ikarosu-diag.map \
           -Wl,--no-warn-rwx-segments -Wl,-z,max-page-size=8

SRC := main.c \
       platform/startup.c platform/platform.c platform/failsafe_logic.c platform/libc.c \
       console/console.c console/fmt.c \
       i2c/i2c.c i2c/i2c_hal_stm32.c \
       usb/usb_descriptors.c \
       ../common/crc32.c \
       $(TUSB)/tusb.c $(TUSB)/common/tusb_fifo.c \
       $(TUSB)/device/usbd.c \
       $(TUSB)/class/cdc/cdc_device.c \
       $(TUSB)/portable/st/stm32_fsdev/dcd_stm32_fsdev.c $(TUSB)/portable/st/stm32_fsdev/fsdev_common.c

OBJ := $(patsubst %.c,$(B)/obj/%.o,$(subst ../,up/,$(SRC)))

all: $(B)/ikarosu-diag.img

$(B)/obj/up/%.o: ../%.c
	@mkdir -p $(dir $@)
	@echo "  CC  $<"
	@$(CC) $(CFLAGS) -MMD -c $< -o $@

$(B)/obj/%.o: %.c
	@mkdir -p $(dir $@)
	@echo "  CC  $<"
	@$(CC) $(CFLAGS) -MMD -c $< -o $@

$(B)/ikarosu-diag.elf: $(OBJ) link.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJ) -lgcc
	$(SIZE) $@

$(IKPACK):
	$(MAKE) -C ../host build/ikpack

$(B)/ikarosu-diag.img: $(B)/ikarosu-diag.elf $(IKPACK)
	$(IKPACK) pack $< -o $@

clean:
	rm -rf $(B)

-include $(OBJ:.o=.d)

.PHONY: all clean
