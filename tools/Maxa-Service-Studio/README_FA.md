# MAXA Relay Service Studio — v2.1 Bench Rebuild

**Important:** A reimplementation from the project specification, **not an exact recovery of the unavailable old v2.0 ZIP**. No hardware testing has been done. In the experimental OTA branch, the old complete working sketches and the exact board/core configuration must still be restored and tested before programming a real board.

## Windows setup

1. Install Python 3.10+ and select **Add Python to PATH** (or ensure `py` works).
2. Install official [STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html).
3. Extract the ZIP, run `setup.bat` (installs `pyserial`), then run `Run_Maxa.bat`.
4. Optionally run `Build_EXE.bat` to build a standalone Windows EXE via PyInstaller. The source archive itself does **not** contain a prebuilt `.exe`.
5. Run `Test_Maxa.bat` for offline tests (no connected board required).

## Features

- ST-Link / SWD: probe, 128 KiB internal flash backup, display option bytes (read only), preflight firmware validation, guarded write + verify using the ST CLI.
- UART: inspect COM ports, serial terminal, and ROM bootloader through STM32CubeProgrammer (BOOT0=1 then reset required).
- Firmware Lab: vector-table validation, CRC32, `.mxa` header inspection. For offline OTA packaging, use repo's `ota/tools/pack.py`.
- Network checks: HTTP GET / and (if implemented) /status. **No relay writes or HTTP OTA** are issued by the tool.
- Event log and export; command execution in background thread.

## Safety

- The original Relay firmware is not modified. The `ota/` directory remains experimental, **not production-ready**.
- The experimental layout assumes STM32F103CBT6 (128KiB) + W25Q64 (8MiB); verify exact silicon, linker offsets, board pinout and physical flash size before use.
- `0x08004000` is reserved for a correctly relocated experimental application; a stock build linked at `0x08000000` cannot be placed there. Never blindly write to `0x08000000` when preserving a bootloader.
- Back up entire internal flash and W25 before provisioning. Unplug live relay loads and keep ST-Link connected during tests.
- The write UI requires a backup acknowledgement and explicit confirmation. Writing below `0x08004000` requires typing `OVERWRITE BOOTLOADER`.
- The program does **not** mass erase, change option bytes, write W25, provision image slots, or claim to support OTA to a firmware with no OTA endpoint.
- The offline MXA integrity check uses CRC32; CRC is **not** a security signature.

## Read-only ST-Link CLI samples

```powershell
STM32_Programmer_CLI.exe -c port=SWD mode=UR
STM32_Programmer_CLI.exe -c port=SWD mode=UR --upload 0x08000000 131072 backup.bin
```

Refer to the official ST documentation for your CLI version. `mode=UR` means under-reset and may require NRST wiring.