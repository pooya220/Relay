# Relay controller

Version 2.0.0

STM32F1 firmware for the two-relay controller with Ethernet, OLED, EEPROM, RTC, and W25 external flash.

## Firmware

- `Relay.ino` is the main controller firmware, synchronized from the validated local Main sketch.
- `write_to_w25/write_to_w25.ino` writes the current embedded web pages to W25 flash.
- `factory_erase/factory_erase.ino` is a utility that erases W25 flash. Use it only when clearing that chip is intended.
- `build_opt.h` contains the sketch compiler options.

## Software validation

Both sketches were clean-built with Arduino CLI 1.5.1 for `STMicroelectronics:stm32:GenF1:pnum=BLUEPILL_F103C8`, using STM32 core 3.0.0.

- Main uses 64,660 of 65,536 bytes of flash and 3,480 of 20,480 bytes of RAM.
- Writer uses 47,416 of 65,536 bytes of flash and 2,564 of 20,480 bytes of RAM.
- The three JavaScript blocks embedded in Writer passed `node --check`.

The Main firmware keeps the legacy W5500 reset and Ethernet initialization sequence. PHYCFGR and link-state output are diagnostic reads. Incomplete HTTP request headers time out after three seconds.

These checks verify compilation and embedded JavaScript syntax. They do not replace a physical board test.

## Build

Run from the repository root:

```powershell
arduino-cli compile --fqbn 'STMicroelectronics:stm32:GenF1:pnum=BLUEPILL_F103C8' .
arduino-cli compile --fqbn 'STMicroelectronics:stm32:GenF1:pnum=BLUEPILL_F103C8' .\write_to_w25
```

Upload the W25 writer only when updating stored web pages, then upload `Relay.ino` for normal operation.

## Security

Keep the controller on a trusted network and use the admin credential configured for the device.
