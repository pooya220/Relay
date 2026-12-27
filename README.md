# Relay controller

Version 2.0.0

STM32F1 firmware for the two-relay controller with Ethernet, OLED, EEPROM, RTC, and W25 external flash.

## Firmware

- `Relay.ino` is the main controller firmware, synchronized from the validated local Main sketch.
- `write_to_w25/write_to_w25.ino` writes the current embedded web pages to W25 flash.
- `factory_erase/factory_erase.ino` is a utility that erases W25 flash. Use it only when clearing that chip is intended.
- `build_opt.h` contains the sketch compiler options.

The logs page offers 20, 50, or 100 records per page, with previous/next navigation. It requests only the selected slice from the Main firmware. The full-log search remains available and reads records in chunks.

## Software validation

Main and Writer were built with Arduino CLI 1.5.1 for `STMicroelectronics:stm32:GenF1:pnum=BLUEPILL_F103C8`, using STM32 core 3.0.0. Writer was rebuilt after the pagination change.

- Main uses 64,660 of 65,536 bytes of flash and 3,480 of 20,480 bytes of RAM.
- Writer uses 54,608 of 65,536 bytes of flash and 2,564 of 20,480 bytes of RAM.
- The embedded logs-page JavaScript passed `node --check`.
- A mocked pagination test passed for 20, 50, and 100 record pages, next/previous navigation, the last partial page, and full-log search.

The Main firmware keeps the legacy W5500 reset and Ethernet initialization sequence. PHYCFGR and link-state output are diagnostic reads. Incomplete HTTP request headers time out after three seconds.

These checks verify compilation and software behavior. They do not replace a physical board test.

## Build

Run from the repository root:

```powershell
arduino-cli compile --fqbn 'STMicroelectronics:stm32:GenF1:pnum=BLUEPILL_F103C8' .
arduino-cli compile --fqbn 'STMicroelectronics:stm32:GenF1:pnum=BLUEPILL_F103C8' .\write_to_w25
```

Upload the W25 writer to update stored web pages, then upload `Relay.ino` for normal operation.

## Security

Keep the controller on a trusted network and use the admin credential configured for the device.
