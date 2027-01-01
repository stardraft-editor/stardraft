"""Searches the game's animation scripts (iscript.bin) and writes src/data/unit_looks.inc (docs/dev/research-eud-techniques.md).

    game_file <install> get scripts\\iscript.bin iscript.bin        (tools/probes/game_file.cpp)
    python -I tools/gen_unit_looks.py iscript.bin src/data/unit_looks.inc
    python -I tools/gen_unit_looks.py iscript.bin --report           every script and animation, as text
    python -I tools/gen_unit_looks.py iscript.bin --report 193       one script

An order can play any animation number from 0 to 255. Numbers past a script's list read on into the file, as the game does. The
search follows each of them from wait to wait, and keeps what a unit can play with no harm: no command that ends its picture,
shoots, moves, makes other pictures or needs a target, no sound, and no chance.
"""
import collections
import sys

NAMES = """playfram playframtile sethorpos setvertpos setpos wait waitrand goto imgol imgul imgolorig switchul __0c imgoluselo imguluselo
sprol highsprol lowsprul uflunstable spruluselo sprul sproluselo end setflipstate playsnd playsndrand playsndbtwn domissiledmg attackmelee
followmaingraphic randcondjmp turnccwise turncwise turn1cwise turnrand setspawnframe sigorder attackwith attack castspell useweapon move
gotorepeatattk engframe engset __2d nobrkcodestart nobrkcodeend ignorerest attkshiftproj tmprmgraphicstart tmprmgraphicend setfldirect call
return setflspeed creategasoverlays pwrupcondjmp trgtrangecondjmp trgtarccondjmp curdirectcondjmp imgulnextid __3e liftoffcondjmp warpoverlay
orderdone grdsprol __43 dogrddamage""".split()
# H: two bytes, L: a place in the file, b and B: a byte with and without a sign, *: a count and that many H.
ARGS = """H H b b bb B BB L Hbb Hbb H H - Hbb Hbb Hbb Hbb Hbb H Hbb Hbb HB - B H * HH - * - BL B B - B B B B - - B B - B B - - - - B - - B L - H
B L HL HHL HHL bb - L H B Hbb - -""".split()
assert len(NAMES) == len(ARGS) == 0x45
SIZE = {"H": 2, "L": 2, "b": 1, "B": 1}
STOPS = {"end", "domissiledmg"}  # the picture ends; a unit is no bullet
SOUNDS = {"playsnd", "playsndrand", "playsndbtwn"}
HARMLESS = {"playfram", "playframtile", "wait", "waitrand", "goto", "call", "return", "randcondjmp", "warpoverlay", "nobrkcodestart",
            "nobrkcodeend", "__2d", "followmaingraphic", "sethorpos", "setvertpos", "setpos", "setflipstate", "sigorder"}
TILE = 100000  # a frame of playframtile: the tileset's number is added to it

# From the start of an animation: what shows from tick `at`, for `ticks`. None: as before the animation.
Step = collections.namedtuple("Step", "at ticks frame number moved events chance")


class Scripts:
    def __init__(self, data):
        self.d, self.at = data, {}
        t = self.u16(0)
        while self.u16(t) != 0xFFFF:
            self.at[self.u16(t)] = self.u16(t + 2)
            t += 4
        self.lines = {}

    def u16(self, a):
        return self.d[a] | self.d[a + 1] << 8

    def start(self, script, anim):
        p = self.at[script] + 8 + 2 * anim
        return self.u16(p) if p + 1 < len(self.d) else 0

    def command(self, p):
        d = self.d
        if p >= len(d) or d[p] >= 0x45:
            return None
        args, q = ARGS[d[p]].strip("-"), p + 1
        if args == "*":
            if q >= len(d):
                return None
            args, q = "H" * d[q], q + 1
        values = []
        for c in args:
            if q + SIZE[c] > len(d):
                return None
            v = self.u16(q) if SIZE[c] == 2 else d[q]
            values.append(v - 256 if c == "b" and v > 127 else v)
            q += SIZE[c]
        return NAMES[d[p]], values, q

    def tick(self, state):
        """The commands up to the next wait: (why it stops or "", ticks, the next state, events, chance)."""
        pc, back, frame, number, x, y, flip = state
        events, chance = [], False
        for _ in range(300):
            c = self.command(pc)
            if not c:
                return "no command", 0, None, events, chance
            op, v, pc = c
            if op == "playfram":
                frame = v[0]
            elif op == "playframtile":
                frame = TILE + v[0]
            elif op == "warpoverlay":
                number = v[0]
            elif op == "sethorpos":
                x = v[0]
            elif op == "setvertpos":
                y = v[0]
            elif op == "setpos":
                x, y = v
            elif op == "setflipstate":
                flip = v[0]
            elif op in ("wait", "waitrand"):
                return "", max(1, v[0]), (pc, back, frame, number, x, y, flip), events, chance or v[0] != v[-1]
            elif op == "goto":
                pc = v[0]
            elif op == "call":
                back, pc = pc, v[0]
            elif op == "return":
                if not back:
                    return "return", 0, None, events, chance
                pc = back
            elif op == "randcondjmp":
                chance = True
            elif op in STOPS:
                return op, 0, None, events, chance
            if op not in HARMLESS or op == "sigorder":
                events.append(op)
        return "never waits", 0, None, events, chance

    def line(self, script, anim, most=300):
        """The steps of an animation, and how it goes on: the step that it repeats from, or why it stops (a text)."""
        if (script, anim) in self.lines:
            return self.lines[script, anim]
        pc = self.start(script, anim)
        out, seen, at = [], {}, 0
        state = (pc, 0, None, None, 0, 0, 0)
        end = "none" if not pc else "long"
        while pc and at < most:
            if state in seen:
                end = seen[state]
                break
            seen[state] = len(out)
            why, ticks, state, events, chance = self.tick(state)
            if state is None:
                end = why
                break
            out.append(Step(at, ticks, state[2], state[3], state[4:] != (0, 0, 0), tuple(events), chance))
            at += ticks
        self.lines[script, anim] = out, end
        return out, end

    def clean(self, script, anim):
        """The steps up to the first harm, and the step that it repeats from (None: it does not go on for ever with no harm)."""
        steps, end = self.line(script, anim)
        good = []
        for s in steps:
            if s.moved or s.chance or any(e != "sigorder" for e in s.events):
                return good, None
            good.append(s)
        return good, end if isinstance(end, int) else None

    def wait_block(self, script):
        """The first animation past 1 that only waits: it holds what shows. -1: none."""
        for a in range(2, 256):
            steps, again = self.clean(script, a)
            if again is not None and all(s.frame is None and s.number is None and not s.events for s in steps):
                return a
        return -1

    def usable(self, script):
        """A unit can be made with the script (Init is safe for ever), and it can die (Death ends)."""
        steps, end = self.line(script, 0)
        init = steps and isinstance(end, (int, str)) and end in ("long",) or isinstance(end, int)
        if not init or any(s.moved or s.chance or any(e != "sigorder" for e in s.events) for s in steps):
            return False
        steps, end = self.line(script, 1)
        return end == "end" and not any(e in SOUNDS or e in ("sprol", "sprul") for s in steps for e in s.events)


def search(sc):
    usable = [i for i in sorted(sc.at) if sc.usable(i)]
    hold = {i: sc.wait_block(i) for i in sorted(sc.at)}
    stills, loops, counted = {}, {}, {}
    for i in usable:
        for a in range(256):
            if a == 1:
                continue
            steps, again = sc.clean(i, a)
            for n, s in enumerate(steps):  # frames that can be held
                if s.frame is None:
                    continue
                stays = again is not None and all(t.frame == s.frame for t in steps[min(n, again):])
                if a == 0 and not stays or not stays and hold[i] < 0:
                    continue
                key = (a != 0) + (not stays), s.at, i, a
                if s.frame not in stills or key < stills[s.frame][0]:
                    stills[s.frame] = key, -1 if stays else hold[i]
            if again is None:
                continue
            seq = []
            for s in steps[again:]:
                if seq and seq[-1][0] == s.frame:
                    seq[-1][1] += s.ticks
                else:
                    seq.append([s.frame, s.ticks])
            if len(seq) > 1 and seq[0][0] == seq[-1][0]:  # it repeats in the middle of a frame
                seq[0][1] += seq.pop()[1]
            if len(seq) < 2 or any(f is None or f >= TILE for f, _ in seq):
                continue
            first = seq.index(min(seq))
            seq = tuple(map(tuple, seq[first:] + seq[:first]))
            key = a != 0, steps[again].at, i, a
            if seq not in loops or key < loops[seq]:
                loops[seq] = key
            if i == 193 and (seq not in counted or key < counted[seq]):  # with a held color number
                counted[seq] = key
    # Scripts that count the color number (their Init can make other pictures: 193 is the only one that has just its own).
    colors = []
    for i in sorted(sc.at):
        for a in range(256):
            steps, _ = sc.clean(i, a)
            n = [s.number for s in steps if s.number is not None]
            if len(n) < 3 or a == 1:
                continue
            tile = [(b, t[0].frame - TILE, t[0].ticks) for b in range(2, 256) for t in [sc.clean(i, b)[0]] if t and (t[0].frame or 0) >= TILE and t[0].number is None]
            tile.sort(key=lambda t: (-t[2], t[0]))
            colors.append((i, a, n[0], n[-1], next(s.at for s in steps if s.number == n[0]), tile[0] if tile else (-1, 0, 0), hold[i], sc.usable(i)))
            break
    return stills, loops, counted, colors


def report(sc, only):
    for i in sorted(sc.at):
        if only and i not in only:
            continue
        print("script %d%s, wait block %d" % (i, "" if sc.usable(i) else " (a unit cannot be made with it, or not die)", sc.wait_block(i)))
        for a in range(256):
            steps, end = sc.line(i, a)
            if end == "none":
                continue
            shown = ["%s%s%s:%d" % ("" if s.frame is None else "T+%d" % (s.frame - TILE) if s.frame >= TILE else s.frame, "" if s.number is None else "#%d" % s.number,
                                    "".join("!" + e for e in s.events), s.ticks) for s in steps[:14]]
            print("  %3d  %s%s; %s" % (a, " ".join(shown), " ..." if len(steps) > 14 else "", "repeats from step %d" % end if isinstance(end, int) else "stops: " + end))


def main():
    sc = Scripts(open(sys.argv[1], "rb").read())
    if sys.argv[2] == "--report":
        return report(sc, set(map(int, sys.argv[3:])))
    stills, loops, counted, colors = search(sc)
    out = ["// Generated by tools/gen_unit_looks.py from the game's iscript.bin. Do not edit.", "",
           "// {frame, script, animation, ticks until it shows, the animation that then holds it (-1: it stays by itself)}.",
           "// Frames from %d on: the tileset's number is added to the rest (playframtile)." % TILE, "const LookStill kLookStills[] = {"]
    out += ["    {%d, %d, %d, %d, %d}," % (f, k[2], k[3], k[1], h) for f, (k, h) in sorted(stills.items())]
    out += ["};", "// {script, animation, {{frame, ticks}, ...}}: it repeats for ever.", "const LookLoop kLookLoops[] = {"]
    out += ["    {%d, %d, {%s}}," % (k[2], k[3], ", ".join("{%d, %d}" % s for s in seq)) for seq, k in sorted(loops.items(), key=lambda x: (len(x[0]), x[0]))]
    out += ["};", "// The same, all of script 193: its animations leave the color number as it is.", "const LookLoop kLookCountedLoops[] = {"]
    out += ["    {%d, %d, {%s}}," % (k[2], k[3], ", ".join("{%d, %d}" % s for s in seq)) for seq, k in sorted(counted.items(), key=lambda x: (len(x[0]), x[0]))]
    out += ["};", "// {script, animation that counts, first and last number, tick of the first one, animation with the tileset's number, what it adds,",
            "//  its ticks, the wait block, a unit can be made with the script alone}.", "const LookCounter kLookCounters[] = {"]
    out += ["    {%d, %d, %d, %d, %d, %d, %d, %d, %d, %s}," % (i, a, lo, hi, at, t[0], t[1], t[2], h, "true" if ok else "false") for i, a, lo, hi, at, t, h, ok in colors]
    out += ["};", ""]
    open(sys.argv[2], "w", newline="\n").write("\n".join(out))
    print("%d scripts: %d frames, %d loops, %d loops with a color, %d counters" % (len(sc.at), len(stills), len(loops), len(counted), len(colors)))


main()
