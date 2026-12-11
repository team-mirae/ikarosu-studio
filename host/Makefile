# Host tools: ikpack (image packer) and ikflash (macOS flasher). Built with the system C compiler.
CC      ?= cc
CFLAGS  ?= -O2 -g -Wall -Wextra -Werror -std=c11 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE
B       := build
COMMON  := image.c elf.c container.c firmup.c util.c ../common/crc32.c

all: $(B)/ikpack $(B)/ikflash $(if $(filter Darwin,$(shell uname -s)),$(B)/ikvial)

ifeq ($(shell uname -s),Darwin)
USB_BACKEND := usb_macos.c
USB_LIBS    := -framework IOKit -framework CoreFoundation
else
USB_BACKEND := usb_linux.c
USB_LIBS    :=
endif

$(B):
	mkdir -p $@

$(B)/ikpack: ikpack.c $(COMMON) | $(B)
	$(CC) $(CFLAGS) -o $@ $^

$(B)/ikflash: ikflash.c $(USB_BACKEND) $(COMMON) | $(B)
	$(CC) $(CFLAGS) -o $@ $^ $(USB_LIBS)

$(B)/ikvial: ikvial.c | $(B)
	$(CC) $(CFLAGS) -o $@ $^ -framework IOKit -framework CoreFoundation

clean:
	rm -rf $(B)

.PHONY: all clean
