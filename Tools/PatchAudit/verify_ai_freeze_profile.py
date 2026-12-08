"""Audit the native script-freeze adapter against a retail 1.1 EXE as data.

No game execution, memory writes, game bytes or local paths are exported.
Uses the existing dependency-free PE reader. --self-test corrupts private copies
of every guarded region and requires rejection, without changing the source EXE.
"""
import argparse
import hashlib
from pathlib import Path
import re
import struct

from audit_executables import Image


EXPECTED_SHA256 = '0fa3177e7f74a5fe7571e1f2954db649dc99a1c8c6f6050a2a39ef799d37ea7f'


def guards():
    header = (Path(__file__).resolve().parents[2] /
              'Native/CollisionViewer/src/ai_freeze.h').read_text(encoding='utf-8')
    block = header.split('aiFreezeCodeGuards[]{', 1)[1].split('};', 1)[0]
    result = [(int(rva, 16), int(length), int(expected, 16)) for rva, length, expected in
              re.findall(r'\{(0x[0-9a-f]+),\s*(\d+),\s*(0x[0-9a-f]+)ull\}', block)]
    required = {
        0xbc2df0: 153, 0xbccd80: 157, 0xfc0880: 72, 0xfc3400: 72,
        0x9b44a0: 123, 0x9b5a70: 462, 0xa43aa0: 355,
        0xa49040: 10, 0xa44ad0: 370, 0x21a1990: 688,
        0xc2c9a8: 69, 0xbeeedb: 40,
        0x103a450: 99, 0x103a9c0: 95, 0xbcac00: 109, 0xbcbe20: 247,
    }
    actual = {rva: length for rva, length, _ in result}
    if len(actual) != len(result) or any(actual.get(rva, 0) < length for rva, length in required.items()):
        raise ValueError('Missing native script-freeze, animation, physics, FX, default-state or multiplier guard')
    return result


def matches(image, table):
    for rva, length, expected in table:
        offset = image.offset(image.base + rva)
        if offset is None:
            return False
        value = 1469598103934665603
        for byte in image.data[offset:offset + length]:
            value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
        if value != expected:
            return False
    return True


def fields(image, name):
    target = name.encode('ascii') + b'\0'
    start = 0
    while True:
        at = image.data.find(target, start)
        if at < 0:
            break
        start = at + 1
        rva = image.rva(at)
        if rva is None:
            continue
        pointer = struct.pack('<Q', image.base + rva)
        cursor = 0
        while True:
            row = image.data.find(pointer, cursor)
            if row < 0:
                break
            cursor = row + 1
            if row % 8 or row + 48 > len(image.data):
                continue
            _, parent, size, _, members, _ = struct.unpack_from('<QQQQQQ', image.data, row)
            if not (0 < size <= 0x200000) or image.text(parent) is None:
                continue
            result = {}
            for index in range(2000):
                location = image.offset(members + index * 72)
                if location is None:
                    break
                typ, ops, key, offset, length = struct.unpack_from('<QQQii', image.data, location)
                if not key:
                    if result:
                        return result
                    break
                field_name, field_type = image.text(key), image.text(typ)
                if not field_name or not field_type:
                    break
                if offset >= 0 and length > 0 and offset + length <= size:
                    result[field_name] = (field_type.strip(), (image.text(ops) or '').strip(), offset, length)
    raise ValueError(f'Missing reflected type {name}')


def verify(path, self_test):
    image = Image(path)
    if (image.timestamp, image.size) != (0x5ec7deca, 0x1d551000):
        raise ValueError('Expected retail 1.1 PE identity')
    identity = hashlib.sha256(image.data).hexdigest()
    if identity != EXPECTED_SHA256:
        raise ValueError('Expected exact audited retail 1.1 SHA-256')
    table = guards()
    header = (Path(__file__).resolve().parents[2] /
              'Native/CollisionViewer/src/ai_freeze.h').read_text(encoding='utf-8')
    atom = int(re.search(r'aiFreezeBlackboardAtomRva = (0x[0-9a-f]+)', header)[1], 16)
    atom_at = image.offset(image.base + 0x129ef34)
    atom_displacement = struct.unpack_from('<i', image.data, atom_at + 3)[0]
    assert atom == 0x129ef3b + atom_displacement
    text_at = image.offset(image.base + 0x129ef2d)
    text_displacement = struct.unpack_from('<i', image.data, text_at + 3)[0]
    assert image.text(image.base + 0x129ef34 + text_displacement) == 'frozen'

    if not matches(image, table):
        raise ValueError('Changed AI freeze/thaw instructions')
    ai = fields(image, 'idAI2')
    assert ai['aiVolatile'] == ('idAIVolatile', '*', 0x58a0, 8)
    assert ai['aiHealth'] == ('idAIHealth', '', 0x63a0, 280)
    animated = fields(image, 'idAnimatedEntity')
    assert animated['targetingDecl'] == ('idDeclTargeting', '*', 0xbd0, 8)
    targeting = fields(image, 'idDeclTargeting')
    assert targeting['targetType'] == ('aim_targetType_t', '', 0xc4, 4)
    health = fields(image, 'idHealthT < aiHealthComponent_t , AI_HEALTH_MAX , AI_HEALTH_HITPOINTS >')
    assert health['isDead'] == ('bool', '', 0xe8, 1)
    assert animated['animStack'] == ('idAnimStack', '', 0xc20, 3136)
    fsm = fields(image, 'idAIFiniteStateMachine')
    assert fsm['curState'] == ('idAIState', '*', 0x128, 8)
    player = fields(image, 'idPlayer')
    assert player['flameBelchNextUseTime'] == ('idTypesafeTime < long long , gameTimeUnique_t , 999960 >', '', 0x6628, 8)
    stack = fields(image, 'idAnimStack')
    assert stack['pauseTime'] == ('idTypesafeTime < long long , gameTimeUnique_t , 999960 >', '', 0x690, 8)
    condition = fields(image, 'AlertCycle_CheckFreezeState')
    names = ('icyFrozenState_min', 'icyFrozenState_max', 'microwaveFrozenState_min', 'microwaveFrozenState_max',
             'sacrificeFrozenState_min', 'sacrificeFrozenState_max', 'bfgArcFrozenState_min', 'bfgArcFrozenState_max')
    for index, name in enumerate(names):
        assert condition[name] == ('aiFreezeState_t', '', 0xf8 + index * 4, 4)
    for vtable, type_name in ((0x26e3348, '.?AVidAI2@@'),
                              (0x26fb210, '.?AVidHavokPhysics_AI@@'),
                              (0x271ade8, '.?AVidAIFSMManager@@'),
                              (0x2717c08, '.?AVidAlertCycleFSM@@'),
                              (0x2c243c8, '.?AVidAlertCycle_ExecuteFreezeAction@@')):
        location = image.offset(image.base + vtable - 8)
        locator = struct.unpack_from('<Q', image.data, location)[0]
        col = image.offset(locator)
        signature, _, _, type_rva, _, self_rva = struct.unpack_from('<IIIIII', image.data, col)
        assert signature == 1 and locator == image.base + self_rva
        assert image.text(image.base + type_rva + 16) == type_name
    for slot, function in ((0x108, 0xa43aa0), (0x110, 0xa49040), (0x5e8, 0xa44ad0)):
        method = struct.unpack_from('<Q', image.data, image.offset(image.base + 0x26fb210 + slot))[0]
        assert method == image.base + function

    def code(rva, length):
        location = image.offset(image.base + rva)
        if location is None:
            raise ValueError(f'Unmapped evidence RVA {rva:x}')
        return image.data[location:location + length]

    def call_target(rva):
        instruction = code(rva, 5)
        assert instruction[0] == 0xe8
        return rva + 5 + struct.unpack_from('<i', instruction, 1)[0]

    # Native callers supply the same FX enums as the new adapter. Its explicit
    # duration 0 does not arm the native positive-duration countdown; 1.0 is a
    # neutral multiplier in the separately guarded damage consumer.
    for value_rva, call_rva in ((0xbee771, 0xbee781), (0x19e4028, 0x19e4036)):
        assert code(value_rva, 6) == bytes.fromhex('41 b9 dd 00 00 00')
        assert call_target(call_rva) == 0xbc2df0
    for value_rva, call_rva in ((0xbcd4d2, 0xbcd4e5), (0xbfa8c6, 0xbfa8ce), (0xe92db0, 0xe92db8)):
        assert code(value_rva, 5) == bytes.fromhex('ba de 00 00 00')
        assert call_target(call_rva) == 0xbccd80
    for rva, name, value in ((0x3520760, 'FX_AI_FREEZE', 221), (0x3520770, 'FX_AI_UNFREEZE', 222)):
        text, number = struct.unpack('<QQ', code(rva, 16))
        assert image.text(text) == name and number == value
    assert call_target(0xbc2e33) == 0xfc0880
    assert call_target(0xbccdb1) == 0xfc3400
    assert code(0xbc2e22, 3) == bytes.fromhex('c6 03 01')  # Script-freeze state, not blackboard.
    assert code(0xbccda7, 3) == bytes.fromhex('c6 07 00')
    assert code(0xc2c9d9, 10) == bytes.fromhex('c7 87 88 27 01 00 00 00 80 3f')
    assert code(0xc2c9e3, 10) == bytes.fromhex('c7 87 8c 27 01 00 dd 00 00 00')
    if self_test:
        original = image.data
        for rva, _, _ in table:
            altered = bytearray(original)
            altered[image.offset(image.base + rva)] ^= 1
            image.data = altered
            assert not matches(image, table), 'Corrupted code was accepted'
        image.data = original
    print(f'PASS: retail 1.1 identity, {len(table)} code guards, native script pair/FX arguments, animation pause metadata and AI/physics RTTI; '
          f'SHA256 {identity}; mutation rejection={self_test}; no game code executed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('--self-test', action='store_true')
    arguments = parser.parse_args()
    verify(arguments.exe, arguments.self_test)
