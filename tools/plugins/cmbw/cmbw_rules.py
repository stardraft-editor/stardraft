#!/usr/bin/env python3
"""The rules that StarDraft has from the Cosmonarchy BW plugin's code (Cosmonarchy-GPTP), other than the trigger comment commands.

1. Makes src/mods/cmbw_rules.inc: the player colors' names, the units with no height advantage, and the units' ready sounds.
2. Looks for changes in the code that StarDraft follows by hand (WATCHED, and each trigger comment command): a change is a line
   "changed: ...", until --accept writes the new state to gptp_watch.json (after StarDraft follows the change, or needs none).

usage: python -I tools/plugins/cmbw/cmbw_rules.py <Cosmonarchy-GPTP checkout> [--accept]
"""
import hashlib
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', '..', 'src', 'mods', 'cmbw_rules.inc')
WATCH = os.path.join(HERE, 'gptp_watch.json')

# What it is, the plugin's file, its function or variable ('': the whole file), StarDraft's code for it.
WATCHED = [
    ('the height of a tile', 'BW/extender/TileHeight_extender.cpp', 'init_weapon_tile_heights', 'cmbw.cpp tileHeight'),
    ('the range from height', 'BW/api.cpp', 'get_cliff_advantage', 'cmbw.cpp unitRanges, cliffRange'),
    ('which units get range from height', 'BW/api.cpp', 'can_use_cliff_advantage', 'cmbw.cpp unitRanges'),
    ('the ready sounds', 'CM/cm_ids.cpp', 'get_unit_ready_sound', 'cmbw.cpp unitReadySound'),
    ('how a comment is read', 'systems/triggers/trigger_eval.h', '', 'cmbw.cpp crigCommentProblems'),
    ('how values are read', 'systems/triggers/trigger_parser.cpp', '', 'cmbw.cpp parseCrigLine, crigValueProblem'),
    ('how values are read (numbers)', 'systems/triggers/trigger_parser.h', '', 'cmbw.cpp crigInteger, CrigExpression'),
    ('texts and calculations', 'systems/triggers/trigger_vars.cpp', 'apply_binary_operator', 'cmbw.cpp CrigExpression'),
    ('how units are counted and changed', 'systems/triggers/triggers.cpp', 'update_unit_stat', 'cmbw.cpp crigValueProblem (amount)'),
    ('the comparison of units', 'systems/triggers/triggers.cpp', 'count_units_matching_quota', 'cmbw.cpp crigValueProblem (amountquota)'),
    ('hit points, shields and energy of units', 'systems/triggers/triggers.cpp', 'set_vital_stat', 'cmbw_table_edit.cpp tableEditsText'),
    ('format', 'systems/triggers/trigger_format.cpp', '', 'cmbw.cpp crigFormatProblem'),
    ('table_edit', 'systems/triggers/table_edit.h', '', 'cmbw_table_edit.cpp'),
    ('recolor', 'systems/triggers/trigger_recolor.cpp', '', 'cmbw_recolor.cpp'),
    ('the curves of a recolor', 'math/interpolation.h', '', 'cmbw_recolor.cpp'),
]


def code(root, path):
    text = open(os.path.join(root, path), encoding='utf-8', errors='replace').read()
    return re.sub(r'//[^\n]*|/\*.*?\*/', '', text, flags=re.S)


def body(text, name, path):
    """The text of a function's definition: from its name to its last brace."""
    for m in re.finditer(r'\b' + re.escape(name) + r'\([^;{}]*\)[^;{}]*\{', text):
        depth, i = 1, m.end()
        while i < len(text) and depth:
            depth += {'{': 1, '}': -1}.get(text[i], 0)
            i += 1
        return text[m.start():i]
    raise SystemExit('%s has no %s now: cmbw_rules.py' % (path, name))


def digest(text):
    return hashlib.sha256(''.join(text.split()).encode('utf-8')).hexdigest()[:16]


def enum(text, name, path):
    """An enum's values by name."""
    m = re.search(r'enum\s+(?:class\s+)?' + name + r'\b[^{;]*\{(.*?)\}', text, re.S)
    if not m:
        raise SystemExit('%s has no enum %s now: cmbw_rules.py' % (path, name))
    out, value = {}, -1
    for part in m.group(1).split(','):
        ident, _, given = (x.strip() for x in part.partition('='))
        if ident:
            value = value + 1 if not given else out[given.split('::')[-1]] if given.split('::')[-1] in out else int(given, 0)
            out[ident] = value
    return out


def make_rules(root):
    units = enum(code(root, 'BW/enumerations/UnitId.h'), 'Enum', 'UnitId.h')
    sounds = enum(code(root, 'BW/enumerations/SoundId.h'), 'SoundId', 'SoundId.h')
    colors = re.search(r'player_color_names\[[^=]*=\s*\{(.*?)\};', code(root, 'BW/enumerations.h'), re.S)
    names = re.findall(r'"([^"]*)"', colors.group(1)) if colors else []
    cliff = body(code(root, 'BW/api.cpp'), 'can_use_cliff_advantage', 'BW/api.cpp')
    none = sorted({units[u] for u in re.findall(r'case\s+UnitId::(\w+)', cliff)})
    ready = []
    ids = code(root, 'CM/cm_ids.cpp')
    for cases, first, last in re.findall(r'((?:case\s+UnitId::\w+:\s*)+)\{?\s*ready_sound\s*=\s*helper::get_random_unit_response\(SoundId::(\w+),\s*SoundId::(\w+)\)',
                                         body(ids, 'get_unit_ready_sound', 'cm_ids.cpp')):
        ready += [(units[u], sounds[first], sounds[last]) for u in re.findall(r'UnitId::(\w+)', cases)]
    ready.sort()
    cases = len(re.findall(r'case\s+UnitId::', body(ids, 'get_unit_ready_sound', 'cm_ids.cpp')))
    if len(names) < 100 or not none or len(ready) != cases or any(a > b for _, a, b in ready):
        raise SystemExit('the plugin has its rules in a new form (%d colors, %d units with no height, %d of %d ready sounds): cmbw_rules.py' %
                         (len(names), len(none), len(ready), cases))

    def rows(items):
        lines, line = [], '   '
        for it in items:
            if len(line) + len(it) + 2 > 130:
                lines.append(line)
                line = '   '
            line += ' ' + it + ','
        return '\n'.join(lines + [line]) + '\n'
    text = ('// Generated by tools/plugins/cmbw/cmbw_rules.py from Cosmonarchy-GPTP (do not edit by hand).\n'
            '// The player colors\' names (BW/enumerations.h, player_color_names).\nconst char* const kColorNames[] = {\n' +
            rows('"%s"' % n for n in names) +
            '};\n// The units that get no range from height (BW/api.cpp, can_use_cliff_advantage).\nconstexpr uint16_t kNoCliffRange[] = {\n' +
            rows(str(n) for n in none) +
            '};\n// The units that say one of the sounds `first` to `last` when they are ready (CM/cm_ids.cpp, get_unit_ready_sound).\n'
            'constexpr ReadyRange kReadyRanges[] = {\n' + rows('{%d, %d, %d}' % r for r in ready) + '};\n').encode('utf-8')
    old = open(OUT, 'rb').read() if os.path.isfile(OUT) else b''
    if old.replace(b'\r\n', b'\n') == text:
        print('  %d colors, %d units with no range from height, %d ready sounds: no changes' % (len(names), len(none), len(ready)))
        return
    with open(OUT, 'wb') as f:
        f.write(text.replace(b'\n', b'\r\n') if b'\r\n' in old else text)
    print('  new cmbw_rules.inc: %d colors, %d units with no range from height, %d ready sounds' % (len(names), len(none), len(ready)))


def state(root):
    out = {}
    for what, path, name, ours in WATCHED:
        text = code(root, path)
        out['%s (%s%s; here: %s)' % (what, path, ', ' + name if name else '', ours)] = digest(body(text, name, path) if name else text)
    src = code(root, 'systems/triggers/triggers.cpp')
    found = list(re.finditer(r'\.add_(getter|condition|local_action|action|flag)\(\s*(?:aliases\(\s*)?"([^"]+)"', src))
    for at, m in enumerate(found):
        text = src[m.start():found[at + 1].start() if at + 1 < len(found) else len(src)]
        out['the command %s%s (systems/triggers/triggers.cpp; here: its help in cmbw_crig_docs.inc)' % ({'condition': 'condition ', 'getter': 'getter '}.get(m.group(1), ''), m.group(2))] = digest(text)
    return out


def main():
    root = sys.argv[1]
    make_rules(root)
    commit = subprocess.run(['git', '-C', root, 'log', '-1', '--format=%h'], capture_output=True, text=True, check=True).stdout.strip()
    now = state(root)
    if '--accept' in sys.argv[2:]:
        with open(WATCH, 'w', encoding='utf-8', newline='\n') as f:
            json.dump({'commit': commit, 'code': now}, f, indent=1, sort_keys=True)
            f.write('\n')
        print('  accepted: the code of', commit)
        return
    old = json.load(open(WATCH, encoding='utf-8'))
    # (a new or a removed command: the table of commands tells it)
    changed = [k for k in sorted(now) if old['code'].get(k, now[k]) != now[k]]
    for k in changed:
        print('  changed: ' + k)
    if changed:
        print('  compare: git diff %s origin/development, in a full clone; then cmbw_rules.py <checkout> --accept' % old['commit'])
    else:
        print('  the code that StarDraft follows by hand: no changes since', old['commit'])


if __name__ == '__main__':
    main()
