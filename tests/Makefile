# Host tests for every spec test vector that can run without hardware. `make -C tests` runs them all.
CC      ?= cc
CFLAGS  ?= -O1 -g -Wall -Wextra -Werror -std=c11 -D_DEFAULT_SOURCE -fsanitize=address,undefined -fno-omit-frame-pointer
B       := build
H       := ../host
C       := ../common
FW      := ../firmware

HDRS  := $(wildcard *.h $(H)/*.h $(C)/*.h $(FW)/*/*.h)

TESTS := test_image test_firmup test_console test_failsafe

all: $(addprefix run-,$(TESTS))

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

run-%: $(B)/%
	./$<

clean:
	rm -rf $(B)

.PHONY: all clean
