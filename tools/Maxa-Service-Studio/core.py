"""Maxa Relay Service Studio: conservative host-side helpers (bench use only)."""
from __future__ import annotations
import pathlib
import shutil
import struct
import zlib
from dataclasses import dataclass

FLASH_START = 0x08000000
APP_START = 0x08004000
FLASH_END = 0x08020000
APP_END = 0x0801F000
SRAM_START = 0x20000000
SRAM_END = 0x20005000
IMAGE_MAGIC = 0x31474D49
BOARD_ID = 0x4D584101


@dataclass(frozen=True)
class FirmwareInfo:
    size: int
    stack: int
    reset: int
    target: int
    crc32: int
    suitable: bool
    issue: str


def inspect_firmware(path: str, target: int = APP_START) -> FirmwareInfo:
    data = pathlib.Path(path).read_bytes()
    if len(data) < 8:
        raise ValueError('Firmware must contain a vector table (minimum 8 bytes).')
    sp, pc = struct.unpack_from('<II', data)
    ok_stack = SRAM_START < sp <= SRAM_END and sp % 8 == 0
    ok_reset = pc & 1 and target <= (pc & ~1) < target + len(data)
    ok_size = target >= FLASH_START and target + len(data) <= (APP_END if target >= APP_START else FLASH_END)
    issue = 'Vector table and capacity checks passed (NOT a hardware verification).' if ok_stack and ok_reset and ok_size else 'Invalid stack pointer, reset vector / linker address, or image size for selected target.'
    return FirmwareInfo(len(data), sp, pc, target, zlib.crc32(data) & 0xFFFFFFFF, bool(ok_stack and ok_reset and ok_size), issue)


def parse_mxa(path: str) -> dict:
    data = pathlib.Path(path).read_bytes()
    if len(data) < 32:
        raise ValueError('MXA file is smaller than the 32-byte header.')
    fields = struct.unpack_from('<8I', data)
    magic, version_fmt, board, target, size, version, checksum, hdr_crc = fields
    if magic != IMAGE_MAGIC or version_fmt != 1 or board != BOARD_ID:
        raise ValueError('Wrong MXA magic, format, or board ID.')
    if zlib.crc32(data[:28]) & 0xFFFFFFFF != hdr_crc:
        raise ValueError('MXA header CRC mismatch.')
    if len(data) != 32 + size or zlib.crc32(data[32:]) & 0xFFFFFFFF != checksum:
        raise ValueError('MXA payload length / CRC mismatch.')
    return {'version': version, 'target': target, 'size': size, 'crc32': checksum}


def programmer_cli() -> str:
    exe = shutil.which('STM32_Programmer_CLI.exe') or shutil.which('STM32_Programmer_CLI')
    if exe:
        return exe
    base = pathlib.Path('C:/Program Files/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe')
    return str(base) if base.is_file() else ''


def connect_args(mode: str, port: str = 'COM3', speed: int = 115200) -> list[str]:
    if mode == 'ST-LINK / SWD':
        return ['-c', 'port=SWD', 'mode=UR']
    if mode == 'UART (ROM bootloader)':
        if not port.upper().startswith('COM') or not port[3:].isdigit():
            raise ValueError('Choose a valid Windows COM port for UART bootloader.')
        if speed not in (9600, 19200, 38400, 57600, 115200):
            raise ValueError('Unsupported UART baud rate.')
        return ['-c', f'port={port.upper()}', f'br={speed}']
    raise ValueError('Unknown programming transport.')


def read_command(exe: str, mode: str, port: str, speed: int, output: str, address: int, size: int) -> list[str]:
    if not (FLASH_START <= address < FLASH_END and 1 <= size <= FLASH_END - address):
        raise ValueError('Read requested outside STM32 128KiB flash range.')
    if pathlib.Path(output).suffix.lower() != '.bin':
        raise ValueError('Backup path must end with .bin')
    return [exe, *connect_args(mode, port, speed), '--upload', hex(address), str(size), output]


def flash_command(exe: str, mode: str, port: str, speed: int, source: str, address: int) -> list[str]:
    info = inspect_firmware(source, address)
    if not info.suitable:
        raise ValueError(info.issue)
    if pathlib.Path(source).suffix.lower() != '.bin':
        raise ValueError('Only raw .bin firmware images can be flashed (not .mxa).')
    return [exe, *connect_args(mode, port, speed), '-w', source, hex(address), '-v']