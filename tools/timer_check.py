"""Runs the generated code of the triggers' timer variables (src/trigger_timers.cpp) and compares it with an exact model.

A developer tool, not a part of the build or of CI. It needs Python 3.12 and eudplib 0.81.0 (pip install eudplib==0.81.0
in an environment of its own):

    trigger_test <dir>                      writes <dir>/timers/*.eps, a file for each set of timers
    python tools/timer_check.py <dir>/timers

eudplib compiles each file, and a small interpreter runs the triggers that it makes: no StarCraft. The model counts in whole
milliseconds. Each file runs with cycles of 1, 2, 3 and 31 frames and of a random number, some of them from frame 0, with
random starts, stops, pauses, resumes and changes of the time left. After each cycle, the ends, the states, the seconds
left, the clock and the frames passed of each place must be the model's. Files named cost_<n>.eps count the triggers that a
cycle and each call run, against the limits below.
"""

import argparse
import contextlib
import io
import json
import multiprocessing
import os
import random
import shutil
import struct
import sys
import tempfile

FRAME = 42  # ms
OFF, RUNNING, PAUSED = 0, 1, 2
TICK = 0x57F23C  # the game's frame counter
ARGS, RESULT, ENTRIES = 0x4100, 0x4200, 0x4000  # free addresses: what a call gets, what it gives, where each entry is

# The most triggers that a cycle runs, by the number of places: (no timer ends, with counters, one ends, all end, the cycle after).
CYCLE_LIMIT = {1: (2, 4, 17, 17, 6), 10: (2, 4, 35, 62, 6), 100: (2, 5, 215, 512, 7)}
# The most triggers of a call with 10 places, (without counters, with them); 10% more is accepted.
CALL_LIMIT = {"start": (103, 84), "start_ms": (184, 165), "stop": (31, 43), "pause": (131, 100), "resume": (108, 77), "set": (109, 78),
              "add": (184, 146), "sub": (193, 155), "left": (171, 128), "clock": (215, 208)}


class Machine:
    """Memory, and the few conditions and actions that the timers' code uses. Anything else stops the check."""

    def __init__(self, payload, base=0x10000000):
        data = bytearray(payload.data)
        data += bytes(-len(data) % 4)
        words = list(struct.unpack(f"<{len(data) // 4}I", data))
        for at in payload.prttable:
            words[at // 4] = (words[at // 4] + base // 4) & 0xFFFFFFFF
        for at in payload.orttable:
            words[at // 4] = (words[at // 4] + base) & 0xFFFFFFFF
        self.memory = {base // 4 + i: w for i, w in enumerate(words)}
        self.base = base

    def read(self, address):
        return self.memory.get(address >> 2, 0)

    def write(self, address, value):
        self.memory[address >> 2] = value & 0xFFFFFFFF

    def word(self, player, unit):  # the place in memory of a deaths condition or action (13: the current player)
        if player == 13:
            player = self.read(0x6509B0)
        return ((0x58A364 + 4 * (player + 12 * unit)) & 0xFFFFFFFF) >> 2

    def holds(self, c):
        get = self.memory.get
        kinds, flags = get(c + 3, 0), get(c + 4, 0)
        kind = kinds >> 24
        if kind == 22 or flags >> 8 & 2:  # Always, or turned off
            return True
        if kind == 23:  # Never
            return False
        assert kind == 15, f"condition {kind}"
        value, number = get(self.word(get(c + 1, 0), kinds & 0xFFFF), 0), get(c + 2, 0)
        if flags >> 16 == 0x4353:
            value &= get(c, 0)
        compare = kinds >> 16 & 255
        assert compare in (0, 1, 10), f"comparison {compare}"
        return value >= number if compare == 0 else value <= number if compare == 1 else value == number

    def act(self, a, kinds):
        get = self.memory.get
        flags, kind = get(a + 7, 0), kinds >> 16 & 255
        if flags & 2 or kind == 47:  # turned off, or none
            return
        assert kind == 45, f"action {kind}"
        at, number, how = self.word(get(a + 4, 0), kinds & 0xFFFF), get(a + 5, 0), kinds >> 24
        mask = get(a, 0) if flags >> 16 == 0x4353 else 0xFFFFFFFF
        old = get(at, 0)
        value, number = old & mask, number & mask
        assert how in (7, 8, 9), f"modifier {how}"
        value = number if how == 7 else (value + number) & mask if how == 8 else max(value - number, 0)  # (Subtract stops at 0)
        self.memory[at] = (old & ~mask) | value

    def run(self, trigger, most=200000):
        """Runs the triggers from an address to the end of the list; how many ran."""
        get, count = self.memory.get, 0
        while 0 < trigger < 0x80000000:
            count += 1
            assert count < most, "the triggers do not end"
            t = trigger >> 2
            for c in range(t + 2, t + 82, 5):
                if not get(c + 3, 0) >> 24:
                    c = 0
                    break
                if not self.holds(c):
                    break
            else:
                c = 0
            if not c:
                for a in range(t + 82, t + 594, 8):
                    kinds = get(a + 6, 0)
                    if not kinds >> 16 & 255:
                        break
                    self.act(a, kinds)
            trigger = get(t + 1, 0)
        return count


def compile_code(path):
    """The file's triggers in a machine, with an entry for each thing that the check does."""
    folder = tempfile.mkdtemp(prefix="timers-")
    shutil.copy(path, os.path.join(folder, "timer_code.eps"))
    sys.path.insert(0, folder)
    import eudplib as ep
    from eudplib.core.allocator.payload import CreatePayload

    import timer_code as code

    counted = hasattr(code, "tmPassed")
    places = len(json.loads(open(path, encoding="utf-8").readline()[3:])["places"])
    args = lambda n: [ep.f_dwread_epd(ep.EPD(ARGS + 4 * k)) for k in range(n)]

    def give(*values):
        for k, v in enumerate(values):
            ep.f_dwwrite_epd(ep.EPD(RESULT + 4 * k), v)

    @ep.EUDFunc
    def nothing():
        pass

    def from_ms(fn, split):  # as the blocks do with a time that the game calculates
        i, ms = args(2)
        fn(i, *split(ms))

    def ends():  # as the blocks read them: a condition on each place
        for i in range(places):
            ep.f_dwwrite_epd(ep.EPD(RESULT + 4 * i), 0)
            ep.Trigger(ep.MemoryEPD(code.tmEnds + i, ep.Exactly, 1), ep.SetMemory(RESULT + 4 * i, ep.SetTo, 1))

    entries = {
        "init": code.onPluginStart, "cycle": code.afterTriggerExec, "ends": ends, "nothing": nothing,
        "start": lambda: code.f_sd_timerStart(*args(3)), "stop": lambda: code.f_sd_timerStop(*args(1)),
        "pause": lambda: code.f_sd_timerPause(*args(1)), "resume": lambda: code.f_sd_timerResume(*args(1)),
        "set": lambda: code.f_sd_timerSet(*args(3)), "add": lambda: code.f_sd_timerAdd(*args(3)), "sub": lambda: code.f_sd_timerSubtract(*args(3)),
        "start_ms": lambda: from_ms(code.f_sd_timerStart, code.f_sd_timerLength),
        "add_ms": lambda: from_ms(code.f_sd_timerAdd, code.f_sd_timerAmount), "sub_ms": lambda: from_ms(code.f_sd_timerSubtract, code.f_sd_timerAmount),
        "left": lambda: give(code.f_sd_timerLeft(*args(1))), "clock": lambda: give(*code.f_sd_timerClock(*args(1))),
        "state": lambda: give(code.tmState[args(1)[0]]), "args1": lambda: args(1), "args2": lambda: args(2), "args3": lambda: args(3),
        "give1": lambda: give(*args(1)), "give3": lambda: give(*args(3)),
    }
    if counted:
        entries["passed"] = lambda: give(code.tmPassed[args(1)[0]])

    ep.CompressPayload(True)
    at = {name: ep.Forward() for name in entries}
    ep.PushTriggerScope()
    root = ep.NextTrigger()
    for k, name in enumerate(entries):
        ep.RawTrigger(actions=ep.SetMemory(ENTRIES + 4 * k, ep.SetTo, at[name]))
    ep.RawTrigger(nextptr=0x80000000)
    for name, body in entries.items():
        at[name] << ep.NextTrigger()
        body()
        ep.RawTrigger(nextptr=0x80000000)
    ep.PopTriggerScope()
    machine = Machine(CreatePayload(root))
    machine.run(machine.base)
    machine.entry = {name: machine.read(ENTRIES + 4 * k) for k, name in enumerate(entries)}
    shutil.rmtree(folder)
    return machine


def ceil(ms):  # the first frame at or after a time
    return -(-ms // FRAME)


class Place:
    """One clock of the model, in ms: the time of its end (running) or its time left (paused), and the frames passed."""

    def __init__(self, ms, again, counter):
        self.ms, self.again, self.counter = ms, again, counter
        self.state, self.end, self.kept, self.passed, self.ends = OFF, 0, 0, 0, False

    def cycle(self, now, frames):
        self.ends = False
        if self.state != RUNNING:
            return
        self.passed += frames
        due = ceil(self.end)
        if due > now:
            return
        self.ends = True
        if self.again:
            self.passed = min(now - due, self.ms // FRAME - 1)
            self.end += self.ms
        else:
            self.state = OFF

    def left(self, now):
        if self.state != RUNNING:
            return self.kept if self.state == PAUSED else 0
        # Behind (rounds were missed): only the ms after the end count.
        return self.end - now * FRAME if ceil(self.end) > now else (self.end + FRAME - 1) % FRAME - (FRAME - 1)

    def start(self, now, ms):
        self.state, self.end, self.passed = RUNNING, now * FRAME + ms, 0

    def put(self, now, ms):
        if self.state == RUNNING:
            self.end = now * FRAME + ms
        elif self.state == PAUSED:
            self.kept = ms

    def do(self, op, now, ms):
        if op in ("start", "start_ms"):
            self.start(now, ms)
        elif op == "stop":
            self.state = OFF
        elif op == "pause" and self.state == RUNNING:
            self.kept, self.state = self.left(now), PAUSED
        elif op == "resume" and self.state == PAUSED:
            self.end, self.state = now * FRAME + self.kept, RUNNING
        elif op == "set":
            self.put(now, ms)
        elif op in ("add", "add_ms"):
            self.put(now, self.left(now) + ms)
        elif op in ("sub", "sub_ms"):
            self.put(now, max(0, self.left(now) - ms))

    def seconds(self, now):
        return max(0, -(-self.left(now) // 1000)) if self.state != OFF else 0


def model_of(path):
    head = json.loads(open(path, encoding="utf-8").readline()[3:])
    return [Place(p["ms"], p["again"], p["counter"]) for p in head["places"]], [p["start"] for p in head["places"]]


def call(machine, name, *args):
    for k, a in enumerate(args):
        machine.write(ARGS + 4 * k, a)
    return machine.run(machine.entry[name])


def check_run(path, step, first, cycles, seed):
    """One game: `step` frames in a cycle (0: a random number). The differences and the number of operations."""
    rng = random.Random(seed)
    machine = compile_code(path)
    places, starts = model_of(path)
    now, ops, wrong = first, 0, []
    machine.write(TICK, now)
    machine.run(machine.entry["init"])
    for p, on in zip(places, starts):
        if on:
            p.start(now, p.ms)
    for cycle in range(cycles):
        frames = 0 if cycle == 0 else step or rng.choice((1, 1, 1, 2, 3, 7, 31, 90))
        now += frames
        machine.write(TICK, now)
        machine.run(machine.entry["cycle"])
        for p in places:
            p.cycle(now, frames)
        machine.run(machine.entry["ends"])
        got = [machine.read(RESULT + 4 * i) == 1 for i in range(len(places))]
        if got != [p.ends for p in places]:
            wrong.append(f"cycle {cycle}: ends {got}, not {[p.ends for p in places]}")
        looked = set()
        if rng.random() < 0.4:
            for _ in range(rng.choice((1, 1, 2, 4))):
                i, op = rng.randrange(len(places)), rng.choice(("start", "start_ms", "stop", "pause", "resume", "resume", "set", "add", "add_ms", "sub", "sub_ms"))
                ms = rng.choice((FRAME * rng.randrange(1, 90), rng.randrange(FRAME, 9000), 1000 * rng.randrange(1, 100)))
                if op in ("set", "sub", "sub_ms", "add", "start_ms") and rng.random() < 0.15:
                    ms = 0
                if op.startswith("start") and rng.random() < 0.3:
                    ms = places[i].ms
                if op in ("start", "set"):
                    call(machine, op, i, (ms + FRAME - 1) // FRAME, (ms + FRAME - 1) % FRAME)
                elif op in ("add", "sub"):
                    call(machine, op, i, ms // FRAME, ms % FRAME)
                else:
                    call(machine, op, i, ms)
                places[i].do(op, now, ms)
                looked.add(i)
                ops += 1
        looked.add(cycle % len(places))
        for i in looked:
            p = places[i]
            call(machine, "state", i)
            state = machine.read(RESULT)
            call(machine, "left", i)
            left = machine.read(RESULT)
            call(machine, "clock", i)
            clock = [machine.read(RESULT + 4 * k) for k in range(3)]
            s = p.seconds(now)
            want = [p.state, s, [s // 60, s % 60 // 10, s % 10]]
            have = [state, left, clock]
            if p.counter >= 0:
                call(machine, "passed", p.counter)
                have.append(machine.read(RESULT)), want.append(p.passed)
            if have != want:
                wrong.append(f"cycle {cycle}, place {i}: {have}, not {want}")
        if len(wrong) > 5:
            break
    return wrong, ops


def cost_run(path):
    machine = compile_code(path)
    places, _ = model_of(path)
    n, counted, wrong, lines = len(places), any(p.counter >= 0 for p in places), [], []
    empty = machine.run(machine.entry["nothing"])
    limit = CYCLE_LIMIT[n]

    def note(what, count, most):
        lines.append(f"{what} {count}/{most}")
        if count > most:
            wrong.append(f"{what}: {count} triggers, at most {most}")

    now = 1000

    def cycle(frames=1):
        nonlocal now
        now += frames
        machine.write(TICK, now)
        return machine.run(machine.entry["cycle"]) - empty

    machine.write(TICK, now)
    machine.run(machine.entry["init"])
    cycle(0), cycle()
    for i in range(n):  # the first ends in 10 frames, and its next round ends before the others
        call(machine, "start", i, 5000 if i else 10, 0)
    cycle()
    note("idle", max(cycle() for _ in range(5)), limit[1] if counted else limit[0])
    one = [cycle() for _ in range(4)][-1]
    if not counted:  # (the limits of an end are without counters)
        note("one ends", one, limit[2])
        note("after", cycle(), limit[4])
        for i in range(n):
            call(machine, "start", i, 10, 0)
        note("all end", max(cycle() for _ in range(10)), limit[3])
    if n == 10:
        for name, most in CALL_LIMIT.items():
            call(machine, "start", 0, 500, 5)
            if name == "resume":
                call(machine, "pause", 0)
            cycle()
            args = {"start": (0, 100, 7), "start_ms": (0, 4321), "set": (0, 100, 7), "add": (0, 20, 40), "sub": (0, 20, 30)}.get(name, (0,))
            around = call(machine, {"left": "give1", "clock": "give3"}.get(name, f"args{len(args)}"), *args)
            note(name, call(machine, name, *args) - around, int(most[counted] * 1.1))
    return wrong, ", ".join(lines)


def job(what):
    path, step, first, cycles, seed = what
    try:
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):  # (eudplib says what it compiles)
            return what, *(cost_run(path) if step is None else check_run(path, step, first, cycles, seed))
    except Exception as e:
        return what, [f"{type(e).__name__}: {e}"], 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("folder", help="the .eps files that trigger_test wrote")
    ap.add_argument("--cycles", type=int, default=2600)
    ap.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1))
    a = ap.parse_args()
    files = sorted(os.path.join(a.folder, f) for f in os.listdir(a.folder) if f.endswith(".eps"))
    if not files:
        sys.exit("no .eps files in " + a.folder)
    jobs = []
    for f in files:
        if os.path.basename(f).startswith("cost_"):
            jobs.append((f, None, 0, 0, 0))
        else:
            jobs += [(f, step, first, a.cycles, 100 * step + first) for step, first in ((1, 0), (2, 5), (3, 0), (31, 0), (0, 0), (0, 12345))]
    failed = 0
    # A process for each run: eudplib keeps what it compiled.
    with multiprocessing.get_context("spawn").Pool(a.jobs, maxtasksperchild=1) as pool:
        for (path, step, first, _, _), wrong, note in pool.imap(job, jobs, chunksize=1):
            name = os.path.basename(path)
            what = "cost" if step is None else f"{step or 'random'} frames in a cycle, from frame {first}"
            print(f"{'FAIL' if wrong else 'ok  '}  {name}: {what} ({note if step is None else f'{note} operations'})", flush=True)
            for line in wrong[:6]:
                print("        " + line)
            failed += bool(wrong)
    print(f"{failed} of {len(jobs)} runs failed" if failed else f"{len(jobs)} runs, no differences")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
