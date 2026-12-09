"""Read-only retail 1.1 audit of the encounter execution enum catalog.

Only technical symbol/record counts and pass/fail results are printed. Retail
bytes are never exported; --self-test mutates private copies and tests ASLR.
"""
import argparse
import copy
import hashlib
from pathlib import Path
import re
import struct

from audit_executables import Image

EXPECTED_SHA256 = '0fa3177e7f74a5fe7571e1f2954db649dc99a1c8c6f6050a2a39ef799d37ea7f'
HEADER = Path(__file__).resolve().parents[2] / 'Native/CollisionViewer/src/encounter_execution_enums.h'
RECORDS = (
    ('encounterSpawnSymbols', 'eEncounterSpawnType_t', 0x3A29228, 0x3A3B780, 0x80000, 7),
    ('encounterLogicSymbols', 'encounterLogicOperator_t', 0x3A2CAB8, 0x3A33940, 0x70000, 4),
    ('encounterEventFlagSymbols', 'eEncounterEventFlags_t', 0x3A29250, 0x3A3CC20, 0x70000, 4),
    ('encounterEmotionSymbols', 'socialEmotion_t', 0x3A25060, 0x3A4ABF0, 0x0, 4),
)


def catalog():
    header = HEADER.read_text(encoding='utf-8')
    result = []
    for array, name, record, table, flags, tag in RECORDS:
        block = header.split(array + '[]{', 1)[1].split('};', 1)[0]
        values = [(symbol, int(value)) for symbol, value in
                  re.findall(r'\{"([A-Z0-9_]+)",\s*(\d+)(?:ULL)?\}', block)]
        if not values or len({symbol for symbol, _ in values}) != len(values):
            raise ValueError('Missing or duplicate production enum symbols')
        expected_call = (f'appendEncounterExecutionEnum(memory, base, 0x{record:X}, 0x{table:X}, '
                         f'"{name}", 0x{flags:X}, {tag}, {array}, values);')
        if expected_call not in ' '.join(header.split()):
            raise ValueError('Audit and production record identities differ')
        result.append((name, record, table, flags, tag, values))
    if [len(row[-1]) for row in result] != [39, 3, 6, 16]:
        raise ValueError('Unexpected audited enum cardinalities')
    return result


def audit(image, definitions):
    for name, record, expected_table, expected_flags, expected_tag, symbols in definitions:
        offset = image.offset(image.base + record)
        if offset is None:
            raise ValueError('Unmapped enum record')
        name_pointer, flags, tag, count, table = struct.unpack_from('<QQIIQ', image.data, offset)
        if (image.text(name_pointer) != name or flags != expected_flags or tag != expected_tag
                or count != len(symbols) or table != image.base + expected_table):
            raise ValueError('Enum record identity changed: ' + name)
        for index, (expected_name, expected_value) in enumerate(symbols):
            row = image.offset(table + index * 16)
            if row is None:
                raise ValueError('Unmapped enum symbol')
            pointer, value = struct.unpack_from('<QQ', image.data, row)
            if image.text(pointer) != expected_name or value != expected_value:
                raise ValueError('Enum symbol or value changed: ' + name)


def relocated(image, delta):
    candidate = copy.copy(image)
    candidate.data = bytearray(image.data)
    pe = struct.unpack_from('<I', image.data, 60)[0]
    start, size = struct.unpack_from('<II', image.data, pe + 24 + 112 + 5 * 8)
    cursor = image.offset(image.base + start)
    if cursor is None:
        raise ValueError('Missing relocation directory')
    end = cursor + size
    while cursor < end:
        page, length = struct.unpack_from('<II', image.data, cursor)
        if length < 8 or cursor + length > end:
            raise ValueError('Invalid relocation block')
        for entry in range(cursor + 8, cursor + length, 2):
            value = struct.unpack_from('<H', image.data, entry)[0]
            if value >> 12 != 10:
                continue
            offset = image.offset(image.base + page + (value & 0xFFF))
            if offset is not None:
                original = struct.unpack_from('<Q', candidate.data, offset)[0]
                struct.pack_into('<Q', candidate.data, offset, original + delta)
        cursor += length
    candidate.base += delta
    return candidate


def self_test(image, definitions):
    _, record, table, _, _, _ = definitions[0]
    changes = [image.offset(image.base + record + field) for field in (8, 16, 20, 24)]
    changes.append(image.offset(image.base + table + 4 * 16 + 8))
    symbol_pointer = struct.unpack_from('<Q', image.data, image.offset(image.base + table))[0]
    changes.append(image.offset(symbol_pointer))
    for offset in changes:
        candidate = copy.copy(image)
        candidate.data = bytearray(image.data)
        candidate.data[offset] ^= 1
        try:
            audit(candidate, definitions)
        except ValueError:
            continue
        raise ValueError('A corrupted enum record was accepted')
    audit(relocated(image, 0x20000000), definitions)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executable', type=Path)
    parser.add_argument('--self-test', action='store_true')
    args = parser.parse_args()
    image = Image(args.executable)
    if hashlib.sha256(image.data).hexdigest() != EXPECTED_SHA256:
        raise ValueError('This audit requires the exact previously audited retail 1.1 image')
    definitions = catalog()
    audit(image, definitions)
    if args.self_test:
        self_test(image, definitions)
    print('PASS: retail 1.1 enum records: 4 types, 64 symbols; '
          + ('six private mutations rejected and ASLR checked.' if args.self_test else 'read-only audit.'))


if __name__ == '__main__':
    main()
