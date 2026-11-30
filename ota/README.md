# Maxa custom bootloader — experimental / DO NOT deploy

This branch intentionally preserves the existing Relay.ino, write_to_w25, factory_erase and build options byte for byte. The GitHub copies of both large sketches end mid-statement at about 8 KiB; the complete working sources and exact STM32duino core version must be restored before integration. There is no active HTTP route in the existing application yet. No production device should run these bench binaries.

## Layout
STM32F103CBT6, 128 KiB flash, 20 KiB RAM; BOOT0 low. Stage0 0x08000000–0x08000FFF (4 KiB); stage1 0x08001000–0x08003FFF (12 KiB); application 0x08004000–0x0801EFFF (108 KiB); EEPROM/config 0x0801F000–0x0801FFFF (4 KiB). Verify actual STM32duino EEPROM location and linker map before installing. Stage0 write protection must be configured and tested separately. Do not write option bytes blindly.

W25Q64 (JEDEC EF4017), SPI2 PB12 CS / PB13 SCK / PB14 MISO / PB15 MOSI. Original web and logs below 0x0F8000 unchanged. Metadata at 0x0F8000 and 0x0F9000; three rotating 256 KiB slots at 0x100000, 0x140000, 0x180000; factory at 0x1C0000; stage1 recovery at 0x200000 (64 KiB). Slot header first sector, payload +0x1000. Roles rotate by metadata, no unnecessary image copying. Stage0 restores stage1 from the provisioned copy; bootloader OTA itself is intentionally disabled. If W25 cannot be read, boot halts with relays off. SWD recovery remains mandatory.

## Build and first bench provisioning
1. Back up full STM32 internal flash, option bytes and W25 before touching hardware. Use a spare CBT6 unit, disconnect relay loads and keep ST-Link connected.
2. GNU Arm Embedded toolchain + make: cd ota/boot; make. Linker regions enforce the stage sizes. Check map/disassembly and resulting binaries; no build was run by this commit.
3. Build the **complete** Relay sketch specifically for CBT6 with vector table at 0x08004000 and FLASH LENGTH 108K, not at the default base. Verify the ELF vector table, section addresses, RAM limit and EEPROM emulation explicitly. Do not upload using a default mass-erase setting. The existing app remains unmodified here.
4. Use pack.py provision with full existing W25 dump, relocated app binary, stage1.bin, and output path; e.g. python ota/tools/pack.py provision w25-original.bin app.bin ota/boot/stage1.bin w25-bench.bin --version 1. This offline tool preserves web/log bytes and seeds confirmed main, backup, factory, stage1 recovery and metadata. Program and verify only changed W25 sectors using a suitable external programmer or a separately reviewed provisioning utility. Initial stage0/stage1/app can be programmed with SWD at their respective offsets after EEPROM preservation is planned.
5. Boot normally. Confirm safe relay pin levels during reset (external pull-ups are needed for hardware fail-safe behavior), verify all existing features.

## Application integration — blocked on full source
Do not copy the existing writer/erase sketches onto an installed custom bootloader using a normal upload. Existing factory_erase uses chip erase (0xC7) and will destroy recovery images. Keep that legacy utility only for fully intentional bench wipe. Review writer erase bounds before use; production web updates must only access web partitions and use a separate power-loss-safe format.

With complete Relay.ino available, include relay_ota.h and w25_arduino.h in the app build (define MAXA_INSECURE_BENCH only on isolated hardware). Reuse initialized w25SPI and W25_CS: construct W25Arduino, check supported(), store its FlashOps in a persistent object, then construct RelayOTA using that object. Do not create another SPI2 bus or run flash writes concurrently.

Add an authenticated administrator-only POST /api/firmware/update (application/octet-stream; 32-byte Image header + binary, exact Content-Length, bounded read time, CSRF check, no GET side effect). Use Python pack.py pack app.bin relay.mxa --version 2. Feed chunks through begin(header), append(), finish(); abort on errors/timeouts. Return success only if finish() commits PENDING; then close response and NVIC_SystemReset(). During erase/upload keep control tasks serviced or explicitly enter safe maintenance mode; do not leave relay commands blocked unexpectedly. Do not expose OTA over untrusted networks or enable it when safe mode is unavailable. Web asset UI may later use fetch() with the raw File body. No HTML changes are made yet.

For TRIAL startup: feed IWDG (write 0xAAAA to IWDG KR) during bounded healthy initialization and healthy loop. Once OLED, settings, W25, relay safe state, network stack and application loop are proven usable (link cable not required), use trialImage() to obtain length, compute crc32((const void*)APP_ADDR, image.length), then call confirm(crc). Do not confirm in setup before self-tests or feed a hung loop. Watchdog runs until a reset; feed continuously while active. Failed trial after three attempts restores the last confirmed image. Repeated resets of already confirmed app are not automatically diagnosed by this prototype. Recovery to factory if both ordinary copies fail is deliberately conservative; reprovision metadata before another OTA.

## Security / limitations
CRC32 detects accidental corruption only; header, payload and metadata can be forged. This is explicitly an insecure bench prototype, not a signed production OTA. Add cryptographic signature verification to immutable stage0 and stage1 (trusted public key), authenticated upload, downgrade policy and signed package format before release. Stage0 write protection, brownout behavior, watchdog inheritance, flash timing, STM32 core compatibility and actual code sizes require physical validation. Factory slot, recovery slot and active stage0 are not modified by OTA. No remote stage1 update is supported yet.

## Acceptance checklist before merge
- Rebuild the original and relocated applications from complete sources; compare existing behavior (relays, remote learn/clear, buttons, OLED, charger, network settings/auth, RTC, logs, all web pages/API).
- Verify map, no overlap with EEPROM, correct vector relocation and reset handoff.
- Provision spare board; stage0, stage1, normal app start; never switch a relay on unintentionally.
- Reject wrong board/target, oversized/truncated/bad CRC images and unauthorized requests.
- Power-cut during slot erase/write, header commit, both metadata commits, internal erase/program, and trial confirmation. Confirm previous image survives and settings/logs remain intact.
- Test watchdog rollback after three failed boots, successful promotion, second/third OTA and slot rotation, corrupted main, backup and stage1 recovery; test missing W25 and SWD recovery.
- Verify web writer and reset tools cannot erase recovery partitions; verify signing and authorization before any deployment.
- Merge only after user approval following bench testing.
