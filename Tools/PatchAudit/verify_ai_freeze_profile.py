"""Read-only AI freeze audit for all 22 supported retail executable versions.

python Tools/PatchAudit/verify_ai_freeze_profile.py GAME.exe ... --self-test --out report.json
No executable is run. Reports contain identities, RVAs and results, never local
paths or game bytes. Requires only Python and the adjacent dependency-free PE
reader. Checks exact SHA, native profile/header agreement, constructor forwarding,
consumer gates, Find/Set ABI, canonical data aliases, relocation independence
and the reflected scaled game clock. Per-version gameplay acceptance is separate.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

from audit_executables import Image
from verify_practice_profiles import profiles as retail_profiles

ROOT = Path(__file__).resolve().parents[2]
MATRIX = ROOT / 'docs/validation/ai-freeze-patch-matrix.json'
HEADER = ROOT / 'Native/CollisionViewer/src/ai_freeze_profiles.h'


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def fnv(data):
    value = 1469598103934665603
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return value


class Evidence:
    def __init__(self, image, patches=None):
        self.image = image
        self.patches = patches or {}

    def read(self, rva, count):
        require(count >= 0 and 0 <= rva <= self.image.size - count, 'Evidence RVA outside image')
        if not count:
            return b''
        offset = self.image.offset(self.image.base + rva)
        end = self.image.offset(self.image.base + rva + count - 1)
        require(offset is not None and end == offset + count - 1, 'Evidence range outside mapped file')
        data = self.image.data[offset:offset + count]
        if self.patches:
            data = bytearray(data)
            for at, byte in self.patches.items():
                if rva <= at < rva + count:
                    data[at - rva] = byte
        return data

    def u64(self, rva):
        return struct.unpack('<Q', self.read(rva, 8))[0]

    def i32(self, rva):
        return struct.unpack('<i', self.read(rva, 4))[0]

    def text(self, rva, limit=1024):
        value = bytearray()
        for at in range(limit):
            byte = self.read(rva + at, 1)[0]
            if byte == 0:
                return value.decode('ascii')
            value.append(byte)
        raise ValueError('Unterminated evidence string')

    def relative(self, rva, opcode):
        require(self.read(rva, 1)[0] == opcode, 'Relative call/jump opcode changed')
        return rva + 5 + self.i32(rva + 1)

    def rip(self, rva, prefix):
        require(self.read(rva, 3) == prefix, 'RIP-relative operand opcode changed')
        return rva + 7 + self.i32(rva + 3)

    def branch(self, rva, condition):
        if condition == 'jne':
            require(self.read(rva, 1) == b'\x75', 'Think conditional branch changed')
            return rva + 2 + struct.unpack('<b', self.read(rva + 1, 1))[0], 2
        require(condition == 'je' and self.read(rva, 2) == b'\x0f\x84', 'Physics conditional branch changed')
        return rva + 6 + self.i32(rva + 2), 6


def verify_role_bindings(row):
    forwarding, abi = row['proof']['constructorForwarding'], row['proof']['cvarABI']
    require(len(abi['forcedThunks']) == 1, 'Expected one audited forced-setter thunk')
    expected = {
        'cvarStaticConstructorWrapper': (forwarding['wrapper'], 109),
        'cvarDataConstructor': (forwarding['factoryConstructor'], forwarding['factoryLength']),
        'cvarForcedThunk': (abi['forcedThunks'][0], 5),
        'cvarForcedStringSetter': (abi['forcedSetter'], abi['forcedSetterLength']),
        'cvarFind': (row['profile']['find'], abi['findLength']),
        'cvarSystemSetString': (row['profile']['set'], 48),
    }
    for name, cvar in row['cvars'].items():
        expected[name + 'Constructor'] = (cvar['constructor'], 73)
        for index, consumer in enumerate(cvar['consumers']):
            begin, end = consumer['function']
            expected[name + 'Consumer' + str(index)] = (begin, end - begin)
    for guard in row['guards']:
        require((guard['rva'], guard['length']) == expected[guard['role']],
                'Code guard does not cover its semantic evidence role')


def configured_profiles():
    rows = json.loads(MATRIX.read_text(encoding='utf-8'))['profiles']
    retail = retail_profiles()
    require(len(rows) == len(retail) == 22, 'Expected exactly 22 supported retail versions')
    header = HEADER.read_text(encoding='utf-8-sig')
    arrays = {}
    for name, body in re.findall(r'AiFreezeCodeGuard\s+(\w+)\[\]\{(.*?)\n\};', header, re.S):
        arrays[name] = [(int(rva, 16), int(size), int(value, 16), release == 'true')
                        for rva, size, value, release in re.findall(
                            r'\{(0x[0-9a-f]+),\s*(\d+),\s*(0x[0-9a-f]+)ull,\s*(true|false)\}', body)]
    block = header.split('aiFreezeNativeProfiles[]{', 1)[1].split('};', 1)[0]
    native = {}
    for line in block.splitlines():
        match = re.match(r'\s*\{((?:0x[0-9a-f]+,\s*){7})(\w+),\s*sizeof\(\2\) / sizeof\(\2\[0\]\)\}', line)
        if not match:
            require(not line.strip(), 'Malformed native AI profile row')
            continue
        values = tuple(int(value, 16) for value in re.findall(r'0x[0-9a-f]+', match[1]))
        require(values[:2] not in native, 'Duplicate native AI profile identity')
        native[values[:2]] = (values, arrays[match[2]])
    require(len(native) == len(arrays) == 22, 'Missing native AI profile/guard table')
    roles = {'cvarStaticConstructorWrapper', 'cvarDataConstructor', 'cvarForcedThunk',
             'cvarForcedStringSetter', 'cvarFind', 'cvarSystemSetString',
             'ai_enableConstructor', 'ai_enableConsumer0', 'ai_enablePhysicsConstructor',
             'ai_enablePhysicsConsumer0', 'ai_enablePhysicsConsumer1'}
    keys = ('timestamp', 'imageSize', 'thinkCvar', 'physicsCvar', 'cvarVtable', 'find', 'set')
    result = {}
    for row in rows:
        identity = row['timestamp'], row['imageSize']
        require(identity not in result and identity in retail, 'Unknown/duplicate matrix identity')
        require(row['sha256'] == retail[identity]['sha256'], 'Matrix retail SHA mismatch')
        require(tuple(row['profile'][key] for key in keys) == native[identity][0], 'Matrix/native profile mismatch')
        guards = row['guards']
        require(len(guards) == 11 and {g['role'] for g in guards} == roles, 'Missing audited role')
        require(len({g['rva'] for g in guards}) == 11, 'Duplicate guarded function')
        expected = [(g['rva'], g['length'], int(g['fnv64'], 16), g['release']) for g in guards]
        require(expected == native[identity][1], 'Matrix/native code guard mismatch')
        for guard in guards:
            require(0 < guard['length'] <= 4096 and guard['relocations'] == 0, 'Invalid guard extent')
            require(guard['release'] == ('Consumer' not in guard['role']), 'Incorrect acquire/release guard role')
        verify_role_bindings(row)
        result[identity] = row
    return result


def relocation_spans(image):
    pe = struct.unpack_from('<I', image.data, 60)[0]
    rva, size = struct.unpack_from('<II', image.data, pe + 24 + 112 + 5 * 8)
    evidence = Evidence(image)
    cursor, end, spans = rva, rva + size, []
    while cursor < end:
        page, length = struct.unpack('<II', evidence.read(cursor, 8))
        require(length >= 8 and length % 2 == 0 and cursor + length <= end, 'Malformed relocation block')
        for (entry,) in struct.iter_unpack('<H', evidence.read(cursor + 8, length - 8)):
            kind = entry >> 12
            require(kind in (0, 3, 10), 'Unsupported relocation type')
            if kind:
                spans.append((page + (entry & 4095), 8 if kind == 10 else 4))
        cursor += length
    return spans


def verify_zero_returns(e, row):
    tails = row['proof']['zeroReturns']
    consumers = row['cvars']['ai_enable']['consumers'] + row['cvars']['ai_enablePhysics']['consumers']
    require(len(tails) == len(consumers) == 3, 'Incomplete zero-return evidence')
    for index, (tail, consumer) in enumerate(zip(tails, consumers)):
        require(tail['role'] == ('think', 'physics0', 'physics1')[index], 'Zero-return role changed')
        begin, end = consumer['function']
        expected = row['proof']['think']['zeroEpilogue'] if index == 0 else consumer['destination']
        start, stop = tail['start'], tail['end']
        require(begin <= start == expected < stop <= end and stop - start <= 40, 'Zero path does not reach bounded in-function return')
        code = e.read(start, stop - start)
        if index == 1:
            require(code == bytes.fromhex('4883c4205fc3') and 'cookie' not in tail,
                    'Physics zero is not a stack-only return')
            continue
        # Only a stack cookie load/xor/check call is permitted before restoring
        # saved registers. No integration calls, jumps or other instructions.
        require(code[:3] == bytes.fromhex('488b4d') and code[4:7] == bytes.fromhex('4833cc'),
                'Zero epilogue does not prepare a stack cookie')
        cookie = e.relative(start + 7, 0xe8)
        require(cookie == tail['cookie'], 'Zero epilogue calls a different function')
        body = e.read(cookie, 32)
        require(hashlib.sha256(body).hexdigest() == tail['cookieSha256']
                and body[:3] == bytes.fromhex('483b0d') and body[10:14] == bytes.fromhex('48c1c110')
                and body[14:19] == bytes.fromhex('66f7c1ffff'), 'Zero-return call is not the audited security-cookie check')
        if index == 0:
            require(code[12:] == bytes.fromhex('4881c4080100005e5dc3'), 'Think zero epilogue has other work')
        else:
            require(code[12:16] == bytes.fromhex('488bbc24'), 'Physics zero does not restore saved RDI')
            stack_save = struct.unpack_from('<I', code, 16)[0]
            require((stack_save == 0x90 and code[20:] == bytes.fromhex('4883c4705dc3'))
                    or (stack_save == 0xb0 and code[20:] == bytes.fromhex('4881c4900000005dc3')),
                    'Physics zero epilogue has other work')


def verify_semantics(e, row):
    profile, proof = row['profile'], row['proof']
    forwarding = proof['constructorForwarding']
    wrapper = forwarding['wrapper']
    require(forwarding['wrapperCall'] == wrapper + 95, 'Constructor forwarding call position changed')
    require(e.relative(wrapper + 95, 0xe8) == forwarding['factoryConstructor'], 'Wrapper does not call audited factory')
    # Full wrapper and complete factory are guarded independently. The audited
    # wrapper preserves RDX=name, R8=reset and R9=flags while preparing stack args.
    require(e.read(wrapper, 6) == bytes.fromhex('40534883ec50'), 'Constructor forwarding prologue changed')
    for name, cvar in row['cvars'].items():
        begin = cvar['constructor']
        require(cvar['constructorLength'] == 73 and cvar['flags'] == 1, 'Static bool flags changed')
        require(e.read(begin + 20, 6) == bytes.fromhex('41b901000000'), 'Static bool flags operand changed')
        require(e.rip(begin + 31, bytes.fromhex('4c8d05')) == cvar['defaultRva'], 'Reset string binding changed')
        require(e.text(cvar['defaultRva']) == '1', 'AI cvar reset is not enabled')
        require(e.rip(begin + 38, bytes.fromhex('488d15')) == cvar['nameRva'], 'Cvar name binding changed')
        require(e.text(cvar['nameRva']) == name, 'Cvar constructor name changed')
        require(e.rip(begin + 45, bytes.fromhex('488d0d')) == cvar['staticRva'], 'Cvar object binding changed')
        require(e.relative(begin + 52, 0xe8) == wrapper == cvar['nativeConstructor'], 'Cvar constructor wrapper changed')
        expected_static = profile['thinkCvar' if name == 'ai_enable' else 'physicsCvar']
        require(cvar['staticRva'] == expected_static, 'Consumer and constructor static object mismatch')
        require(len(cvar['consumers']) == (1 if name == 'ai_enable' else 2), 'Incomplete AI consumer set')
        for consumer in cvar['consumers']:
            require(e.rip(consumer['load'], bytes.fromhex('488b05')) == expected_static, 'Consumer global operand changed')
            require(e.read(consumer['compare'], 4) == bytes.fromhex('83780800'), 'Consumer data int +8 test changed')
            require(consumer['compare'] + 4 == consumer['branch'], 'Conditional branch detached from comparison')
            target, branch_size = e.branch(consumer['branch'], consumer['condition'])
            require(target == consumer['destination'], 'Consumer zero/nonzero destination changed')
            begin, end = consumer['function']
            require(begin <= consumer['load'] < consumer['branch'] < target < end, 'Gate outside guarded function')
            for call, destination in consumer['directCalls']:
                require(begin <= call <= end - 5 and e.relative(call, 0xe8) == destination, 'Integration/maintenance call changed')
            if name == 'ai_enable':
                require(consumer['condition'] == 'jne' and target == proof['think']['mainBody'], 'Think zero no longer skips main AI')
                calls = [(at, to) for at, to in consumer['directCalls'] if consumer['branch'] < at < target]
                require([to for _, to in calls] == proof['think']['zeroMaintenanceCalls'] and len(calls) == 2, 'Think zero maintenance changed')
                require(e.relative(calls[-1][0] + 5, 0xe9) == proof['think']['zeroEpilogue'] > target, 'Think zero does not bypass main body')
            else:
                require(consumer['condition'] == 'je', 'Physics zero no longer exits')
                require(any(consumer['branch'] + branch_size <= at < target for at, _ in consumer['directCalls']),
                        'Physics zero does not bypass integration calls')
    abi = proof['cvarABI']
    vt = profile['cvarVtable']
    locator = e.u64(vt - 8) - e.image.base
    signature, _, _, type_rva, _, self_rva = struct.unpack('<IIIIII', e.read(locator, 24))
    require(signature == 1 and locator == self_rva and e.text(type_rva + 16) == '.?AVidCVarSystemLocal@@', 'CvarSystem RTTI mismatch')
    for slot, key in ((0x20, 'find'), (0x38, 'set'), (0x108, 'register')):
        require(e.u64(vt + slot) == e.image.base + abi[key], 'Native cvar virtual ABI slot changed')
    require(profile['find'] == abi['find'] and profile['set'] == abi['set'], 'Cvar method profile mismatch')
    setter = abi['set']
    require(e.read(setter + 12, 3) == bytes.fromhex('ff5020'), 'SetString no longer finds by name')
    require(e.read(setter + 20, 3) == bytes.fromhex('41b001'), 'SetString force flag changed')
    destination = e.relative(setter + 34, 0xe9)
    for thunk in abi['forcedThunks']:
        require(destination == thunk, 'Forced setter thunk chain changed')
        destination = e.relative(thunk, 0xe9)
    require(destination == abi['forcedSetter'], 'Native forced setter binding changed')
    require(proof['canonicalAliases'], 'No canonical alias evidence')
    for alias in proof['canonicalAliases']:
        destination = e.relative(alias['call'], 0xe8)
        for thunk in alias['thunks']:
            require(destination == thunk, 'Canonical alias assignment thunk changed')
            destination = e.relative(thunk, 0xe9)
        require(destination == alias['body'] and e.read(destination, 7) == bytes.fromhex('488b02488901c3'),
                'Canonical alias does not copy engine-owned data pointer')
    verify_zero_returns(e, row)


def verify_clock(e, row):
    clock = row['clock']
    caller, getter = int(clock['caller'], 16), int(clock['getter'], 16)
    code, body = e.read(caller, 37), e.read(getter, 54)
    require(hashlib.sha256(code).hexdigest() == clock['caller_sha256'], 'Clock caller changed')
    require(hashlib.sha256(body).hexdigest() == clock['getter_sha256'], 'Clock getter changed')
    require(code[:3] == bytes.fromhex('488b0d') and code[7:11] == bytes.fromhex('488d5424')
            and code[12:15] == bytes.fromhex('488b9f') and code[19:22] == bytes.fromhex('4881c1')
            and code[26:32] == bytes.fromhex('41b801000000'), 'Clock is not the domain-one game timer')
    displacement = struct.unpack_from('<I', code, 15)[0]
    require(displacement == int(clock['flame_offset'], 16), 'Clock player field differs from caller')
    require(e.relative(caller + 32, 0xe8) == getter, 'Clock getter call changed')
    require(e.rip(caller, bytes.fromhex('488b0d')) == int(clock['map_global'], 16), 'Clock map global changed')
    require(e.rip(getter, bytes.fromhex('488b05')) == int(clock['scaling_global'], 16), 'Clock scaling global changed')
    require(code[11] == int(clock['caller_stack'], 16)
            and struct.unpack_from('<I', code, 22)[0] == int(clock['time_manager_offset'], 16), 'Clock caller layout changed')
    legacy = bytes.fromhex('4c8bc983780800750f488b4110488b4818488bc248890ac34963c0488d0cc0498b4110488b4cc818488bc248890ac3')
    compact = bytes.fromhex('4c8b491083780800750b498b4118488902488bc2c34963c0488d0cc0498b44c918488902488bc2c3')
    require((clock['getter_variant'] == 'legacy' and body[7:54] == legacy)
            or (clock['getter_variant'] == 'compact' and body[7:47] == compact), 'Clock getter shape changed')
    require(clock['scaled_domain'] == 1 and clock['ticks_per_second'] == 999960, 'Clock domain changed')
    require(clock['class_candidates'], 'No reflected clock field')
    for candidate in clock['class_candidates']:
        info = int(candidate['info_rva'], 16)
        name, parent, size, _, rows = struct.unpack('<QQQQQ', e.read(info, 40))
        require(e.text(name - e.image.base) == 'idPlayer' and e.text(parent - e.image.base) == 'idActor', 'Clock reflected class changed')
        require(size == candidate['size'] and size <= 0x200000, 'Clock reflected class bounds changed')
        found = []
        for index in range(2048):
            typ, ops, key, offset, length = struct.unpack('<QQQii', e.read(rows - e.image.base + index * 72, 32))
            if not key:
                break
            if e.text(key - e.image.base) == 'flameBelchNextUseTime':
                found.append((e.text(typ - e.image.base).strip(), e.text(ops - e.image.base).strip() if ops else '', offset, length))
        require(found == [('idTypesafeTime < long long , gameTimeUnique_t , 999960 >', '', displacement, 8)]
                and displacement + 8 <= size, 'Clock field type, uniqueness or bounds changed')


def self_tests(e, row):
    checks = 0
    altered_row = dict(row)
    altered_row['guards'] = [dict(guard) for guard in row['guards']]
    for guard in altered_row['guards']:
        guard['rva'] ^= 1
        try:
            verify_role_bindings(altered_row)
        except ValueError:
            checks += 1
        else:
            raise ValueError('Misassigned semantic code guard accepted')
        guard['rva'] ^= 1
    # Corrupt bounded private slices, never the source EXE or a complete large image copy.
    for guard in row['guards']:
        data = bytearray(e.read(guard['rva'], guard['length']))
        for index in sorted({0, len(data) // 2, len(data) - 1}):
            data[index] ^= 1
            require(fnv(data) != int(guard['fnv64'], 16), 'Corrupted guarded region accepted')
            data[index] ^= 1
            checks += 1
    positions = [row['proof']['constructorForwarding']['wrapperCall'] + 1,
                 row['profile']['cvarVtable'] + 0x20, row['profile']['set'] + 21]
    for cvar in row['cvars'].values():
        positions.extend([cvar['constructor'] + 22, cvar['constructor'] + 48])
        for consumer in cvar['consumers']:
            positions.extend([consumer['load'] + 3, consumer['compare'] + 2, consumer['branch'], consumer['branch'] + 1])
    for tail in row['proof']['zeroReturns']:
        positions.extend([tail['start'], tail['end'] - 1])
        if 'cookie' in tail:
            positions.append(tail['start'] + 8)
    for at in positions:
        altered = Evidence(e.image, {at: e.read(at, 1)[0] ^ 1})
        try:
            verify_semantics(altered, row)
        except (ValueError, struct.error, UnicodeError):
            checks += 1
        else:
            raise ValueError('Changed constructor/global/int offset/branch/Find/Set semantic accepted')
    for at in (int(row['clock']['caller'], 16) + 15, int(row['clock']['getter'], 16) + 9):
        altered = Evidence(e.image, {at: e.read(at, 1)[0] ^ 1})
        try:
            verify_clock(altered, row)
        except (ValueError, struct.error, UnicodeError):
            checks += 1
        else:
            raise ValueError('Changed game-clock source accepted')
    return checks


def verify(path, configured, self_test=False):
    image = Image(path)
    row = configured.get((image.timestamp, image.size))
    require(row is not None, 'Unsupported retail PE identity')
    sha = hashlib.sha256(image.data).hexdigest()
    require(sha == row['sha256'], 'Exact audited retail SHA-256 mismatch')
    evidence = Evidence(image)
    relocations = relocation_spans(image)
    for guard in row['guards']:
        require(fnv(evidence.read(guard['rva'], guard['length'])) == int(guard['fnv64'], 16), 'Code guard mismatch: ' + guard['role'])
        require(not any(at < guard['rva'] + guard['length'] and at + size > guard['rva'] for at, size in relocations),
                'ASLR relocation overlaps guarded instructions')
    verify_semantics(evidence, row)
    verify_clock(evidence, row)
    mutations = self_tests(evidence, row) if self_test else 0
    return dict(version=row['version'], timestamp=hex(image.timestamp), imageSize=hex(image.size), sha256=sha,
                status='passed', guards=len(row['guards']), semantics='passed', clock='passed',
                relocationOverlaps=0, rejectedMutations=mutations, gameplayTested=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executables', nargs='+', type=Path)
    parser.add_argument('--self-test', action='store_true')
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    configured = configured_profiles()
    results = []
    for index, path in enumerate(args.executables):
        try:
            result = verify(path, configured, args.self_test)
            print(f"PASS {result['version']}: {result['guards']} guards, {result['rejectedMutations']} rejected mutations; offline only", flush=True)
        except (OSError, ValueError, struct.error, UnicodeError) as error:
            # Never echo source paths through an OSError or PE-reader exception.
            reason = str(error) if type(error) is ValueError else type(error).__name__
            result = dict(inputIndex=index, status='failed', reason=reason)
            print(f'FAIL input {index}: audit rejected ({reason})', flush=True)
        results.append(result)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(dict(scope='Offline files read only; not gameplay acceptance.', results=results), indent=2) + '\n', encoding='utf-8')
    return int(any(result['status'] != 'passed' for result in results))


if __name__ == '__main__':
    raise SystemExit(main())
