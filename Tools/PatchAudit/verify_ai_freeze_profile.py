"""Audit the two-cvar global AI freeze adapter against a retail 1.1 EXE as data.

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
        0x1ea4a0: 73, 0xbc77a0: 427, 0xc72800: 818,
        0x1ea220: 73, 0xbcc310: 63, 0x4191d0: 48, 0x417e50: 233,
        0x339d90: 5, 0x339b10: 340,
    }
    actual = {rva: length for rva, length, _ in result}
    if len(actual) != len(result) or any(actual.get(rva, 0) < length for rva, length in required.items()):
        raise ValueError('Missing AI think/physics gate or native cvar Find/Set guard')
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


def verify(path, self_test):
    image = Image(path)
    if (image.timestamp, image.size) != (0x5ec7deca, 0x1d551000):
        raise ValueError('Expected retail 1.1 PE identity')
    identity = hashlib.sha256(image.data).hexdigest()
    if identity != EXPECTED_SHA256:
        raise ValueError('Expected exact audited retail 1.1 SHA-256')
    table = guards()
    if not matches(image, table):
        raise ValueError('Changed AI freeze/thaw instructions')
    for vtable, type_name in ((0x25ffdd0, '.?AVidCVarSystemLocal@@'),):
        location = image.offset(image.base + vtable - 8)
        locator = struct.unpack_from('<Q', image.data, location)[0]
        col = image.offset(locator)
        signature, _, _, type_rva, _, self_rva = struct.unpack_from('<IIIIII', image.data, col)
        assert signature == 1 and locator == image.base + self_rva
        assert image.text(image.base + type_rva + 16) == type_name
    def code(rva, length):
        location = image.offset(image.base + rva)
        if location is None:
            raise ValueError(f'Unmapped evidence RVA {rva:x}')
        return image.data[location:location + length]

    def call_target(rva):
        instruction = code(rva, 5)
        assert instruction[0] == 0xe8
        return rva + 5 + struct.unpack_from('<i', instruction, 1)[0]

    def rip_target(rva):
        instruction = code(rva, 7)
        assert instruction[:2] in (bytes.fromhex('48 8b'), bytes.fromhex('48 8d'), bytes.fromhex('4c 8d'))
        return rva + 7 + struct.unpack_from('<i', instruction, 3)[0]

    # The AI-only physics cvar binds by its native constructor, not by a guessed
    # global name. Both consumers load idCVarData then compare its integer +8.
    physics_cvar = 0x612f4d0
    assert image.text(image.base + rip_target(0x1ea4c6)) == 'ai_enablePhysics'
    assert image.text(image.base + rip_target(0x1ea4bf)) == '1'
    assert rip_target(0x1ea4cd) == physics_cvar
    for load, compare, branch, target in ((0xbc77bd, 0xbc77c4, 0xbc77c8, 0xbc7945),
                                          (0xc72832, 0xc72839, 0xc7283d, 0xc72ad9)):
        assert rip_target(load) == physics_cvar
        assert code(compare, 4) == bytes.fromhex('83 78 08 00')
        instruction = code(branch, 6)
        assert instruction[:2] == bytes.fromhex('0f 84')
        assert branch + 6 + struct.unpack_from('<i', instruction, 2)[0] == target
    assert code(0xbc7945, 6) == bytes.fromhex('48 83 c4 20 5f c3')
    assert code(0xc72ad9, 26)[-1] == 0xc3
    # Actual physics integration calls lie after the zero branch. Both ordinary
    # pre-frame and scheduled-job callers enter that same guarded C72800 body.
    assert call_target(0xc729d1) == 0xd42630
    assert call_target(0xc72a4e) == 0xd41250
    assert call_target(0xc72a56) == 0xbc0770
    assert call_target(0xc6ecec) == 0xc72800
    assert call_target(0xc736a9) == 0xc72800
    assert call_target(0xbc7871) == 0x9bfac0

    # Main AI think has a separate gate; zero retains native maintenance calls
    # and does not replace the independently audited physics integration gate.
    assert image.text(image.base + rip_target(0x1ea246)) == 'ai_enable'
    assert image.text(image.base + rip_target(0x1ea23f)) == '1'
    assert rip_target(0x1ea24d) == 0x612f450
    assert rip_target(0xbcc32d) == 0x612f450
    assert code(0xbcc337, 4) == bytes.fromhex('83 78 08 00')
    assert code(0xbcc33b, 2) == bytes.fromhex('75 12')
    assert call_target(0xbcc33d) == 0xc00c10
    assert call_target(0xbcc345) == 0xbffe60
    assert code(0xbcc34a, 1) == bytes.fromhex('e9')
    assert 0xbcc34f + struct.unpack('<i', code(0xbcc34b, 4))[0] == 0xbccca2

    # Existing native setter resolves the supplied name through virtual Find,
    # then passes the text to idCVar's forced string setter. No raw cvar writes.
    for slot, function in ((0x20, 0x417e50), (0x38, 0x4191d0)):
        method = struct.unpack('<Q', code(0x25ffdd0 + slot, 8))[0]
        assert method == image.base + function
    assert code(0x4191dc, 3) == bytes.fromhex('ff 50 20')
    assert code(0x4191e4, 3) == bytes.fromhex('41 b0 01')
    for rva, target in ((0x4191f2, 0x339d90), (0x339d90, 0x339b10)):
        instruction = code(rva, 5)
        assert instruction[0] == 0xe9
        assert rva + 5 + struct.unpack_from('<i', instruction, 1)[0] == target

    # Native registration supports canonical aliases: duplicates retain the
    # registry object and make the incoming static wrapper share its data.
    # This helper is evidence for the binding contract, not called by LAB.
    assert call_target(0x418ef8) == 0x339a20
    alias = code(0x339a20, 5)
    assert alias[0] == 0xe9
    assert 0x339a25 + struct.unpack_from('<i', alias, 1)[0] == 0x1bafabe0
    assert code(0x1bafabe0, 7) == bytes.fromhex('48 8b 02 48 89 01 c3')

    if self_test:
        original = image.data
        # Independently reject corruption of the movement gate's global operand,
        # integer-field offset, branch opcode and branch destination as well as
        # every guarded function entry. These protect the real skipped operation.
        points = [rva for rva, _, _ in table] + [
            0xbc77bd + 3, 0xbc77c4 + 2, 0xbc77c8, 0xbc77c8 + 2,
            0xc72832 + 3, 0xc72839 + 2, 0xc7283d, 0xc7283d + 2,
            0xbcc32d + 3, 0xbcc337 + 2, 0xbcc33b, 0xbcc33b + 1,
        ]
        for rva in points:
            altered = bytearray(original)
            altered[image.offset(image.base + rva)] ^= 1
            image.data = altered
            assert not matches(image, table), 'Corrupted code was accepted'
        image.data = original
    print(f'PASS: retail 1.1 identity, {len(table)} code guards, AI think/physics cvar gates and integration callers, native setter ABI and cvar-system RTTI; '
          f'SHA256 {identity}; mutation rejection={self_test}; no game code executed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('--self-test', action='store_true')
    arguments = parser.parse_args()
    verify(arguments.exe, arguments.self_test)
