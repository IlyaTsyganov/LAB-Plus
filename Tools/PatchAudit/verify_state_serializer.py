"""Verify selected checkpoint paths in a local Steam 1.1 image, as data.

Print a JSON report to stdout. Never launch the image, inspect a process or
open saves. The checks reproduce specific observations from a manual code
review. They cannot establish live job completion or snapshot completeness.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from audit_executables import Image
from verify_ai_freeze_profile import Evidence, require
from verify_practice_profiles import profiles


def reflected_fields(e, types, owner):
    rva = types.get(owner)
    require(rva is not None, f'Missing type {owner}')
    base = e.image.base
    require(e.text(e.u64(rva) - base) == owner, f'Wrong type for {owner}')
    size = e.u64(rva + 16)
    table = e.u64(rva + 32) - base
    fields = {}
    for index in range(2000):
        row = table + index * 72
        key = e.u64(row + 16)
        if not key:
            return fields
        offset, length = e.i32(row + 24), e.i32(row + 28)
        if length <= 0:  # Opaque and packed fields do not establish byte offsets.
            continue
        name = e.text(key - base)
        require(0 <= offset <= size - length and name not in fields, f'Invalid {owner}.{name}')
        kind = e.text(e.u64(row) - base)
        ops = e.u64(row + 8)
        fields[name] = offset, kind, e.text(ops - base) if ops else '', length
    raise ValueError(f'Unterminated field table in {owner}')


def verify_layout(e, types):
    # These offsets also tie the file, callback and scheduler operands below to
    # named owners. Presence of fields in a class does not imply serialization.
    expected = {
        'idGameSystemLocal': dict(mapInstance=0x50, retainedFiles=0x88, saveGameSerializer=0xb0,
                                  pendingSaveGameRequests=0x9c30, lastGameSaveTime=0x9d30),
        'idGameSystem::allocMapInstanceParm_t': dict(saveGameFiles=0x20, numSaveGameFiles=0x28),
        'idSaveGameRequestParms': dict(persistToStorage=0x61, isCheckpoint=0x64),
        'idFile_Memory': dict(mode=0x140, fileSize=0x150, filePtr=0x168, curPtr=0x170, ownsData=0x178),
        'idSaveGameSerializer': dict(slotSaveData=0, profileSaveDataPtr=0x1e4090, jobData=0x1e40e8,
                                     compressQueue=0x1e4118),
        'serSaveFileData_t': dict(serSaveEntries=0, serSaveDataList=0xdc018, serSaveEntryIndex=0x1e4030,
                                  serSaveDataIndex=0x1e4060),
        'saveGameSerializerCollectData_t': dict(serializer=0, file=8, writeDataJob=0x18,
                                                pageTableOffset=0x20, compressQueue=0x28),
        'serializerEntry_t': dict(serFunc=0x30, serType=0x38, serSpan=0x3c, serIsGated=0x48),
        'serializerData_t': dict(serData=0x30, serInternalKey=0x48, markToClear=0x59),
        'idJsonSerializer': dict(isWriting=0, valueToSerialize=8),
        'idPlayer': dict(hands=0xc5a0),
        'idEncounterManager': dict(activeScriptCommands=0xc50, multiConditionStack=0xce8),
        'idTrigger': dict(triggerOnce=0xb6c, nextTriggerTime=0xc28),
        'idMover': dict(move=0x2860, physEndTime=0x28f0),
        'idSnapShot::objectState_t': dict(buffer=0x10, snapSequence=0x2c, stateDeleted=0x30),
        'idAnimator_AnimWeb::idAnimWebSnapshot': dict(stateChanges=0, iCurrentChange=0xc0, path=0xc4,
                                                     pathID=0x104, active=0x108),
        'idMD6Leaf': dict(lastTotalWeight=0x18),
        'idMD6LeafPlay': dict(startTime=0x28, startTimeFraction=0x3c, lastEventFrame=0x48),
        'idEvent': dict(args=0x18, data=0xd8, time=0xf0, object=0xf8),
        'idEventArg': dict(type=0, value=8),
        'idWeapon': dict(nextFireTime=0x1a30, lastFireTime=0x1a40, chargeParms=0x3140),
        'idWeapon::chargeParms_t': dict(dischargeTimeoutStartTime=0x20, canChargeTime=0x28,
                                        chargeStartTime=0x48, chargePercentForFireEvent=0xb0,
                                        chargeValuesForFireEvent=0xb8),
        'idRandom': dict(seed=0),
        'idAnimation': dict(randomNumberGenerator=8),
        'idAnimator_Channel': dict(random=0x90),
        'idPlayerMechanicLedgeGrab': dict(handsRandomGenerator=0x5270),
        'idMusicEntity': dict(initialState=0xb58, initialSwitchGroup=0xb60, startWhenSpawned=0xbd0),
    }
    observed = {owner: reflected_fields(e, types, owner) for owner in expected}
    for owner, fields in expected.items():
        for name, offset in fields.items():
            require(observed[owner].get(name, (None,))[0] == offset, f'Unexpected layout of {owner}.{name}')
    snapshot = observed['idAnimator_AnimWeb::idAnimWebSnapshot']
    require(snapshot.keys() == expected['idAnimator_AnimWeb::idAnimWebSnapshot'].keys() and
            snapshot['stateChanges'][1:] == ('idAnimator_AnimWeb::animWebStateChange_t', '[2]', 0xc0),
            'Unexpected set of graph snapshot fields')
    for owner in ('idAnimation', 'idAnimator_Channel', 'idPlayerMechanicLedgeGrab'):
        for field in expected[owner]:
            require(observed[owner][field][1:] == ('idRandom', '', 4), f'Unexpected RNG owner {owner}')
    require(observed['idSaveGameSerializer']['profileSaveDataPtr'][1:] == ('serSaveFileData_t', '*', 8)
            and observed['idFile_Memory']['ownsData'][1:] == ('bool', '', 1), 'Unexpected ownership fields')
    clock = 'idTypesafeTime < long long , gameTimeUnique_t , 999960 >'
    for key in ('nextFireTime', 'lastFireTime'):
        require(observed['idWeapon'][key][1:] == (f'idArray < {clock} , 2 >', '', 16),
                f'Unexpected clock pair for {key}')
    for key in ('dischargeTimeoutStartTime', 'canChargeTime', 'chargeStartTime'):
        require(observed['idWeapon::chargeParms_t'][key][1:] == (clock, '', 8),
                f'Unexpected clock units for {key}')
    return sum(map(len, expected.values()))


def verify_paths(e):
    def call(site, target):
        require(e.relative(site, 0xe8) == target, f'Unexpected call at {site:#x}')

    def address(site, target):
        require(e.u64(site) == e.image.base + target, f'Unexpected target at {site:#x}')

    def label(site, expected):
        target = e.rip(site, b'\x48\x8d\x15')
        require(e.text(target) == expected, f'Unexpected key at {site:#x}')

    # Map constructor, retained file selected by name, getter used by the
    # checkpoint entry point, file size reset and switch to write mode.
    map_table = e.rip(0xb6186f, b'\x48\x8d\x05')
    address(map_table + 0x230, 0xb7fc00)
    address(map_table + 0x250, 0xb75f80)
    require(e.i32(0xb7fc53) == 0x250 and e.i32(0xb80510) == 0x120, 'Checkpoint file calls changed')
    label(0xb53397, 'game_duration.dat')
    call(0xb5339e, 0x3406a0)
    label(0xb82f70, 'game_duration.dat')
    require(e.i32(0xb82f8a) == e.i32(0xb75f83) == 0xb0fb0, 'Map file binding changed')
    file_table = e.rip(0x3406b5, b'\x48\x8d\x05')
    address(file_table + 0x120, 0x340e20)
    call(0x340e29, 0x340d90)
    require(e.i32(0x340da2) == 0x150, 'File size reset changed')
    call(0xb80517, 0x341630)
    label(0x1e8626, 'savegame_useDataCollectionJob')
    require(e.rip(0x1e862d, b'\x48\x8d\x0d') == e.rip(0xb80526, b'\x48\x8b\x05'),
            'Job setting no longer bound to checkpoint path')

    # Selected registrations, not the number of instances in any map.
    registrations = {
        'DoNotSpawnEntityList_%s': (0xba6913, 0xba6997),
        'CheckPointHistory': (0xba6bcf, 0xba6c46),
        'GlobalEncounterManager': (0xba70b5, 0xba7135),
        'breakableFuncChckPt': (0xba7685, 0xba76f5),
        'destructibleFuncChckPt': (0xba77a3, 0xba7813),
        'inventoryCheckpointData_%d': (0x16e38df, 0x16e394c),
        'playerCheckpointData_%d': (0x16e3b1c, 0x16e3b7f),
        'inventoryAmmoCount_%d': (0x16e3b9d, 0x16e3c0c),
    }
    for key, (site, registration) in registrations.items():
        label(site, key)
        call(registration, 0xa8ed00)

    # Synchronous collection can also enumerate profile entries. Both paths
    # use the same per-entry function. Packaging consumes the accumulated list.
    call(0xb80565, 0xa8c640)
    call(0xa8c6a0, 0xa8c730)
    require(e.i32(0xa8c6b7) == 0x1e4090, 'Collection profile branch changed')
    call(0xa8c6f1, 0xa8c730)
    call(0xb80574, 0xa902d0)
    call(0xa9031b, 0xa903e0)
    call(0xa90522, 0xa8ff10)
    call(0xb8054b, 0xa8c980)
    tasks = {
        'collect': (0xa8c9d9, 0xa8b450), 'header': (0xa8ca07, 0xa8b530),
        'pages': (0xa8ca26, 0xa8b6c0), 'finalize': (0xa8ca45, 0xa8b6e0),
    }
    for site, task in tasks.values():
        address(e.rip(site, b'\x4c\x8d\x05'), task)
    call(0xa8b4a7, 0xa8c730)
    require(e.relative(0xa8b6ce, 0xe9) == 0xa8ff10, 'Page writer changed')
    call(0xa8b717, 0xa8d0e0)
    require(e.i32(0xa8b708) == e.i32(0xa8b71e) == 0x100380 and
            e.i32(0xa8b70e) == e.i32(0xa8b724) == 0x100384, 'Queue drain comparison changed')
    call(0xa8b94a, 0x341610)
    call(0xb80604, 0xa8fbb0)
    call(0xa8fbc6, 0x457360)
    call(0x4573a5, 0x4579a0)
    require(e.i32(0xa8cacb) == e.i32(0xa8fbd5) == 0x1e4100, 'Job handle stores changed')
    require(e.u64(e.rip(0xa8fbcb, b'\x48\x8b\x05')) == 0, 'Reset handle constant changed')

    # Reading a file and running the handlers are separate operations.
    call(0xba683d, 0xa8ec50)
    require(e.i32(0xa8ecaa) == 0xdc020 and e.i32(0xa8ecae) == 0, 'Row count reset changed')
    call(0xa8ecca, 0xa8e0b0)
    label(0xa8e2e3, 'invalid page table offset')
    label(0xa8e353, 'invalid page count')
    call(0xba9695, 0xa8f5b0)
    call(0xa8f5f8, 0xa8f670)
    require(e.i32(0xa8f60e) == 0x1e4090, 'Restore profile branch changed')
    call(0xa8f639, 0xa8f670)
    require(e.read(0xa8c8f9, 1) == b'\1' and e.read(0xa8f848, 1) == b'\0', 'JSON modes changed')
    player = e.rip(0x16e3b09, b'\x48\x8d\x05')
    require(player == 0x16dd730 and e.i32(player + 0xed) == 0xc5a0, 'Player hands binding changed')
    require(e.read(0x16dd811, 2) == bytes((0x75, 0x16dd83f - 0x16dd813)), 'Read branch changed')
    call(0x16dd838, 0x1654af0)
    # Local clock translation and timeout evaluation use the same game clock.
    # No native path is invoked. The phase and the event list have separate owners.
    call(0x1990a22, 0xb5e450)
    call(0x1985bd5, 0xb5e450)
    call(0x199db24, 0x1985b20)
    require(e.i32(0x1990a3c) == 0x127da8 and e.i32(0x1990a43) == 0x1a40 and
            e.read(0x1990a53, 1) == e.read(0x1990a63, 1) == bytes([0xf0]) and
            e.u64(0x3406cb8) == (1 << 64) - 1, 'Fire clock rebase or sentinel changed')
    require(e.i32(0x1990b51) == e.i32(0x1985c13) == 0x3160 and
            e.i32(0x1990b62) == e.i32(0x1985bdd) == 0x3168, 'Cooldown interval binding changed')
    require(e.i32(0x199a2d6) == 0x31f8 and e.i32(0x199a327) == 0x31f0,
            'Event parameter list or threshold binding changed')
    return {
        'actionTimeRebase': '0x1990a00',
        'registrationCalls': {key: hex(site) for key, (_, site) in registrations.items()},
        'jobEntryPoints': {role: hex(entry) for role, (_, entry) in tasks.items()},
        'playerReadResetCall': '0x16dd838',
    }


def audit(path, self_test):
    image = Image(path)
    profile = profiles().get((image.timestamp, image.size))
    require(profile and profile['version'] == '1.1', 'Expected Steam retail 1.1')
    sha = hashlib.sha256(image.data).hexdigest()
    require(sha == profile['sha256'], 'Retail SHA-256 mismatch')
    evidence = Evidence(image)
    fields = verify_layout(evidence, image.metadata())
    paths = verify_paths(evidence)
    mutations = []
    if self_test:
        for rva in (0xb82f8a, 0x16e3b7f, 0xa8ca45, 0xa8fbd5, 0xa8ecae, 0x16dd838, 0x1990b51, 0x199a327):
            changed = Evidence(image, {rva: evidence.read(rva, 1)[0] ^ 1})
            try:
                verify_paths(changed)
            except ValueError:
                mutations.append(hex(rva))
            else:
                raise ValueError(f'Missed private evidence mutation at {rva:#x}')
    return dict(version='1.1', sha256=sha, static='passed', reflectedFields=fields,
                rejectedMutations=mutations, liveRestore='untested', **paths)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executable', type=Path)
    parser.add_argument('--self-test', action='store_true')
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.executable, args.self_test), indent=2))
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))
