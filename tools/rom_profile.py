"""Identify the supported retail Mega Man 2 payload (the iNES header alone is insufficient)."""
from pathlib import Path
import sys
import zlib

# PRG+CHR payload CRC32 (header excluded) -> (timing, variant).
PROFILES = {0x0FCFC04D: ('NTSC', 'usa')}


def main():
    data = Path(sys.argv[1]).read_bytes()
    if data[:4] != b'NES\x1a' or len(data) < 16:
        raise SystemExit('An iNES Mega Man 2 ROM is required')
    start = 16 + (512 if data[6] & 4 else 0)
    length = data[4] * 16384 + data[5] * 8192
    if len(data) != start + length:
        raise SystemExit('Unexpected ROM length')
    mapper = (data[6] >> 4) | (data[7] & 0xF0)
    if mapper != 1:
        raise SystemExit(f'Mega Man 2 (USA) is MMC1 (mapper 1); header says {mapper}')
    crc = zlib.crc32(data[start:])
    if crc not in PROFILES:
        raise SystemExit(f'Unknown Mega Man 2 payload CRC{crc:08X}; expected USA 0FCFC04D')
    print(';'.join(PROFILES[crc]))


if __name__ == '__main__':
    main()
