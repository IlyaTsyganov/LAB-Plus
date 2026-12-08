"""Audit the global AI freeze-action adapter against a retail 1.1 EXE as data.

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
    if len(result) != 12:
        raise ValueError('Expected twelve independently audited production code guards')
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
    root = int(re.search(r'aiFreezeGameRva = (0x[0-9a-f]+)', header)[1], 16)
    displacement = struct.unpack_from('<i', image.data, image.offset(image.base + 0x1293a6c) + 3)[0]
    assert root == 0x1293a73 + displacement, 'Clock must use the exact ai_forceFreeze idGameLocal global'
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
    fsm = fields(image, 'idAIFiniteStateMachine')
    assert fsm['curState'] == ('idAIState', '*', 0x128, 8)
    condition = fields(image, 'AlertCycle_CheckFreezeState')
    names = ('icyFrozenState_min', 'icyFrozenState_max', 'microwaveFrozenState_min', 'microwaveFrozenState_max',
             'sacrificeFrozenState_min', 'sacrificeFrozenState_max', 'bfgArcFrozenState_min', 'bfgArcFrozenState_max')
    for index, name in enumerate(names):
        assert condition[name] == ('aiFreezeState_t', '', 0xf8 + index * 4, 4)
    for vtable, type_name in ((0x271ade8, '.?AVidAIFSMManager@@'), (0x2717c08, '.?AVidAlertCycleFSM@@'),
                              (0x2c243c8, '.?AVidAlertCycle_ExecuteFreezeAction@@')):
        location = image.offset(image.base + vtable - 8)
        locator = struct.unpack_from('<Q', image.data, location)[0]
        col = image.offset(locator)
        signature, _, _, type_rva, _, self_rva = struct.unpack_from('<IIIIII', image.data, col)
        assert signature == 1 and locator == image.base + self_rva
        assert image.text(image.base + type_rva + 16) == type_name
    method = struct.unpack_from('<Q', image.data, image.offset(image.base + 0x271ade8 + 0x20))[0]
    assert method == image.base + 0x1b02b20
    if self_test:
        original = image.data
        for rva, _, _ in table:
            altered = bytearray(original)
            altered[image.offset(image.base + rva)] ^= 1
            image.data = altered
            assert not matches(image, table), 'Corrupted code was accepted'
        image.data = original
    print(f'PASS: retail 1.1 identity, {len(table)} code guards, reflected freeze states and FSM RTTI; '
          f'SHA256 {identity}; mutation rejection={self_test}; no game code executed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('--self-test', action='store_true')
    arguments = parser.parse_args()
    verify(arguments.exe, arguments.self_test)
