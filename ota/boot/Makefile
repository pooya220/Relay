CC=arm-none-eabi-gcc
OBJCOPY=arm-none-eabi-objcopy
CFLAGS=-mcpu=cortex-m3 -mthumb -Os -ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables -Wall -Wextra -DMAXA_INSECURE_BENCH
LDFLAGS=-nostartfiles --specs=nosys.specs -Wl,--gc-sections -Tlink.ld
all: stage0.bin stage1.bin
stage0.elf: boot.c ../common.h link.ld
	$(CC) $(CFLAGS) -DSTAGE0 $(LDFLAGS) -Wl,--defsym=BOOT_ORIGIN=0x08000000,--defsym=BOOT_LENGTH=0x1000 -o $@ boot.c
stage1.elf: boot.c ../common.h link.ld
	$(CC) $(CFLAGS) $(LDFLAGS) -Wl,--defsym=BOOT_ORIGIN=0x08001000,--defsym=BOOT_LENGTH=0x3000 -o $@ boot.c
%.bin: %.elf
	$(OBJCOPY) -O binary $< $@
clean:
	rm -f *.elf *.bin
