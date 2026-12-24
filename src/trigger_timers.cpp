#include "stardraft/trigger_timers.h"

#include <algorithm>

namespace stardraft {

// How the generated code works, and why it is as it is:
// - A place is one clock: a timer for the whole game has 1, a timer for each player has 8. Each place keeps the frame of
//   its end (tmEnd) and the ms after it (tmRest).
// - tmGate is one condition on the game's frame counter: the first end of all places is there. In a cycle in which no
//   timer ends, only that condition runs, for 1 timer as for 100. It can be early (Stop and Pause do not look for the next
//   end), never late: then it opens one time with nothing due, and sd_timersRing finds the next end.
// - tmDue (is the place over?) and tmLow (does it end before the gate?) are conditions whose numbers change. tmLow has the
//   end + 1, so that places with the same end write the gate one time. A condition can be used once, so each place has its own.
// - A foreach over a list or a py_range runs at Build: it writes the triggers of each place, with constant addresses.
// - A counter (frames passed) exists only for a timer whose value is used. One action list adds to all of them: a
//   timer that does not run adds 0. tmLate opens when a cycle did not come one frame after the last one.
// The numbers: the number of a condition is at EPD + 2, an action's at EPD + 5; the value of an EUDVArray's item i is at
// EPD + 18 * i + 87; an EUDArray is an EPD already.

namespace {

// "list(a, b, c)"
std::string list(const std::vector<std::string>& items) {
    std::string out = "list(";
    for (size_t i = 0; i < items.size(); ++i) out += (i ? ", " : "") + items[i];
    return out + ")";
}
std::string list(int n, const std::string& each) { return list(std::vector<std::string>(size_t(n), each)); }
template <class Fn>
std::string listOf(int n, Fn item) {
    std::vector<std::string> items;
    for (int i = 0; i < n; ++i) items.push_back(item(i));
    return list(items);
}

}  // namespace

TimerCode timerCode(const std::vector<TimerDecl>& timers) {
    TimerCode out;
    if (timers.empty()) return out;
    int count = 0, counters = 0;
    std::vector<std::string> frames, over, again, stops;
    std::vector<int> counterOf;  // each place's counter (-1: none)
    bool countedAgain = false;
    std::string names;
    for (const TimerDecl& t : timers) {
        out.place.push_back(count);
        out.counter.push_back(t.counted ? counters : -1);
        names += t.comment + "const v_" + t.name + " = " + std::to_string(count) + ";  // " + t.name + " (timer: " + t.length + ", " +
                 (t.again ? "starts again" : "stops") + (t.eachPlayer ? ", each player" : "") + ")\n";
        const TimerSpan round = timerSpan(t.ms), first = timerSpanFromNow(t.ms);
        const std::string length = std::to_string(first.frames) + ", " + std::to_string(first.rest);
        if (t.atStart)
            out.starts += t.eachPlayer ? "    foreach (i : py_range(8)) {\n        sd_timerStart(v_" + t.name + " + i, " + length + ");\n    }\n"
                                       : "    sd_timerStart(v_" + t.name + ", " + length + ");\n";
        countedAgain |= t.counted && t.again;
        for (int k = 0; k < (t.eachPlayer ? 8 : 1); ++k, ++count) {
            frames.push_back(std::to_string(round.frames)), over.push_back(std::to_string(round.rest));
            (t.again ? again : stops).push_back(std::to_string(count));
            counterOf.push_back(t.counted ? counters++ : -1);
        }
    }
    const bool counted = counters > 0;
    const std::string n = std::to_string(count), now = counted ? "tmNow" : "getgametick()";
    std::string& d = out.declarations;
    d = "// Timers\n"
        "const TM_OFF = 0xFFFFFFFF;  // a frame that the game never reaches: the timer does not run\n"
        "const tmGate = Memory(0x57F23C, AtLeast, TM_OFF);  // the game's frame counter has reached the first end\n"
        "const tmGateAt = EPD(tmGate) + 2;  // where that condition's number is\n"
        "var tmRang = 0;  // 1: a timer ended in the last cycle\n" +
        names +
        "const tmFrames = " + list(frames) + ";  // each place's length: whole frames\n"
        "const tmOver = " + list(over) + ";  // and the ms after them\n"
        "const tmDue = " + list(count, "Memory(0x57F23C, AtLeast, TM_OFF)") + ";  // is it over? (the number: its end)\n"
        "const tmLow = " + list(count, "MemoryEPD(tmGateAt, AtLeast, TM_OFF)") + ";  // does it end before the gate? (the number: its end + 1)\n"
        "const tmDueAt = EUDVArray(" + n + ")(" + listOf(count, [](int i) { return "EPD(tmDue[" + std::to_string(i) + "]) + 2"; }) + ");\n"
        "const tmLowAt = EUDVArray(" + n + ")(" + listOf(count, [](int i) { return "EPD(tmLow[" + std::to_string(i) + "]) + 2"; }) + ");\n"
        "const tmEnd = EUDVArray(" + n + ")(" + list(count, "0") + ");  // running: the frame of its end; paused: the frames left\n"
        "const tmRest = EUDVArray(" + n + ")(" + list(count, "0") + ");  // ms (0 to 41) that whole frames do not show\n"
        "const tmState = EUDArray(" + n + ");  // 0 stopped, 1 running, 2 paused\n"
        "const tmEnds = EUDArray(" + n + ");  // 1 in the one cycle in which it ends\n";
    if (counted) {
        auto counterAt = [](int k) { return "EPD(tmPassed) + " + (k ? "18 * " + std::to_string(k) + " + " : std::string()) + "87"; };
        const std::string none = "EPD(tmNone.getValueAddr())";
        d += "var tmNow = 0;  // the frame of this cycle\n"
             // (0xFFFFFFFF on purpose: the first cycle adds 1, so the condition is true and tmNow is corrected)
             "const tmLate = Memory(0x57F23C, AtLeast, 0xFFFFFFFF);  // this cycle did not come one frame after the last one\n"
             "var tmNone = 0;  // written for a timer without a counter\n"
             "const tmPassed = EUDVArray(" + std::to_string(counters) + ")(" + list(counters, "0") + ");  // the frames passed in the round\n"
             "const tmCount = " + listOf(counters, counterAt) + ";  // where each counter is\n"
             "const tmAdd = " + listOf(counters, [&](int k) { return "SetMemoryEPD(" + counterAt(k) + ", Add, 0)"; }) + ";  // adds 1 while the timer runs, else 0\n"
             "const tmAddOf = " + listOf(count, [&](int i) { return counterOf[size_t(i)] < 0 ? none : "EPD(tmAdd[" + std::to_string(counterOf[size_t(i)]) + "]) + 5"; }) + ";\n"
             "const tmCountOf = " + listOf(count, [&](int i) { return counterOf[size_t(i)] < 0 ? none : "tmCount[" + std::to_string(counterOf[size_t(i)]) + "]"; }) + ";\n"
             "const tmAddAt = EUDVArray(" + n + ")(tmAddOf);\n"
             "const tmCountAt = EUDVArray(" + n + ")(tmCountOf);\n"
             "function sd_timersLate() {  // the frames that this cycle is late (-1 in the first cycle, which can be frame 0)\n"
             "    const late = getgametick() - tmNow;\n"
             "    tmNow += late;\n"
             "    dwwrite_epd(EPD(tmLate) + 2, tmNow + 1);\n"
             "    foreach (k : py_range(" + std::to_string(counters) + ")) {\n"
             "        if (MemoryEPD(EPD(tmAdd[k]) + 5, Exactly, 1)) dwadd_epd(tmCount[k], late);\n"
             "    }\n"
             "}\n";
    }
    d += "function sd_timersRing() {  // only in a cycle in which the gate is open\n"
         "    dwwrite_epd(tmGateAt, TM_OFF - 1);\n";
    if (!again.empty()) {  // the next round starts at the old end, not at this cycle
        d += "    foreach (i : " + list(again) + ") {  // the places that start again\n"
             "        const due = EPD(tmDue[i]) + 2;\n"
             "        const low = EPD(tmLow[i]) + 2;\n"
             "        const end = EPD(tmEnd) + 18 * i + 87;\n"
             "        const rest = EPD(tmRest) + 18 * i + 87;\n"
             "        if (tmDue[i]) {\n";
        if (countedAgain)
            d += "            var passed = tmNow - tmEnd[i];\n"
                 "            if (passed >= tmFrames[i]) passed = tmFrames[i] - 1;  // more than one round was missed\n"
                 "            dwwrite_epd(tmCountOf[i], passed);\n";
        d += "            DoActions(tmRang.SetNumber(1), SetMemoryEPD(tmEnds + i, SetTo, 1),\n"
             "                SetMemoryEPD(due, Add, tmFrames[i]), SetMemoryEPD(low, Add, tmFrames[i]),\n"
             "                SetMemoryEPD(end, Add, tmFrames[i]), SetMemoryEPD(rest, Add, tmOver[i]));\n"
             "            Trigger(MemoryEPD(rest, AtLeast, 42), list(  // the ms make one more frame: no drift\n"
             "                SetMemoryEPD(rest, Subtract, 42), SetMemoryEPD(due, Add, 1),\n"
             "                SetMemoryEPD(low, Add, 1), SetMemoryEPD(end, Add, 1)));\n"
             "        }\n"
             "        if (tmLow[i]) dwwrite_epd(tmGateAt, tmEnd[i]);\n"
             "    }\n";
    }
    if (!stops.empty())
        d += "    foreach (i : " + list(stops) + ") {  // the places that stop\n"
             "        Trigger(tmDue[i], list(tmRang.SetNumber(1), SetMemoryEPD(tmEnds + i, SetTo, 1),\n"
             "            SetMemoryEPD(tmState + i, SetTo, 0), SetMemoryEPD(EPD(tmDue[i]) + 2, SetTo, TM_OFF),\n"
             "            SetMemoryEPD(EPD(tmLow[i]) + 2, SetTo, TM_OFF)" + std::string(counted ? ",\n            SetMemoryEPD(tmAddOf[i], SetTo, 0)" : "") + "));\n"
             "        if (tmLow[i]) dwwrite_epd(tmGateAt, tmEnd[i]);\n"
             "    }\n";
    d += "}\n"
         "function sd_timersClear() {  // the cycle after: no timer \"ends\" any more\n"
         "    const off = py_list();\n"
         "    foreach (i : py_range(" + n + ")) off.append(SetMemoryEPD(tmEnds + i, SetTo, 0));\n"
         "    off.append(tmRang.SetNumber(0));\n"
         "    DoActions(off);\n"
         "}\n"
         "function sd_timerRun(i, end) {\n"
         "    tmEnd[i] = end;\n"
         "    tmState[i] = 1;\n" + std::string(counted ? "    dwwrite_epd(tmAddAt[i], 1);\n" : "") +
         "    dwwrite_epd(tmDueAt[i], end);\n"
         "    if (MemoryEPD(tmGateAt, AtLeast, end)) dwwrite_epd(tmGateAt, end);\n"
         "    end += 1;\n"
         "    dwwrite_epd(tmLowAt[i], end);\n"
         "}\n"
         "function sd_timerHalt(i, state) {\n"
         "    tmState[i] = state;\n" + std::string(counted ? "    dwwrite_epd(tmAddAt[i], 0);\n" : "") +
         "    dwwrite_epd(tmDueAt[i], TM_OFF);\n"
         "    dwwrite_epd(tmLowAt[i], TM_OFF);\n"
         "}\n"
         "function sd_timerFrames(i) {  // the frames left\n"
         "    if (tmState[i] == 2) return tmEnd[i];\n" +
         (counted ? "    if (tmState[i] == 0 || tmEnd[i] <= tmNow) return 0;\n    return tmEnd[i] - tmNow;\n"
                  : "    const now = getgametick();\n    if (tmState[i] == 0 || tmEnd[i] <= now) return 0;\n    return tmEnd[i] - now;\n") +
         "}\n"
         "function sd_timerStart(i, frames, rest) {\n"
         "    tmRest[i] = rest;\n" + std::string(counted ? "    dwwrite_epd(tmCountAt[i], 0);\n" : "") +
         "    sd_timerRun(i, " + now + " + frames);\n"
         "}\n"
         "function sd_timerStop(i) {\n    sd_timerHalt(i, 0);\n}\n"
         "function sd_timerPause(i) {\n"
         "    if (tmState[i] == 1) {\n"
         "        tmEnd[i] = sd_timerFrames(i);\n"
         "        sd_timerHalt(i, 2);\n"
         "    }\n"
         "}\n"
         "function sd_timerResume(i) {\n"
         "    if (tmState[i] == 2) sd_timerRun(i, " + now + " + tmEnd[i]);\n"
         "}\n"
         "function sd_timerSet(i, frames, rest) {\n"
         "    if (tmState[i] == 1) {\n"
         "        tmRest[i] = rest;\n"
         "        sd_timerRun(i, " + now + " + frames);\n"
         "    } else if (tmState[i] == 2) {\n"
         "        tmRest[i] = rest;\n"
         "        tmEnd[i] = frames;\n"
         "    }\n"
         "}\n"
         "function sd_timerAdd(i, frames, over) {\n"
         "    var f = sd_timerFrames(i) + frames;\n"
         "    var rest = tmRest[i] + over;\n"
         "    if (rest >= 42) {\n        rest -= 42;\n        f += 1;\n    }\n"
         "    sd_timerSet(i, f, rest);\n"
         "}\n"
         "function sd_timerSubtract(i, frames, over) {  // not below 0\n"
         "    const left = sd_timerFrames(i);\n"
         "    var f = frames;\n"
         "    var rest = tmRest[i];\n"
         "    if (rest < over) {\n        rest += 42;\n        f += 1;\n    }\n"
         "    if (left > f) sd_timerSet(i, left - f, rest - over);\n"
         "    else sd_timerSet(i, 0, 41);\n"
         "}\n"
         "function sd_timerLeft(i) {  // seconds left, rounded up\n"
         "    const frames = sd_timerFrames(i);\n"
         "    if (frames == 0) return 0;\n"
         "    return (frames * 42 + tmRest[i] + 958) / 1000;\n"
         "}\n"
         "function sd_timerClock(i) {  // seconds left as minutes, tens of seconds and seconds\n"
         "    const m, s = div(sd_timerLeft(i), 60);\n"
         "    const t, u = div(s, 10);\n"
         "    return m, t, u;\n"
         "}\n"
         "function sd_timerLength(ms) {  // a length that the game calculates: frames, rest\n"
         "    const frames, rest = div(ms + 41, 42);\n"
         "    return frames, rest;\n"
         "}\n"
         "function sd_timerAmount(ms) {  // an amount to add or subtract that the game calculates\n"
         "    const frames, over = div(ms, 42);\n"
         "    return frames, over;\n"
         "}\n";
    if (counted) {
        out.starts = "    tmNow = getgametick();\n" + out.starts;
        out.cycle = "    DoActions(tmNow.AddNumber(1), SetMemoryEPD(EPD(tmLate) + 2, Add, 1), tmAdd);\n"
                    "    if (tmLate) sd_timersLate();\n";
    }
    out.cycle += "    if (tmRang) sd_timersClear();\n"
                 "    if (tmGate) sd_timersRing();\n";
    return out;
}

}  // namespace stardraft
