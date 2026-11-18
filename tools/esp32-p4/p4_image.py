"""Inspect the actual ESP image, independently of its package labels."""
import hashlib
import struct


def flash_settings(variant):
    if variant not in ('legacy', 'rev3'):
        raise ValueError('Unknown P4 silicon variant.')
    return dict(flash_mode='dio', flash_size='16MB', flash_freq='40m' if variant == 'legacy' else '80m')


def validate_image(data, variant=None, application=False):
    if len(data) < 56 or data[0] != 0xe9 or not 1 <= data[1] <= 16:
        raise ValueError('Invalid ESP application/bootloader header.')
    if struct.unpack_from('<H', data, 12)[0] != 0x12:
        raise ValueError('Firmware image belongs to a different chip, not ESP32-P4.')
    if data[23] != 1 or hashlib.sha256(data[:-32]).digest() != data[-32:]:
        raise ValueError('ESP image appended SHA256 is missing or invalid.')
    cursor, checksum = 24, 0xef
    for unused in range(data[1]):
        if cursor + 8 > len(data) - 32:
            raise ValueError('Truncated ESP segment header.')
        length = struct.unpack_from('<I', data, cursor + 4)[0]
        cursor += 8
        if length > len(data) - 32 - cursor:
            raise ValueError('Truncated ESP segment payload.')
        for byte in data[cursor:cursor + length]:
            checksum ^= byte
        cursor += length
    checksum_offset = cursor | 15
    if checksum_offset + 1 != len(data) - 32 or data[checksum_offset] != checksum:
        raise ValueError('ESP segment checksum or image length invalid.')
    minimum, maximum = struct.unpack_from('<HH', data, 15)
    if minimum <= maximum <= 199:
        actual = 'legacy'
    elif 300 <= minimum <= maximum <= 399:
        actual = 'rev3'
    else:
        raise ValueError('Unsupported ESP32-P4 silicon revision bounds.')
    if variant is not None and variant != actual:
        raise ValueError('Package revision does not match the actual firmware image.')
    if application:
        if len(data) < 288 or struct.unpack_from('<I', data, 32)[0] != 0xabcd5432:
            raise ValueError('ESP application descriptor missing.')
        if data[80:112].split(b'\0', 1)[0] != b'pipnc_p4_probe':
            raise ValueError('Image project is not pipnc_p4_probe.')
    return dict(variant=actual, min_chip_revision=minimum, max_chip_revision=maximum)
