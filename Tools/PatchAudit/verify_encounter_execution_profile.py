"""Read-only retail 1.1 dispatch/registration ABI and typed argument audit.

No hooks are installed and no game process is opened. Self-tests alter private
image copies only. No executable bytes or extracted assets are exported.
"""
import argparse
import hashlib
from pathlib import Path
import re
import struct

from audit_executables import Image
from verify_encounter_inspector_profile import fields, EXPECTED_SHA256

REQUIRED_FIELDS = {
    'idEncounterManager': {'encounterComponent': (0xd38, 128, 'idComponentEncounterManager', '')},
    'idEncounterEvent': {'owner': (0x38, 32, 'idManagedClassPtr < idEncounterManager >', '')},
    'idManagedClass': {'objectNumber': (0x10, 4, 'int', '')},
    'idComponentTimeLine': {
        'entityEvents': (0x10, 24, 'idList < idComponentTimeLine::idTimeLineEntity , TAG_IDLIST , false >', ''),
        'nextEventIndices': (0x30, 24, 'idList < int , TAG_IDLIST , false >', '')},
    'idComponentTimeLine::idTimeLineEntity': {
        'entity': (0, 32, 'idManagedClassPtr < idEntity >', ''),
        'events': (0x50, 24, 'idList < idComponentTimeLine::idTimeLineEvent , TAG_IDLIST , false >', '')},
    'idComponentTimeLine::idTimeLineEvent': {'eventCall': (8, 200, 'idEventCallInfo', ''),
        'eventEnabled': (0xd0, 1, 'bool', ''), 'clientDisabled': (0xd1, 1, 'bool', '')},
    'idEventCallInfo': {'eventDef': (0, 2, 'idHandle < short , invalidEvent_t , INVALID_EVENT_HANDLE >', ''),
        'args': (8, 192, 'idEventArg', '[8]')},
    'idEventArg': {'type': (0, 1, 'char', ''), 'value': (8, 16, 'idEventArg::anon_2', '')},
    'idEventDef': {'name': (0, 8, 'char', '*'), 'formatspec': (8, 8, 'char', '*'),
        'argTypes': (16, 8, 'char', '*'), 'numargs': (44, 4, 'int', ''), 'eventnum': (52, 4, 'int', '')},
}
REQUIRED_GUARDS = {0xf2e0c0: 942, 0xf2d7a0: 127, 0xff5910: 322, 0x450600: 104,
                   0x452670: 481, 0x452940: 261, 0x1d33b50: 3345, 0x44e6f0: 160,
                   0xf2a9a0: 69, 0x44e4f0: 393, 0xf2c1e0: 537, 0x100a290: 46, 0xff2470: 1555}


def guards():
    header = (Path(__file__).resolve().parents[2] / 'Native/CollisionViewer/src/encounter_execution_capture.h').read_text(encoding='utf-8')
    block = header.split('encounterExecutionCodeGuards[]{', 1)[1].split('};', 1)[0]
    table = [(int(rva, 16), int(size), int(value, 16)) for rva, size, value in
             re.findall(r'\{(0x[0-9a-f]+),\s*(\d+),\s*(0x[0-9a-f]+)ull\}', block)]
    if {rva: size for rva, size, _ in table} != REQUIRED_GUARDS:
        raise ValueError('Missing dispatch/registration/argument guard coverage')
    return table


def matches(image, table):
    for rva, size, expected in table:
        offset = image.offset(image.base + rva)
        if offset is None:
            return False
        value = 1469598103934665603
        for byte in image.data[offset:offset + size]:
            value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
        if value != expected:
            return False
    return True


def verify(path, self_test):
    image = Image(path)
    if (image.timestamp, image.size) != (0x5ec7deca, 0x1d551000) or hashlib.sha256(image.data).hexdigest() != EXPECTED_SHA256:
        raise ValueError('Expected the exact audited retail 1.1 executable')
    table = guards()
    if not matches(image, table):
        raise ValueError('Modified dispatch/registration/argument consumer')
    metadata = image.metadata()
    count = 0
    for name, required in REQUIRED_FIELDS.items():
        actual = fields(image, metadata, name)
        for key, expected in required.items():
            if actual.get(key) != expected:
                raise ValueError(f'Unsupported field: {name}.{key}')
            count += 1
    def u32(rva):
        return struct.unpack_from('<I', image.data, image.offset(image.base + rva))[0]
    def ptr(rva):
        return struct.unpack_from('<Q', image.data, image.offset(image.base + rva))[0] - image.base
    def call(rva):
        offset = image.offset(image.base + rva)
        if image.data[offset] != 0xe8:
            raise ValueError('Expected direct audited call')
        return rva + 5 + struct.unpack_from('<i', image.data, offset + 1)[0]
    if ptr(0x27774e8 + 8) != 0xf2c1e0 or ptr(0x27267e0 + 8) != 0xf2c400 or ptr(0x27268e0) != 0xf2dcd0:
        raise ValueError('Encounter order-preserving initializer differs from base timeline sorting initializer')
    if ptr(0x27774e8 + 0x48) != 0xf2d7a0 or ptr(0x2779338 + 0x30) != 0x1d33b50 or \
            call(0xf2d7fb) != 0x452670 or call(0x1d33f4c) != 0xffc7f0 or \
            call(0xffca4b) != 0xff5910 or call(0xffcba2) != 0xff5910:
        raise ValueError('Unsupported synchronous component/native event/one-to-many registration chain')
    # Copy-union jump table: i/d retain 64 bits, e sign-extends 32 bits,
    # f copies 32 bits and s retains a C string pointer. b is a consumer format,
    # not a raw copy tag: its accepted i/d/e values are required to be 0 or 1.
    expected_cases = {'i': 0x44e5a0, 'd': 0x44e5a0, 'e': 0x44e570, 'f': 0x44e5fb, 's': 0x44e5a0}
    for tag, target in expected_cases.items():
        offset = image.offset(image.base + 0x44e630 + ord(tag) - 0x31)
        if u32(0x44e60c + image.data[offset] * 4) != target:
            raise ValueError('Unsupported raw argument union copy semantics')
    pe = struct.unpack_from('<I', image.data, 60)[0]
    rva, size = struct.unpack_from('<II', image.data, pe + 24 + 112 + 5 * 8)
    at = image.offset(image.base + rva)
    end = at + size
    while at < end:
        page, width = struct.unpack_from('<II', image.data, at)
        if width < 8 or at + width > end:
            raise ValueError('Invalid ASLR relocation block')
        for position in range(at + 8, at + width, 2):
            entry = struct.unpack_from('<H', image.data, position)[0]
            kind = entry >> 12
            if kind:
                begin = page + (entry & 4095)
                length = 8 if kind == 10 else 4
                if any(begin < start + amount and start < begin + length for start, amount, _ in table):
                    raise ValueError('Runtime fingerprint overlaps an ASLR relocation')
        at += width
    if self_test:
        original = image.data
        for rva, _, _ in table:
            changed = bytearray(original)
            changed[image.offset(image.base + rva)] ^= 1
            image.data = changed
            if matches(image, table):
                raise ValueError('Changed consumer accepted')
        changed = bytearray(original)
        changed[image.offset(image.base + 0xf2c3f8)] ^= 1
        image.data = changed
        if matches(image, table):
            raise ValueError('Changed encounter initializer RET was accepted')
        image.data = original
    print(f'PASS: exact retail 1.1 SHA, {count} typed fields, {len(table)} consumer/entry fingerprints, '
          'synchronous dispatch and one-to-many registration calls, i/d/e/f/s copy semantics, '
          'no overlapping ASLR relocations' + (' and private changed-consumer rejection.' if self_test else '.'))
    print('No game process, live hook, engine call, game memory write or asset export.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('--self-test', action='store_true')
    args = parser.parse_args()
    verify(args.exe, args.self_test)
