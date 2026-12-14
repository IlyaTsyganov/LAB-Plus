"""Audit player module declarations under extracted 1.1 global resources.

Read only the base and patch1 text declarations, optionally matching observed
itemDecl/primaryMod/secondaryMod triples from a viewer log. These links do
not establish ownership, activation order or which variant will be selected.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import re


TOKENS = re.compile(r'"(?:\\.|[^"\\])*"|//[^\n]*|/\*.*?\*/|[{}=;]|[^\s{}=;"]+', re.S)
SELECTORS = {'WEAPON_MOD_SELECT_1', 'WEAPON_MOD_SELECT_2'}
MODE = {'WEAPONFIREMODE_PRIMARY': 'primary', 'WEAPONFIREMODE_SECONDARY': 'secondary'}


def parse(text):
    """Read the extracted key/value, block and indexed-array syntax."""
    tokens = iter(t for t in TOKENS.findall(text) if not t.startswith(('//', '/*')))

    def block():
        out = {}
        for key in tokens:
            if key == '}':
                return out
            if key == ';':
                continue
            if key in out or next(tokens, None) != '=':
                raise ValueError(f'bad or duplicate field {key}')
            token = next(tokens, None)
            if token == '{':
                out[key] = block()
            elif token is not None and token not in ('}', ';', '=') and next(tokens, None) == ';':
                out[key] = token.strip('"')
            else:
                raise ValueError(f'bad scalar {key}')
        raise ValueError('unterminated block')

    if next(tokens, None) != '{':
        raise ValueError('missing declaration')
    result = block()
    if next(tokens, None) is not None:
        raise ValueError('trailing tokens')
    return result


def merge(parent, child):
    out = parent.copy()
    for key, value in child.items():
        out[key] = merge(out[key], value) if isinstance(out.get(key), dict) and isinstance(value, dict) else value
    # Do not let a grandchild recover stale elements after a shorter array.
    if 'num' in child and str(child['num']).isdigit():
        for key in list(out):
            match = re.fullmatch(r'item\[(\d+)\]', key)
            if match and int(match[1]) >= int(child['num']):
                del out[key]
    return out


def array(obj, key):
    if key not in obj:
        return []
    value = obj[key]
    if not isinstance(value, dict) or not str(value.get('num', '')).isdigit():
        raise ValueError(f'invalid {key}.num')
    size = int(value['num'])
    if size > len(value) or any(f'item[{i}]' not in value for i in range(size)):
        raise ValueError(f'incomplete array {key}')
    return [value[f'item[{i}]'] for i in range(size)]


class Resources:
    def __init__(self, root):
        self.layers = [root / name / 'generated/decls' for name in ('gameresources', 'gameresources_patch1')]
        self.cache = {}
        self.patch = set()

    def names(self, category, prefix):
        return sorted({path.relative_to(layer / category).with_suffix('').as_posix()
                       for layer in self.layers for path in (layer / category / prefix).rglob('*.decl')})

    def read(self, category, ref, parents=()):
        if not isinstance(ref, str) or not re.fullmatch(r'[\w.-]+(?:/[\w.-]+)*', ref) or '..' in ref:
            raise ValueError(f'bad {category} reference')
        if ref in parents:
            raise ValueError(f'inheritance cycle at {ref}')
        key = category, ref
        if key not in self.cache:
            path = Path(category) / (ref + '.decl')
            layer = self.layers[0]
            if (self.layers[1] / path).is_file():
                layer = self.layers[1]
                self.patch.add(ref)
            try:
                decl = parse((layer / path).read_text(encoding='utf-8-sig'))
                base = self.read(category, decl['inherit'], parents + (ref,)) if decl.get('inherit') else {}
                if not isinstance(decl.get('edit'), dict):
                    raise ValueError('missing edit block')
                self.cache[key] = merge(base, decl['edit'])
            except (OSError, ValueError, KeyError, RecursionError) as error:
                raise ValueError(f'{ref}: {error}') from error
        return self.cache[key]


def family_links(resources, family, item, opposite):
    base = family['base']
    base_perk = resources.read('perks', base)
    if base_perk.get('disablePerkWhenActivated') != opposite:
        raise ValueError(f'{base} does not disable the other base')
    perks = [('base', base)] + [('upgrade', p) for p in array(family, 'upgrades')]
    if family.get('mastery'):
        perks.append(('mastery', family['mastery']))
    links = []
    for origin, perk in perks:
        decl = resources.read('perks', perk)
        if decl.get('item') != item:
            raise ValueError(f'{perk} has a different or missing item')
        upgrades = array(decl, 'upgrades')
        if not upgrades:
            raise ValueError(f'{perk} lacks upgrade references')
        for name in upgrades:
            upgrade = resources.read('upgrade', name)
            for mod in array(upgrade, 'modifiersWeapon'):
                if mod.get('type') != 'WMT_WEAPON_DECL_WEAPON':
                    continue
                target = mod['data']['valueDecl']
                resources.read('weapon', target)
                # Omitted mode in both places is unresolved even if observed in a log.
                mode = mod.get('fireMode', upgrade.get('fireMode'))
                links.append(dict(origin=origin, perk=perk, upgrade=name, target=target,
                                  mode=MODE.get(mode, 'unknown'), rawMode=mode))
    if not any(link['origin'] == 'base' for link in links):
        raise ValueError(f'{base} lacks a base declaration override')
    return dict(base=base, selector=family['weaponModSelect'], disables=opposite, perks=len(perks),
                links=links, **{mode: sorted({a['target'] for a in links if a['mode'] == mode})
                                for mode in ('primary', 'secondary', 'unknown')})


def targets(family):
    return set(family['primary'] + family['secondary'] + family['unknown'])


def transitions(families):
    """Enumerate both directions. Each variant is a candidate, not an owned perk."""
    rows = []
    for source, dest in (families, families[::-1]):
        shared = targets(source) & targets(dest)
        rows.append(dict(source=source['base'], destination=dest['base'],
                         ambiguousFamily=bool(shared), shared=sorted(shared),
                         multipleTargets=any(len(dest[mode]) > 1 for mode in ('primary', 'secondary', 'unknown')),
                         secondaryOnlyInsufficient=not (source['secondary'] and dest['secondary']),
                         unknownMode=bool(source['unknown'] or dest['unknown'])))
    return rows


def match(families, primary, secondary):
    """Require all populated slots to agree on a single family."""
    populated = [(mode, name) for mode, name in [('primary', primary), ('secondary', secondary)] if name != '-']
    candidates = [f for f in families if populated and all(name in f[mode] or name in f['unknown']
                                                          for mode, name in populated)]
    return dict(bases=[f['base'] for f in candidates], ambiguous=len(candidates) > 1,
                unmatched=not candidates,
                unknownMode=any(name in f['unknown'] for f in candidates for _, name in populated))


def observations(log, weapons):
    pattern = re.compile(r'\bitemDecl=(weapon/player/[\w./-]+) primaryMod=([\w./-]+) secondaryMod=([\w./-]+)(?=\s|$)')
    with log.open(encoding='utf-8-sig', errors='replace') as stream:
        counts = Counter(triple for line in stream if 'State audit ' in line for triple in pattern.findall(line))
    rows = []
    for (item, primary, secondary), count in sorted(counts.items()):
        families = weapons.get(item, {}).get('families', [])
        rows.append(dict(item=item, primary=primary, secondary=secondary, count=count,
                         **match(families, primary, secondary)))
    return rows


def observed_pairs(rows):
    # The log records observations, not proof of a successful transition.
    return [dict(item=a['item'], source=[a['primary'], a['secondary']],
                 destination=[b['primary'], b['secondary']], unknownMode=a['unknownMode'] or b['unknownMode'],
                 ambiguous=a['ambiguous'] or b['ambiguous'], unmatched=a['unmatched'] or b['unmatched'],
                 differentFamilies=bool(a['bases'] and b['bases'] and set(a['bases']).isdisjoint(b['bases'])))
            for a in rows for b in rows if a['item'] == b['item'] and a != b]


def audit(root, log, summary):
    resources = Resources(root)
    errors, skipped, weapons = [], {}, {}
    for layer in resources.layers:
        if not layer.is_dir():
            errors.append(f'missing layer {layer.parent.parent.name}')
    groups = set(resources.names('perkgroups', 'perkgroups/weapons'))
    items = resources.names('weapon', 'weapon/player')
    if not groups or not items:
        errors.append('missing player weapon or perk group declarations')
    for item in items:
        try:
            groups.update(g for g in array(resources.read('weapon', item), 'perkGroups')
                          if g.startswith('perkgroups/weapons/'))
        except (ValueError, AttributeError) as error:
            errors.append(f'{item}: {error}')
    for group in sorted(groups):
        try:
            families = array(resources.read('perkgroups', group), 'perkFamilies')
            selectors = {f.get('weaponModSelect') for f in families}
            if len(families) != 2 or selectors != SELECTORS:
                skipped[group] = dict(count=len(families), selectors=[f.get('weaponModSelect') for f in families])
                if any(selectors):
                    errors.append(f'{group}: incomplete or duplicate selectors')
                continue
            bases = [f['base'] for f in families]
            if bases[0] == bases[1]:
                raise ValueError('duplicate base perk')
            item = resources.read('perks', bases[0])['item']
            decl = resources.read('weapon', item)
            if item not in items or array(decl, 'perkGroups') != [group] or decl.get('noPerkSwitcher', 'false') != 'false':
                raise ValueError('invalid owner, groups or disabled switcher')
            links = [family_links(resources, f, item, bases[1 - i]) for i, f in enumerate(families)]
            weapons[item] = dict(group=group, families=links, transitions=transitions(links))
        except (KeyError, TypeError, AttributeError, ValueError) as error:
            errors.append(f'{group}: {error}')
    if not weapons:
        errors.append('no two-selector player groups verified')
    families = [f for w in weapons.values() for f in w['families']]
    directions = [t for w in weapons.values() for t in w['transitions']]
    rows = observations(log, weapons) if log else []
    pairs = observed_pairs(rows)
    counts = dict(playerDecls=len(items), groups=len(groups), skipped=len(skipped), owners=len(weapons),
                  families=len(families), perks=sum(f['perks'] for f in families),
                  overridesByOrigin=Counter(link['origin'] for f in families for link in f['links']),
                  overridesByMode=Counter(link['mode'] for f in families for link in f['links']),
                  directions=len(directions), ambiguousFamily=sum(t['ambiguousFamily'] for t in directions),
                  multipleTargets=sum(t['multipleTargets'] for t in directions),
                  secondaryOnlyInsufficient=sum(t['secondaryOnlyInsufficient'] for t in directions),
                  observations=sum(a['count'] for a in rows), observedTriples=len(rows), observedDirections=len(pairs),
                  observedAmbiguous=sum(p['ambiguous'] for p in pairs),
                  observedUnmatched=sum(p['unmatched'] for p in pairs),
                  observedModeUnspecified=sum(p['unknownMode'] for p in pairs))
    if summary:
        weapons = {item: [{key: f[key] for key in ('base', 'primary', 'secondary', 'unknown')}
                          for f in w['families']] for item, w in weapons.items()}
    return dict(counts=counts, errors=errors, patch1=sorted(resources.patch), skipped=skipped, weapons=weapons,
                observed=rows, observedPairs=pairs, scope='global decls only; observed pairs are candidates, not switches')


def self_test():
    from unittest.mock import patch

    # Synthetic text only. Simulate inherited sparse edits and a patch override.
    files = {
        'gameresources/generated/decls/test/parent.decl':
            '{ edit = { arr = { num = 2; item[0] = { x = 1; y = 2; } item[1] = "a"; } } }',
        'gameresources/generated/decls/test/child.decl': '{ edit = {} }',
        'gameresources_patch1/generated/decls/test/child.decl':
            '{ inherit = "parent"; edit = { arr = { num = 1; item[0] = { y = 3; } } } }',
        'gameresources/generated/decls/test/cycle.decl': '{ inherit = "cycle"; edit = {} }',
    }

    def read(path, encoding):
        if path.as_posix() not in files:
            raise FileNotFoundError
        return files[path.as_posix()]

    with patch.object(Path, 'read_text', read), patch.object(Path, 'is_file', lambda p: p.as_posix() in files):
        r = Resources(Path('.'))
        if array(r.read('test', 'child'), 'arr') != [{'x': '1', 'y': '3'}]:
            raise ValueError('bad inherited override')
        for action in (lambda: r.read('test', 'cycle'), lambda: r.read('test', 'missing'),
                       lambda: array({'list': {'num': '1'}}, 'list'), lambda: parse('{ x = {')):
            try:
                action()
            except ValueError:
                continue
            raise ValueError('incomplete or cyclic data accepted')

    a = dict(base='a', primary=['p'], secondary=['s'], unknown=[])
    b = dict(base='b', primary=[], secondary=['m', 'v'], unknown=[])
    c = dict(base='c', primary=[], secondary=[], unknown=['s'])
    checks = [
        match([a, b], 'p', 's')['bases'] == ['a'],
        match([a, b], '-', 'v')['bases'] == ['b'],
        match([a, b], 'p', 'm')['unmatched'],
        match([a, b], '-', '-')['unmatched'],
        match([a, c], '-', 's')['ambiguous'],
        match([a, c], 's', '-')['unknownMode'],
        all(t['ambiguousFamily'] for t in transitions([a, c])),
        [t['multipleTargets'] for t in transitions([a, b])] == [True, False],
    ]
    if not all(checks):
        raise ValueError('unexpected module match')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', nargs='?', type=Path, help='extracted 1.1_all_files directory')
    parser.add_argument('--log', type=Path, help='read local State audit observations')
    parser.add_argument('--summary', action='store_true', help='omit per-upgrade provenance and transition details')
    parser.add_argument('--self-test', action='store_true', help='run synthetic checks before the optional audit')
    args = parser.parse_args()
    if not args.root and (not args.self_test or args.log):
        parser.error('specify an extracted resource directory')
    try:
        if args.self_test:
            self_test()
        report = audit(args.root, args.log, args.summary) if args.root else {}
        if args.self_test:
            report['selfTest'] = 'passed'
        print(json.dumps(report, indent=2))
        if report.get('errors'):
            raise SystemExit(1)
    except (OSError, ValueError) as error:
        parser.error(str(error))
