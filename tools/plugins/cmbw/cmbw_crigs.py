#!/usr/bin/env python3
"""Makes src/mods/cmbw_crigs.inc: the Cosmonarchy BW trigger comment commands (CRIGs) and their arguments, for the
classic triggers' CRIG editor; and src/mods/cmbw_crig_words.inc: the words that each enum argument takes (the plugin's
enums: their names as written or in snake_case, any case; the list shows the snake_case names).

The mod's plugin reads each trigger's Comment as script lines; its commands and their argument types are the table in
Cosmonarchy-GPTP's systems/triggers/triggers.cpp (https://gitlab.com/the-no-frauds-club/tools/Cosmonarchy-GPTP).
This script reads that table:  .add_condition("kills", [](Area area, PlayerBitset source_players, ...) ...

usage: python tools/plugins/cmbw/cmbw_crigs.py <Cosmonarchy-GPTP checkout>
"""
import os
import re
import sys

# The plugin's argument types as the editor's kinds.
KINDS = {
    'Area': 'area', 'Location*': 'area',
    'PlayerBitset': 'players', 'PlayablePlayer': 'player', 'PlayerOrNeutral': 'player',
    'UnitIdBitset': 'units', 'UnitId::Enum': 'unit',
    'Quota': 'quota', 'CountQuota': 'quota', 'AmountQuota': 'quota', 'TimeQuota': 'timequota', 'VarQuota': 'quota',
    'TimerQuota': 'timequota',  # (an operator and a time; a $variable is seconds)
    'EqualityQuota': 'equality', 'EqualityQuota': 'equality',
    'Ticks': 'time', 'Seconds': 'seconds',
    's32': 'number', 'u32': 'number', 'int': 'number', 'f32': 'decimal', 'fp64': 'decimal', 'b32': 'bool', 'bool': 'bool',
    'std::string_view': 'text', 'std::string': 'text', 'Identifier': 'name',
    'v2u16': 'position',
    'VarValue': 'value',  # (a number, a quoted text, a $variable, or an expression of them: the rest of the line)
    'TimerValue': 'timevalue',  # (a time, a $variable, or "random" and two times: the rest of the line)
}
REST = ('value', 'timevalue', 'values', 'amount', 'amountquota')  # (these kinds take the rest of the line)


def params_of(sig):
    out, depth, cur = [], 0, ''
    for ch in sig:
        if ch in '<(':
            depth += 1
        elif ch in '>)':
            depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


# Types that the plugin reads with a reader of their own, not as enum names (trigger_eval.h's Parameter<...>).
SYMBOLS = {
    # (Parser::get_stat_operator: one of these, or none for set)
    'StatOperator': ['=', '+=', '-=', '*=', '/=', '|=', '&=', '^=', '!'],
}


def snake(name):
    # (the plugin's enum_name_to_snake_case, utils/enum.cpp)
    out = ''
    for i, ch in enumerate(name):
        prev_lower = i > 0 and name[i - 1].islower()
        next_lower = i + 1 < len(name) and name[i + 1].islower()
        if ch.isupper() and (prev_lower or (i > 0 and next_lower)):
            out += '_'
        out += ch.lower()
    return out


def enum_sources(root):
    texts = []
    for folder, _, files in os.walk(root):
        if os.sep + '.git' in folder:
            continue
        for f in files:
            if f.endswith(('.h', '.hpp', '.cpp')):
                try:
                    texts.append(open(os.path.join(folder, f), encoding='utf-8', errors='replace').read())
                except OSError:
                    pass
    return texts


def enum_values(texts, cpp_type):
    """The enumerators of an enum type (`Name`, `Name::Enum`, `Any<Name::Enum>`), [] when none is found."""
    t = cpp_type
    if t.startswith('Any<') and t.endswith('>'):
        t = t[4:-1]
    if t.endswith('::Enum'):
        pat = re.compile(r'namespace\s+' + re.escape(t[:-6]) + r'\s*\{[^{}]*?enum\s+Enum\b[^{;]*\{(.*?)\}', re.S)
    else:
        pat = re.compile(r'enum\s+(?:class\s+)?' + re.escape(t) + r'\b[^{;]*\{(.*?)\}', re.S)
    for text in texts:
        m = pat.search(text)
        if not m:
            continue
        body = re.sub(r'//[^\n]*|/\*.*?\*/', '', m.group(1), flags=re.S)
        names = []
        for part in body.split(','):
            ident, eq, value = part.partition('=')
            ident, value = ident.strip(), value.strip()
            # (an alias of another name, "None = Invalid": out of the range that the plugin reads names from)
            if eq and re.fullmatch(r'[A-Za-z_][A-Za-z0-9_:]*', value):
                continue
            if re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*', ident):
                names.append(ident)
        return names
    return []


def subcommand_args(body):
    """The operations of a command that is `name operation value` (var, timer), and its value's kind; None for another one."""
    subs = re.findall(r'Subcommand\{"([^"]+)",\s*\[[^\]]*\]\s*(?:\(([^)]*)\))?', body)
    kinds = {KINDS[t] for _, sig in subs for t in re.findall(r'\b(VarValue|TimerValue)\b', sig)}
    if len(kinds) != 1:
        return None
    # (an operation takes a value when it ends with "=": cmbw.cpp's crigArgShown)
    for name, sig in subs:
        if name.endswith('=') != bool(re.search(r'\b(VarValue|TimerValue)\b', sig)):
            raise SystemExit('the operation %s takes its value in a new way: cmbw_crigs.py, crigArgShown' % name)
    return [n for n, _ in subs], kinds.pop()


def main():
    src = open(os.path.join(sys.argv[1], 'systems', 'triggers', 'triggers.cpp'), encoding='utf-8').read()
    texts = enum_sources(sys.argv[1])
    rows, words = [], []
    # The getters ("[player_minerals 1]", in a calculation): what each takes, a player or the unit that the command works on.
    for m in re.finditer(r'\.add_getter\("([^"]+)",(.*?)(?=\n    \.add_|\n    // ---)', src, re.S):
        reads = re.findall(r'\bcontext\.(\w+)\(', m.group(2))
        if any(r not in ('get_unit', 'get_player') for r in reads):
            raise SystemExit('the getter %s reads its values in a new way: cmbw_crigs.py, cmbw.cpp CrigExpression' % m.group(1))
        rows.append(('getter', m.group(1), [('unit' if r == 'get_unit' else 'player', r[4:], False) for r in reads], False))
    found = list(re.finditer(r'\.add_(condition|local_action|action|flag)\(\s*(aliases\(([^)]*)\)|"([^"]+)")\s*,\s*\[\]\s*\(([^)]*)\)', src))
    for at, m in enumerate(found):
        body = src[m.end():found[at + 1].start() if at + 1 < len(found) else len(src)]
        kind, names = m.group(1), ([n.strip().strip('"') for n in m.group(3).split(',')] if m.group(3) else [m.group(4)])
        # (the command reads more of its line itself: a condition, a subcommand, a table's change)
        free = bool(re.search(r'ctx\.evaluate_condition\(|ctx\.subcommands\(|TableEditor\(ctx\.', body))
        args = []
        for p in params_of(m.group(5)):
            if not p:
                continue
            t, _, name = p.rpartition(' ')
            t = t.strip()
            if t == 'Context&':
                continue
            opt = t.startswith('std::optional<')
            if opt:
                t = t[len('std::optional<'):-1]
            if t == 'Designator':
                pre = '' if name in ('designator',) else name.replace('designator_', '') + ' '
                args += [('area', pre + 'area', opt), ('players', pre + 'players', opt), ('units', pre + 'unit_ids', opt)]
                continue
            k = KINDS.get(t, 'word')  # (an enum or a set the plugin names: typed as a word)
            if t.startswith('Any<'):
                k = 'word'
            if k == 'word' and t in SYMBOLS:
                words.append((names[0] + '.' + name, t, SYMBOLS[t]))
            elif k == 'word':
                values = enum_values(texts, t)
                if 0 < len(values) <= 300:  # (a long one, the sounds: no list)
                    # (not the enums' end marks: count, max, invalid)
                    words.append((names[0] + '.' + name, t, [snake(v) for v in values if snake(v) not in ('count', 'max', 'invalid')]))
            args.append((k, name, opt))
        if (ops := subcommand_args(body)) is not None:
            args += [('word', 'operation', False), (ops[1], 'value', False)]
            words.append((names[0] + '.operation', 'operation', ops[0]))
        elif 'count_units_matching_quota(' in body:  # (a comparison and a calculation, for each unit)
            args.append(('amountquota', 'quota', False))
        elif 'update_unit_stat(' in body:  # (the calculation of the new value, for each unit)
            args.append(('amount', 'amount', False))
            words[-1] = (words[-1][0], words[-1][1], ['=', '+=', '-=', '*=', '/='])
        elif 'get_formatted_text()' in body:
            args += [('text', 'pattern', False), ('values', 'values', True)]
        if any(k in REST for k, _, _ in args):
            free = False
        rows.append((kind, '|'.join(names), args, free))
    # Commands of the mod's released plugin that its trigger table no longer has. run_aiscript <script ID> <player>
    # <area>: runs a script of the map's scripts\mapscript.bin (the mod's older comment parser, branch feat/mapscripts);
    # its player is the game's number (Player 1 is 0).
    if not any('run_aiscript' in r[1].split('|') for r in rows):
        rows.append(('action', 'run_aiscript', [('text', 'script_id', False), ('number', 'player', False), ('area', 'area', False)], False))
    out = os.path.join(os.path.dirname(__file__), '..', '..', '..', 'src', 'mods', 'cmbw_crigs.inc')
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('// Generated by tools/plugins/cmbw/cmbw_crigs.py from Cosmonarchy-GPTP systems/triggers/triggers.cpp (do not edit by hand).\n')
        f.write('// kind (condition, action, local action; getter: a value of the game), names ("|" between aliases), arguments ("kind name", "?" optional), reads more\n')
        for kind, names, args, free in rows:
            a = ','.join(k + ('?' if o else '') + ' ' + n for k, n, o in args)
            f.write('{"%s", "%s", "%s", %s},\n' % (kind, names, a, 'true' if free else 'false'))
    print('wrote', os.path.normpath(out), sum(r[0] != 'getter' for r in rows), 'commands')
    out = os.path.join(os.path.dirname(__file__), '..', '..', '..', 'src', 'mods', 'cmbw_crig_words.inc')
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('// Generated by tools/plugins/cmbw/cmbw_crigs.py from Cosmonarchy-GPTP\'s enums (do not edit by hand).\n')
        f.write('// "command.argument", the plugin\'s type, its words (a space between them; snake_case: the plugin also takes the names as\n')
        f.write('// written, any case, and their numbers)\n')
        for key, t, vals in words:
            f.write('{"%s", "%s", "%s"},\n' % (key, t, ' '.join(vals)))
    print('wrote', os.path.normpath(out), len(words), 'arguments with words')


if __name__ == '__main__':
    main()
