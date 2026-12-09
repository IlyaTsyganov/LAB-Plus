"""Read-only retail 1.1 audit of Encounter Inspector fields and consumers.

No game execution, game bytes, assets or local paths are exported. --self-test
changes only private in-memory copies and requires independent guard rejection.
"""
import argparse
import hashlib
from pathlib import Path
import re
import struct

from audit_executables import Image

EXPECTED_SHA256 = '0fa3177e7f74a5fe7571e1f2954db649dc99a1c8c6f6050a2a39ef799d37ea7f'
REQUIRED_FIELDS = {
    'idEncounterManager': {
        'activeScriptCommands': (0xc50, 24, 'idList < idEncounterEvent * , TAG_IDLIST , false >', ''),
        'activeScriptIndex': (0xd00, 4, 'int', ''),
        'managedEncounterSpawns': (0xc38, 24, 'idList < idEncounterSpawn_t , TAG_IDLIST , false >', ''),
        'adoptedStandAloneAI': (0xeb0, 24, 'idList < idManagedClassPtr < idAI2 > , TAG_IDLIST , false >', ''),
    },
    'idManagedClass': {'objectNumber': (0x10, 4, 'int', '')},
    'idEncounterEvent': {
        'owner': (0x38, 32, 'idManagedClassPtr < idEncounterManager >', ''),
        'label': (0x58, 48, 'idStr', ''),
    },
    'idEncounterEvent_MaintainAICount': {
        'desiredAiCount': (0x90, 4, 'int', ''), 'currentCount': (0xc8, 4, 'int', ''),
        'maxAIToRespawn': (0x94, 4, 'int', ''), 'disabled': (0xcc, 1, 'bool', ''),
        'initialized': (0xcd, 1, 'bool', ''), 'waitingToRespawn': (0xbc, 1, 'bool', ''),
        'trackedActors': (0xf0, 24, 'idList < idEncounterSpawn_t , TAG_IDLIST , false >', ''),
    },
    'idEncounterEvent_WaitAIRemaining': {
        'targetAICount': (0xc0, 4, 'int', ''),
        'trackedActors': (0xa8, 24, 'idList < idEncounterSpawn_t , TAG_IDLIST , false >', ''),
    },
    'idEncounterEvent_WaitKillCount': {
        'activeKillCount': (0xa8, 4, 'int', ''), 'desiredkillCount': (0xac, 4, 'int', ''),
        'includeSyncStartAsKill': (0xb0, 1, 'bool', ''),
    },
    'idEncounterEvent_WaitForMaintainComplete': {
        'remainingSpawnCount': (0xc0, 4, 'int', ''),
        'trackedMaintainCommands': (0xa8, 24, 'idList < idEncounterEvent_MaintainAICount * , TAG_IDLIST , false >', ''),
    },
    'idEncounterEvent_WaitMultipleConditions': {
        'conditionCount': (0xa8, 4, 'int', ''), 'logicOperator': (0xc8, 4, 'encounterLogicOperator_t', ''),
        'waitEvents': (0xb0, 24, 'idList < idEncounterEvent_Wait * , TAG_IDLIST , false >', ''),
    },
    'idEncounterSpawn_t': {'actor': (8, 32, 'idManagedClassPtr < idEntity >', '')},
}
# Highlight authority uses typed native manager membership, never names alone.
for _name, _offset, _type in (
        ('preCombatTriggers', 0xdb8, 'idEncounterTrigger_PreCombat'),
        ('commitTriggers', 0xdd0, 'idEncounterTrigger_Commit'),
        ('exitTriggers', 0xde8, 'idEncounterTrigger_Exit'),
        ('userFlagTriggers', 0xe00, 'idEncounterTrigger_RaiseUserFlag'),
        ('combatGroupingTriggers', 0xe18, 'idEncounterTrigger_OverrideCombatGrouping'),
        ('ambientAudioTriggers', 0xe30, 'idEncounterTrigger_AmbientAIAudio')):
    REQUIRED_FIELDS['idEncounterManager'][_name] = (
        _offset, 24, f'idList < idManagedClassPtr < {_type} > , TAG_IDLIST , false >', '')
    REQUIRED_FIELDS[f'idManagedClassPtr < {_type} >'] = {
        'spawnId': (0, 4, 'idSpawnId', ''), 'serializedSpawnId': (4, 4, 'idSpawnId', ''),
        'ptr': (8, 8, _type, '*')}
REQUIRED_FIELDS['idEntity'] = {'physics': (0x1d0, 8, 'idPhysics', '*')}
REQUIRED_FIELDS['idPhysics'] = {'mapInstance': (0x70, 8, 'idMapInstance', '*')}
REQUIRED_FIELDS['idHavokPhysics_Base'] = {'bodyBoundsWorld': (0xe0, 24, 'idBounds', '')}
for _type in ('idEntity', 'idAI2', 'idEncounterManager'):
    REQUIRED_FIELDS[f'idManagedClassPtr < {_type} >'] = {
        'spawnId': (0, 4, 'idSpawnId', ''), 'serializedSpawnId': (4, 4, 'idSpawnId', ''),
        'ptr': (8, 8, _type, '*'),
    }


def fields(image, metadata, name):
    at = image.offset(image.base + metadata[name])
    size = struct.unpack_from('<Q', image.data, at + 16)[0]
    pointer = struct.unpack_from('<Q', image.data, at + 32)[0]
    result = {}
    for index in range(2000):
        row = image.offset(pointer + index * 72)
        if row is None:
            raise ValueError(f'Unmapped field table: {name}')
        typ, ops, key, offset, width = struct.unpack_from('<QQQii', image.data, row)
        if not key:
            return result
        field_name = image.text(key)
        if offset >= 0 and width > 0 and offset + width <= size:
            result[field_name] = (offset, width, image.text(typ).strip(), image.text(ops).strip() if ops else '')
    raise ValueError(f'Unterminated field table: {name}')


def guards():
    header = (Path(__file__).resolve().parents[2] / 'Native/CollisionViewer/src/encounter_inspector.h').read_text(encoding='utf-8')
    block = header.split('encounterInspectorCodeGuards[]{', 1)[1].split('};', 1)[0]
    table = [(int(rva, 16), int(size), int(value, 16)) for rva, size, value in
             re.findall(r'\{(0x[0-9a-f]+),\s*(\d+),\s*(0x[0-9a-f]+)ull\}', block)]
    required = {0x100a2c0: 400, 0x1015a20: 1546, 0x10048c0: 327,
                0x1004f50: 1229, 0x1004e80: 142, 0x1005420: 353,
                0xb9ec30: 49, 0xb9e9e0: 374}
    if {rva: size for rva, size, _ in table} != required:
        raise ValueError('Missing or changed encounter consumer guard coverage')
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
        raise ValueError('Encounter consumer fingerprint mismatch')
    # Native GetSpawnId uses the reflected object number, a special world index,
    # and a direct current-token table. The resolver returns the independent
    # pointer-table entry only after a token match. No packed bits are guessed.
    def displacement(rva):
        return struct.unpack_from('<I', image.data, image.offset(image.base + rva))[0]
    if image.data[image.offset(image.base + 0xb9ec42)] != 0x10 or displacement(0xb9ec44) != 0x3ffe or \
            displacement(0xb9ec57) != 0x21ad0 or displacement(0xb9eb41) != 0x1ad0:
        raise ValueError('Unknown native object-number/token/pointer-table operands')
    # ASLR must not change any byte that runtime hashes.
    pe = struct.unpack_from('<I', image.data, 60)[0]
    reloc_rva, reloc_size = struct.unpack_from('<II', image.data, pe + 24 + 112 + 5 * 8)
    at = image.offset(image.base + reloc_rva)
    end = at + reloc_size
    relocations = []
    while at < end:
        page, size = struct.unpack_from('<II', image.data, at)
        if size < 8 or at + size > end:
            raise ValueError('Malformed relocation block')
        for offset in range(at + 8, at + size, 2):
            entry = struct.unpack_from('<H', image.data, offset)[0]
            kind = entry >> 12
            if kind:
                if kind != 10:
                    raise ValueError('Unknown x64 relocation width')
                relocations.append((page + (entry & 4095), 8))
        at += size
    for rva, size, _ in table:
        if any(begin < rva + size and begin + width > rva for begin, width in relocations):
            raise ValueError(f'ASLR relocation intersects consumer {rva:x}')
    metadata = image.metadata()
    # Native debug labels independently name the two branches whose boolean
    # aggregation is covered by the WaitMultipleConditions consumer guard.
    if image.text(image.base + 0x277ba80) != 'Multi Condition: AND' or image.text(image.base + 0x277ba98) != 'Multi Condition: OR':
        raise ValueError('Unknown native AND/OR branch labels')
    field_count = 0
    for name, wanted in REQUIRED_FIELDS.items():
        actual = fields(image, metadata, name)
        for key, expected in wanted.items():
            if actual.get(key) != expected:
                raise ValueError(f'Unsupported field: {name}.{key}')
            field_count += 1
    for rva, name in ((0x2777658, 'idEncounterEvent_MaintainAICount'),
                      (0x2777b88, 'idEncounterEvent_WaitAIRemaining'),
                      (0x2777a08, 'idEncounterEvent_WaitKillCount'),
                      (0x2777888, 'idEncounterEvent_WaitMultipleConditions'),
                      (0x2777d08, 'idEncounterEvent_WaitForMaintainComplete')):
        pointer = struct.unpack_from('<Q', image.data, image.offset(image.base + rva - 8))[0]
        col = image.offset(pointer)
        signature, _, _, type_rva, _, self_rva = struct.unpack_from('<IIIIII', image.data, col)
        if signature != 1 or pointer != image.base + self_rva or image.text(image.base + type_rva + 16) != '.?AV' + name + '@@':
            raise ValueError('Encounter x64 RTTI/COL mismatch')
    if self_test:
        original = image.data
        for rva, _, _ in table:
            changed = bytearray(original)
            changed[image.offset(image.base + rva)] ^= 1
            image.data = changed
            if matches(image, table):
                raise ValueError('Corrupted private consumer was accepted')
        image.data = original
    print(f'PASS: retail 1.1 SHA, {field_count} reflected fields, five RTTI identities, '
          f'{len(table)} consumer fingerprints, native token/pointer operands and AND/OR labels, no overlapping ASLR relocations'
          + (' and independent changed-consumer rejection.' if self_test else '.'))
    print('No game process, engine call, game memory write, game bytes or asset export.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('--self-test', action='store_true')
    arguments = parser.parse_args()
    verify(arguments.exe, arguments.self_test)
