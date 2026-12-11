# Dynamic triggers: examples

Four small programs in the LangUMS language (`tools/tests/data/langums/examples/`), compiled with
`stardraft-cli dynamic-compile <map> <source.l> --out <new map> --text` against a test map: 128x128, locations
"Spawn 1" to "Spawn 8", "Arena", "Wave Spawn" and "Beacon", Player 8 a computer with a unit and a start location, and
two classic triggers (the second one sets Switch 1). The output is the generated block only: the map's two classic
triggers stay first (Trigger 1 and 2), unchanged.

Each example compiles two ways:

- **Direct** (the default): an event handler whose values are all known when it compiles becomes plain classic
  triggers, one per copy of a repeat template, with no program runner. A direct trigger runs once, as a classic
  trigger does; `preserve();` in the handler gives it Preserve trigger.
- **Runner** (`--runner-only`): LangUMS's own code generation, a small program runner in triggers: its registers are
  death counters, its program counter is a death counter, its handlers wait for `poll_events()`, and 5 "hyper
  triggers" (Always, Preserve, 63 x Wait 0) make it run fast. Player 8 owns its triggers.

Switches are numbered 1-256, as the editor shows them. Death counters: (player, unit type) pairs that a normal game
does not use.

| Example | Direct: triggers | Runner: triggers | Runner: switches | Runner: death counters |
|---|---|---|---|---|
| (a) A loop over 8 spawn locations | 8 | 47 | 18 | 1 |
| (b) A wave spawner, duplicated 5 times | 23 (needs the runner) | 23 | 9 | 3 |
| (c) Kill goals: 20 + 5n | 10 | 73 | 20 | 1 |
| (d) An event handler: a unit at the beacon gives minerals | 8 | 61 | 18 | 1 |

## (a) A loop over 8 spawn locations

`tools/tests/data/langums/examples/a_spawn_loop.l`:

```
// (a) A loop over the 8 spawn locations: player I gets I Marines at "Spawn I" (I from 1 to 8), once, at the start.
// The values are known when it compiles: 8 plain classic triggers, one per copy, and no program runner.

fn main() {
  while (true) {
    poll_events();
  }
}

for <I, P, Loc> in (1..8), (Player1, Player2, Player3, Player4, Player5, Player6, Player7, Player8),
                   ("Spawn 1", "Spawn 2", "Spawn 3", "Spawn 4", "Spawn 5", "Spawn 6", "Spawn 7", "Spawn 8") {
  elapsed_time(AtLeast, 0) => {
    spawn(TerranMarine, P, I, Loc);
  }
}
```

Direct: 8 triggers, 8 handlers; switches: none; death counters: none; new strings: 0.

```
Trigger 3 (players: Player 8)
  Conditions:
    The elapsed game time is at least 0 seconds.
  Actions:
    Create 1 Terran Marine at 'Spawn 1' for Player 1.
Trigger 4 (players: Player 8)
  Conditions:
    The elapsed game time is at least 0 seconds.
  Actions:
    Create 2 Terran Marine at 'Spawn 2' for Player 2.
Trigger 5 (players: Player 8)
  Conditions:
    The elapsed game time is at least 0 seconds.
  Actions:
    Create 3 Terran Marine at 'Spawn 3' for Player 3.
Trigger 6 (players: Player 8)
  Conditions:
    The elapsed game time is at least 0 seconds.
  Actions:
    Create 4 Terran Marine at 'Spawn 4' for Player 4.
Trigger 7 (players: Player 8)
  Conditions:
    The elapsed game time is at least 0 seconds.
  Actions:
    Create 5 Terran Marine at 'Spawn 5' for Player 5.
Trigger 8 (players: Player 8)
  Conditions:
    The elapsed game time is at least 0 seconds.
  Actions:
    Create 6 Terran Marine at 'Spawn 6' for Player 6.
Trigger 9 (players: Player 8)
  Conditions:
    The elapsed game time is at least 0 seconds.
  Actions:
    Create 7 Terran Marine at 'Spawn 7' for Player 7.
Trigger 10 (players: Player 8)
  Conditions:
    The elapsed game time is at least 0 seconds.
  Actions:
    Create 8 Terran Marine at 'Spawn 8' for Player 8.
```

Runner: 47 triggers; switches: 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19; death counters: Player 1 Goliath Turret; new strings: 0.

<details><summary>The runner's triggers</summary>

```
Trigger 3 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    The elapsed game time is at least 0 seconds.
  Actions:
    Preserve the trigger.
    Set 'Switch 12'.
Trigger 4 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    The elapsed game time is at least 0 seconds.
  Actions:
    Preserve the trigger.
    Set 'Switch 13'.
Trigger 5 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    The elapsed game time is at least 0 seconds.
  Actions:
    Preserve the trigger.
    Set 'Switch 14'.
Trigger 6 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    The elapsed game time is at least 0 seconds.
  Actions:
    Preserve the trigger.
    Set 'Switch 15'.
Trigger 7 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    The elapsed game time is at least 0 seconds.
  Actions:
    Preserve the trigger.
    Set 'Switch 16'.
Trigger 8 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    The elapsed game time is at least 0 seconds.
  Actions:
    Preserve the trigger.
    Set 'Switch 17'.
Trigger 9 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    The elapsed game time is at least 0 seconds.
  Actions:
    Preserve the trigger.
    Set 'Switch 18'.
Trigger 10 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    The elapsed game time is at least 0 seconds.
  Actions:
    Preserve the trigger.
    Set 'Switch 19'.
Trigger 11 (players: Player 8)
  Conditions:
    Player 1 has exactly 0 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 4'.
    Clear 'Switch 5'.
    Clear 'Switch 6'.
    Clear 'Switch 7'.
    Clear 'Switch 8'.
    Clear 'Switch 9'.
    Clear 'Switch 10'.
    Clear 'Switch 11'.
    Change the deaths of Goliath Turret for Player 1: set to 1.
Trigger 12 (players: Player 1)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 4'.
Trigger 13 (players: Player 2)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 5'.
Trigger 14 (players: Player 3)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 6'.
Trigger 15 (players: Player 4)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 7'.
Trigger 16 (players: Player 5)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 8'.
Trigger 17 (players: Player 6)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 9'.
Trigger 18 (players: Player 7)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 10'.
Trigger 19 (players: Player 8)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 11'.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 2.
Trigger 20 (players: Player 8)
  Conditions:
    Player 1 has exactly 2 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 4'.
    Clear 'Switch 5'.
    Clear 'Switch 6'.
    Clear 'Switch 7'.
    Clear 'Switch 8'.
    Clear 'Switch 9'.
    Clear 'Switch 10'.
    Clear 'Switch 11'.
    Change the deaths of Goliath Turret for Player 1: set to 3.
Trigger 21 (players: Player 1)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 4'.
Trigger 22 (players: Player 2)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 5'.
Trigger 23 (players: Player 3)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 6'.
Trigger 24 (players: Player 4)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 7'.
Trigger 25 (players: Player 5)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 8'.
Trigger 26 (players: Player 6)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 9'.
Trigger 27 (players: Player 7)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 10'.
Trigger 28 (players: Player 8)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 12' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 11'.
    Wait 0 ms.
    Set 'Switch 3'.
    Change the deaths of Goliath Turret for Player 1: set to 5.
Trigger 29 (players: Player 8)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 12' is set.
  Actions:
    Preserve the trigger.
    Set 'Switch 11'.
    Wait 0 ms.
    Set 'Switch 3'.
    Create 1 Terran Marine at 'Spawn 1' for Player 1.
    Change the deaths of Goliath Turret for Player 1: set to 5.
Trigger 30 (players: Player 8)
  Conditions:
    Player 1 has exactly 5 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 13' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 12'.
    Change the deaths of Goliath Turret for Player 1: set to 7.
Trigger 31 (players: Player 8)
  Conditions:
    Player 1 has exactly 5 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 13' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 12'.
    Create 2 Terran Marine at 'Spawn 2' for Player 2.
    Change the deaths of Goliath Turret for Player 1: set to 7.
Trigger 32 (players: Player 8)
  Conditions:
    Player 1 has exactly 7 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 14' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 13'.
    Change the deaths of Goliath Turret for Player 1: set to 9.
Trigger 33 (players: Player 8)
  Conditions:
    Player 1 has exactly 7 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 14' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 13'.
    Create 3 Terran Marine at 'Spawn 3' for Player 3.
    Change the deaths of Goliath Turret for Player 1: set to 9.
Trigger 34 (players: Player 8)
  Conditions:
    Player 1 has exactly 9 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 15' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 14'.
    Change the deaths of Goliath Turret for Player 1: set to 11.
Trigger 35 (players: Player 8)
  Conditions:
    Player 1 has exactly 9 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 15' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 14'.
    Create 4 Terran Marine at 'Spawn 4' for Player 4.
    Change the deaths of Goliath Turret for Player 1: set to 11.
Trigger 36 (players: Player 8)
  Conditions:
    Player 1 has exactly 11 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 16' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 15'.
    Change the deaths of Goliath Turret for Player 1: set to 13.
Trigger 37 (players: Player 8)
  Conditions:
    Player 1 has exactly 11 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 16' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 15'.
    Create 5 Terran Marine at 'Spawn 5' for Player 5.
    Change the deaths of Goliath Turret for Player 1: set to 13.
Trigger 38 (players: Player 8)
  Conditions:
    Player 1 has exactly 13 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 17' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 16'.
    Change the deaths of Goliath Turret for Player 1: set to 15.
Trigger 39 (players: Player 8)
  Conditions:
    Player 1 has exactly 13 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 17' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 16'.
    Create 6 Terran Marine at 'Spawn 6' for Player 6.
    Change the deaths of Goliath Turret for Player 1: set to 15.
Trigger 40 (players: Player 8)
  Conditions:
    Player 1 has exactly 15 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 18' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 17'.
    Change the deaths of Goliath Turret for Player 1: set to 17.
Trigger 41 (players: Player 8)
  Conditions:
    Player 1 has exactly 15 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 18' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 17'.
    Create 7 Terran Marine at 'Spawn 7' for Player 7.
    Change the deaths of Goliath Turret for Player 1: set to 17.
Trigger 42 (players: Player 8)
  Conditions:
    Player 1 has exactly 17 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 19' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 18'.
    Change the deaths of Goliath Turret for Player 1: set to 19.
Trigger 43 (players: Player 8)
  Conditions:
    Player 1 has exactly 17 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 19' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 18'.
    Create 8 Terran Marine at 'Spawn 8' for Player 8.
    Change the deaths of Goliath Turret for Player 1: set to 19.
Trigger 44 (players: Player 8)
  Conditions:
    Player 1 has exactly 19 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 19'.
    Clear 'Switch 3'.
    Change the deaths of Goliath Turret for Player 1: set to 2.
Trigger 45 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 46 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 47 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 48 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 49 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
```

</details>

## (b) A wave spawner, duplicated 5 times

`tools/tests/data/langums/examples/b_wave_spawner.l`:

```
// (b) A wave spawner, duplicated 5 times: a counter variable counts the waves; each wave makes 6 Zerglings for
// Player 8 at "Wave Spawn", sends them to "Arena", then waits 20 seconds. A variable and Wait need the program runner.

global waves = 0;

fn main() {
  while (waves < 5) {
    waves++;
    spawn(ZergZergling, Player8, 6, "Wave Spawn");
    order(ZergZergling, Player8, Attack, "Wave Spawn", "Arena");
    sleep(20000);
  }

  print("That was the last wave.");
}
```

Direct: the program needs the runner (a variable, a loop and Wait), so the default output is the runner's.

Runner: 23 triggers; switches: 2, 3, 4, 5, 6, 7, 8, 9, 10; death counters: Player 1 Goliath Turret, Player 1 Map Revealer, Player 8 Khaydarin Crystal (power-up); new strings: 1.

<details><summary>The runner's triggers</summary>

```
Trigger 3 (players: Player 8)
  Conditions:
    Player 1 has exactly 0 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Change the deaths of Map Revealer for Player 1: set to 0.
    Clear 'Switch 3'.
    Clear 'Switch 4'.
    Clear 'Switch 5'.
    Clear 'Switch 6'.
    Clear 'Switch 7'.
    Clear 'Switch 8'.
    Clear 'Switch 9'.
    Clear 'Switch 10'.
    Change the deaths of Goliath Turret for Player 1: set to 1.
Trigger 4 (players: Player 1)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 3'.
Trigger 5 (players: Player 2)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 4'.
Trigger 6 (players: Player 3)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 5'.
Trigger 7 (players: Player 4)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 6'.
Trigger 8 (players: Player 5)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 7'.
Trigger 9 (players: Player 6)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 8'.
Trigger 10 (players: Player 7)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 9'.
Trigger 11 (players: Player 8)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 10'.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 2.
Trigger 12 (players: Player 8)
  Conditions:
    Player 1 has exactly 2 deaths of Goliath Turret.
    'Switch 2' is not set.
    Player 1 has at most 4 deaths of Map Revealer.
  Actions:
    Preserve the trigger.
    Change the deaths of Goliath Turret for Player 1: set to 3.
Trigger 13 (players: Player 8)
  Conditions:
    Player 1 has exactly 2 deaths of Goliath Turret.
    'Switch 2' is not set.
    Player 1 has at least 5 deaths of Map Revealer.
  Actions:
    Preserve the trigger.
    Change the deaths of Khaydarin Crystal for Player 8: set to 0.
    Change the deaths of Goliath Turret for Player 1: set to 4.
Trigger 14 (players: Player 8)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Change the deaths of Khaydarin Crystal for Player 8: set to 1.
    Change the deaths of Goliath Turret for Player 1: set to 4.
Trigger 15 (players: Player 8)
  Conditions:
    Player 1 has exactly 4 deaths of Goliath Turret.
    'Switch 2' is not set.
    Player 8 has exactly 0 deaths of Khaydarin Crystal.
  Actions:
    Preserve the trigger.
    Change the deaths of Goliath Turret for Player 1: set to 5.
Trigger 16 (players: Player 8)
  Conditions:
    Player 1 has exactly 4 deaths of Goliath Turret.
    'Switch 2' is not set.
    Player 8 has at least 1 deaths of Khaydarin Crystal.
  Actions:
    Preserve the trigger.
    Change the deaths of Map Revealer for Player 1: add 1.
    Create 6 Zerg Zergling at 'Wave Spawn' for Player 8.
    Order all Zerg Zergling of Player 8 at 'Wave Spawn': attack to 'Arena'.
    Wait 20000 ms.
    Change the deaths of Goliath Turret for Player 1: set to 2.
Trigger 17 (players: Player 8)
  Conditions:
    Player 1 has exactly 5 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Change the deaths of Goliath Turret for Player 1: set to 6.
Trigger 18 (players: Player 8)
  Conditions:
    Player 1 has exactly 6 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 7.
Trigger 19 (players: Player 1, Player 2, Player 3, Player 4, Player 5, Player 6, Player 7, Player 8)
  Conditions:
    Player 1 has exactly 6 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "That was the last wave."
Trigger 20 (players: Player 8)
  Conditions:
    Player 1 has exactly 7 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Change the deaths of Goliath Turret for Player 1: set to 2.
Trigger 21 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 22 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 23 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 24 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 25 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
```

</details>

## (c) Kill goals: 20 + 5n

`tools/tests/data/langums/examples/c_kill_goals.l`:

```
// (c) Kill goals: each time Player 1 has killed 20 + 5n Zerglings (n from 0 to 9: 20, 25, ..., 65), Player 1 gets 100
// minerals and a message. The goal is a constant expression: 10 plain classic triggers, each runs once.

fn main() {
  while (true) {
    poll_events();
  }
}

for <N> in (0..9) {
  killed(Player1, AtLeast, 20 + 5 * N, ZergZergling) => {
    add_resource(Player1, Minerals, 100);
    print("Kill goal reached: 100 minerals.", Player1);
  }
}
```

Direct: 10 triggers, 10 handlers; switches: none; death counters: none; new strings: 1.

```
Trigger 3 (players: Player 1)
  Conditions:
    Player 1 kills at least 20 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 4 (players: Player 1)
  Conditions:
    Player 1 kills at least 25 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 5 (players: Player 1)
  Conditions:
    Player 1 kills at least 30 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 6 (players: Player 1)
  Conditions:
    Player 1 kills at least 35 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 7 (players: Player 1)
  Conditions:
    Player 1 kills at least 40 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 8 (players: Player 1)
  Conditions:
    Player 1 kills at least 45 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 9 (players: Player 1)
  Conditions:
    Player 1 kills at least 50 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 10 (players: Player 1)
  Conditions:
    Player 1 kills at least 55 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 11 (players: Player 1)
  Conditions:
    Player 1 kills at least 60 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 12 (players: Player 1)
  Conditions:
    Player 1 kills at least 65 Zerg Zergling.
  Actions:
    Change the resources of Player 1: add 100 minerals.
    Show this text to the current player: "Kill goal reached: 100 minerals."
```

Runner: 73 triggers; switches: 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21; death counters: Player 1 Goliath Turret; new strings: 1.

<details><summary>The runner's triggers</summary>

```
Trigger 3 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 20 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 12'.
Trigger 4 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 25 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 13'.
Trigger 5 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 30 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 14'.
Trigger 6 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 35 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 15'.
Trigger 7 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 40 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 16'.
Trigger 8 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 45 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 17'.
Trigger 9 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 50 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 18'.
Trigger 10 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 55 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 19'.
Trigger 11 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 60 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 20'.
Trigger 12 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 1 kills at least 65 Zerg Zergling.
  Actions:
    Preserve the trigger.
    Set 'Switch 21'.
Trigger 13 (players: Player 8)
  Conditions:
    Player 1 has exactly 0 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 4'.
    Clear 'Switch 5'.
    Clear 'Switch 6'.
    Clear 'Switch 7'.
    Clear 'Switch 8'.
    Clear 'Switch 9'.
    Clear 'Switch 10'.
    Clear 'Switch 11'.
    Change the deaths of Goliath Turret for Player 1: set to 1.
Trigger 14 (players: Player 1)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 4'.
Trigger 15 (players: Player 2)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 5'.
Trigger 16 (players: Player 3)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 6'.
Trigger 17 (players: Player 4)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 7'.
Trigger 18 (players: Player 5)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 8'.
Trigger 19 (players: Player 6)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 9'.
Trigger 20 (players: Player 7)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 10'.
Trigger 21 (players: Player 8)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 11'.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 2.
Trigger 22 (players: Player 8)
  Conditions:
    Player 1 has exactly 2 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 4'.
    Clear 'Switch 5'.
    Clear 'Switch 6'.
    Clear 'Switch 7'.
    Clear 'Switch 8'.
    Clear 'Switch 9'.
    Clear 'Switch 10'.
    Clear 'Switch 11'.
    Change the deaths of Goliath Turret for Player 1: set to 3.
Trigger 23 (players: Player 1)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 4'.
Trigger 24 (players: Player 2)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 5'.
Trigger 25 (players: Player 3)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 6'.
Trigger 26 (players: Player 4)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 7'.
Trigger 27 (players: Player 5)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 8'.
Trigger 28 (players: Player 6)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 9'.
Trigger 29 (players: Player 7)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 10'.
Trigger 30 (players: Player 8)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 12' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 11'.
    Wait 0 ms.
    Set 'Switch 3'.
    Change the deaths of Goliath Turret for Player 1: set to 6.
Trigger 31 (players: Player 8)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 12' is set.
  Actions:
    Preserve the trigger.
    Set 'Switch 11'.
    Wait 0 ms.
    Set 'Switch 3'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 5.
Trigger 32 (players: Player 8)
  Conditions:
    Player 1 has exactly 5 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 6.
Trigger 33 (players: Player 1)
  Conditions:
    Player 1 has exactly 5 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 34 (players: Player 8)
  Conditions:
    Player 1 has exactly 6 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 13' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 12'.
    Change the deaths of Goliath Turret for Player 1: set to 9.
Trigger 35 (players: Player 8)
  Conditions:
    Player 1 has exactly 6 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 13' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 12'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 8.
Trigger 36 (players: Player 8)
  Conditions:
    Player 1 has exactly 8 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 9.
Trigger 37 (players: Player 1)
  Conditions:
    Player 1 has exactly 8 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 38 (players: Player 8)
  Conditions:
    Player 1 has exactly 9 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 14' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 13'.
    Change the deaths of Goliath Turret for Player 1: set to 12.
Trigger 39 (players: Player 8)
  Conditions:
    Player 1 has exactly 9 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 14' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 13'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 11.
Trigger 40 (players: Player 8)
  Conditions:
    Player 1 has exactly 11 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 12.
Trigger 41 (players: Player 1)
  Conditions:
    Player 1 has exactly 11 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 42 (players: Player 8)
  Conditions:
    Player 1 has exactly 12 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 15' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 14'.
    Change the deaths of Goliath Turret for Player 1: set to 15.
Trigger 43 (players: Player 8)
  Conditions:
    Player 1 has exactly 12 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 15' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 14'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 14.
Trigger 44 (players: Player 8)
  Conditions:
    Player 1 has exactly 14 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 15.
Trigger 45 (players: Player 1)
  Conditions:
    Player 1 has exactly 14 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 46 (players: Player 8)
  Conditions:
    Player 1 has exactly 15 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 16' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 15'.
    Change the deaths of Goliath Turret for Player 1: set to 18.
Trigger 47 (players: Player 8)
  Conditions:
    Player 1 has exactly 15 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 16' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 15'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 17.
Trigger 48 (players: Player 8)
  Conditions:
    Player 1 has exactly 17 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 18.
Trigger 49 (players: Player 1)
  Conditions:
    Player 1 has exactly 17 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 50 (players: Player 8)
  Conditions:
    Player 1 has exactly 18 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 17' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 16'.
    Change the deaths of Goliath Turret for Player 1: set to 21.
Trigger 51 (players: Player 8)
  Conditions:
    Player 1 has exactly 18 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 17' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 16'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 20.
Trigger 52 (players: Player 8)
  Conditions:
    Player 1 has exactly 20 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 21.
Trigger 53 (players: Player 1)
  Conditions:
    Player 1 has exactly 20 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 54 (players: Player 8)
  Conditions:
    Player 1 has exactly 21 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 18' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 17'.
    Change the deaths of Goliath Turret for Player 1: set to 24.
Trigger 55 (players: Player 8)
  Conditions:
    Player 1 has exactly 21 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 18' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 17'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 23.
Trigger 56 (players: Player 8)
  Conditions:
    Player 1 has exactly 23 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 24.
Trigger 57 (players: Player 1)
  Conditions:
    Player 1 has exactly 23 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 58 (players: Player 8)
  Conditions:
    Player 1 has exactly 24 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 19' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 18'.
    Change the deaths of Goliath Turret for Player 1: set to 27.
Trigger 59 (players: Player 8)
  Conditions:
    Player 1 has exactly 24 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 19' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 18'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 26.
Trigger 60 (players: Player 8)
  Conditions:
    Player 1 has exactly 26 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 27.
Trigger 61 (players: Player 1)
  Conditions:
    Player 1 has exactly 26 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 62 (players: Player 8)
  Conditions:
    Player 1 has exactly 27 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 20' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 19'.
    Change the deaths of Goliath Turret for Player 1: set to 30.
Trigger 63 (players: Player 8)
  Conditions:
    Player 1 has exactly 27 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 20' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 19'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 29.
Trigger 64 (players: Player 8)
  Conditions:
    Player 1 has exactly 29 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 30.
Trigger 65 (players: Player 1)
  Conditions:
    Player 1 has exactly 29 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 66 (players: Player 8)
  Conditions:
    Player 1 has exactly 30 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 21' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 20'.
    Change the deaths of Goliath Turret for Player 1: set to 33.
Trigger 67 (players: Player 8)
  Conditions:
    Player 1 has exactly 30 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 21' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 20'.
    Change the resources of Player 1: add 100 minerals.
    Change the deaths of Goliath Turret for Player 1: set to 32.
Trigger 68 (players: Player 8)
  Conditions:
    Player 1 has exactly 32 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 33.
Trigger 69 (players: Player 1)
  Conditions:
    Player 1 has exactly 32 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "Kill goal reached: 100 minerals."
Trigger 70 (players: Player 8)
  Conditions:
    Player 1 has exactly 33 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 21'.
    Clear 'Switch 3'.
    Change the deaths of Goliath Turret for Player 1: set to 2.
Trigger 71 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 72 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 73 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 74 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 75 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
```

</details>

## (d) An event handler: a unit at the beacon gives minerals

`tools/tests/data/langums/examples/d_beacon_minerals.l`:

```
// (d) An event handler: when a player brings a unit (Men) to "Beacon", the player gets 50 minerals and the unit goes to
// "Arena". preserve(): the trigger runs again each time (Preserve trigger). One plain classic trigger for each player.

fn main() {
  while (true) {
    poll_events();
  }
}

for <P> in (Player1, Player2, Player3, Player4, Player5, Player6, Player7, Player8) {
  bring(P, AtLeast, 1, Men, "Beacon") => {
    preserve();
    add_resource(P, Minerals, 50);
    move(Men, P, 1, "Beacon", "Arena");
    print("+50 minerals", P);
  }
}
```

Direct: 8 triggers, 8 handlers; switches: none; death counters: none; new strings: 1.

```
Trigger 3 (players: Player 1)
  Conditions:
    Player 1 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Change the resources of Player 1: add 50 minerals.
    Move 1 men of Player 1 at 'Beacon' to 'Arena'.
    Show this text to the current player: "+50 minerals"
Trigger 4 (players: Player 2)
  Conditions:
    Player 2 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Change the resources of Player 2: add 50 minerals.
    Move 1 men of Player 2 at 'Beacon' to 'Arena'.
    Show this text to the current player: "+50 minerals"
Trigger 5 (players: Player 3)
  Conditions:
    Player 3 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Change the resources of Player 3: add 50 minerals.
    Move 1 men of Player 3 at 'Beacon' to 'Arena'.
    Show this text to the current player: "+50 minerals"
Trigger 6 (players: Player 4)
  Conditions:
    Player 4 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Change the resources of Player 4: add 50 minerals.
    Move 1 men of Player 4 at 'Beacon' to 'Arena'.
    Show this text to the current player: "+50 minerals"
Trigger 7 (players: Player 5)
  Conditions:
    Player 5 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Change the resources of Player 5: add 50 minerals.
    Move 1 men of Player 5 at 'Beacon' to 'Arena'.
    Show this text to the current player: "+50 minerals"
Trigger 8 (players: Player 6)
  Conditions:
    Player 6 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Change the resources of Player 6: add 50 minerals.
    Move 1 men of Player 6 at 'Beacon' to 'Arena'.
    Show this text to the current player: "+50 minerals"
Trigger 9 (players: Player 7)
  Conditions:
    Player 7 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Change the resources of Player 7: add 50 minerals.
    Move 1 men of Player 7 at 'Beacon' to 'Arena'.
    Show this text to the current player: "+50 minerals"
Trigger 10 (players: Player 8)
  Conditions:
    Player 8 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Change the resources of Player 8: add 50 minerals.
    Move 1 men of Player 8 at 'Beacon' to 'Arena'.
    Show this text to the current player: "+50 minerals"
```

Runner: 61 triggers; switches: 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19; death counters: Player 1 Goliath Turret; new strings: 1.

<details><summary>The runner's triggers</summary>

```
Trigger 3 (players: Player 1)
  Conditions:
    'Switch 3' is not set.
    Player 1 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Set 'Switch 12'.
Trigger 4 (players: Player 2)
  Conditions:
    'Switch 3' is not set.
    Player 2 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Set 'Switch 13'.
Trigger 5 (players: Player 3)
  Conditions:
    'Switch 3' is not set.
    Player 3 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Set 'Switch 14'.
Trigger 6 (players: Player 4)
  Conditions:
    'Switch 3' is not set.
    Player 4 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Set 'Switch 15'.
Trigger 7 (players: Player 5)
  Conditions:
    'Switch 3' is not set.
    Player 5 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Set 'Switch 16'.
Trigger 8 (players: Player 6)
  Conditions:
    'Switch 3' is not set.
    Player 6 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Set 'Switch 17'.
Trigger 9 (players: Player 7)
  Conditions:
    'Switch 3' is not set.
    Player 7 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Set 'Switch 18'.
Trigger 10 (players: Player 8)
  Conditions:
    'Switch 3' is not set.
    Player 8 brings at least 1 men to 'Beacon'.
  Actions:
    Preserve the trigger.
    Set 'Switch 19'.
Trigger 11 (players: Player 8)
  Conditions:
    Player 1 has exactly 0 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 4'.
    Clear 'Switch 5'.
    Clear 'Switch 6'.
    Clear 'Switch 7'.
    Clear 'Switch 8'.
    Clear 'Switch 9'.
    Clear 'Switch 10'.
    Clear 'Switch 11'.
    Change the deaths of Goliath Turret for Player 1: set to 1.
Trigger 12 (players: Player 1)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 4'.
Trigger 13 (players: Player 2)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 5'.
Trigger 14 (players: Player 3)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 6'.
Trigger 15 (players: Player 4)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 7'.
Trigger 16 (players: Player 5)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 8'.
Trigger 17 (players: Player 6)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 9'.
Trigger 18 (players: Player 7)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 10'.
Trigger 19 (players: Player 8)
  Conditions:
    Player 1 has exactly 1 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 11'.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 2.
Trigger 20 (players: Player 8)
  Conditions:
    Player 1 has exactly 2 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 4'.
    Clear 'Switch 5'.
    Clear 'Switch 6'.
    Clear 'Switch 7'.
    Clear 'Switch 8'.
    Clear 'Switch 9'.
    Clear 'Switch 10'.
    Clear 'Switch 11'.
    Change the deaths of Goliath Turret for Player 1: set to 3.
Trigger 21 (players: Player 1)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 4'.
Trigger 22 (players: Player 2)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 5'.
Trigger 23 (players: Player 3)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 6'.
Trigger 24 (players: Player 4)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 7'.
Trigger 25 (players: Player 5)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 8'.
Trigger 26 (players: Player 6)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 9'.
Trigger 27 (players: Player 7)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 10'.
Trigger 28 (players: Player 8)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 12' is not set.
  Actions:
    Preserve the trigger.
    Set 'Switch 11'.
    Wait 0 ms.
    Set 'Switch 3'.
    Change the deaths of Goliath Turret for Player 1: set to 6.
Trigger 29 (players: Player 8)
  Conditions:
    Player 1 has exactly 3 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 12' is set.
  Actions:
    Preserve the trigger.
    Set 'Switch 11'.
    Wait 0 ms.
    Set 'Switch 3'.
    Change the resources of Player 1: add 50 minerals.
    Move 1 men of Player 1 at 'Beacon' to 'Arena'.
    Change the deaths of Goliath Turret for Player 1: set to 5.
Trigger 30 (players: Player 8)
  Conditions:
    Player 1 has exactly 5 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 6.
Trigger 31 (players: Player 1)
  Conditions:
    Player 1 has exactly 5 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "+50 minerals"
Trigger 32 (players: Player 8)
  Conditions:
    Player 1 has exactly 6 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 13' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 12'.
    Change the deaths of Goliath Turret for Player 1: set to 9.
Trigger 33 (players: Player 8)
  Conditions:
    Player 1 has exactly 6 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 13' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 12'.
    Change the resources of Player 2: add 50 minerals.
    Move 1 men of Player 2 at 'Beacon' to 'Arena'.
    Change the deaths of Goliath Turret for Player 1: set to 8.
Trigger 34 (players: Player 8)
  Conditions:
    Player 1 has exactly 8 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 9.
Trigger 35 (players: Player 2)
  Conditions:
    Player 1 has exactly 8 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "+50 minerals"
Trigger 36 (players: Player 8)
  Conditions:
    Player 1 has exactly 9 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 14' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 13'.
    Change the deaths of Goliath Turret for Player 1: set to 12.
Trigger 37 (players: Player 8)
  Conditions:
    Player 1 has exactly 9 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 14' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 13'.
    Change the resources of Player 3: add 50 minerals.
    Move 1 men of Player 3 at 'Beacon' to 'Arena'.
    Change the deaths of Goliath Turret for Player 1: set to 11.
Trigger 38 (players: Player 8)
  Conditions:
    Player 1 has exactly 11 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 12.
Trigger 39 (players: Player 3)
  Conditions:
    Player 1 has exactly 11 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "+50 minerals"
Trigger 40 (players: Player 8)
  Conditions:
    Player 1 has exactly 12 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 15' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 14'.
    Change the deaths of Goliath Turret for Player 1: set to 15.
Trigger 41 (players: Player 8)
  Conditions:
    Player 1 has exactly 12 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 15' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 14'.
    Change the resources of Player 4: add 50 minerals.
    Move 1 men of Player 4 at 'Beacon' to 'Arena'.
    Change the deaths of Goliath Turret for Player 1: set to 14.
Trigger 42 (players: Player 8)
  Conditions:
    Player 1 has exactly 14 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 15.
Trigger 43 (players: Player 4)
  Conditions:
    Player 1 has exactly 14 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "+50 minerals"
Trigger 44 (players: Player 8)
  Conditions:
    Player 1 has exactly 15 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 16' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 15'.
    Change the deaths of Goliath Turret for Player 1: set to 18.
Trigger 45 (players: Player 8)
  Conditions:
    Player 1 has exactly 15 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 16' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 15'.
    Change the resources of Player 5: add 50 minerals.
    Move 1 men of Player 5 at 'Beacon' to 'Arena'.
    Change the deaths of Goliath Turret for Player 1: set to 17.
Trigger 46 (players: Player 8)
  Conditions:
    Player 1 has exactly 17 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 18.
Trigger 47 (players: Player 5)
  Conditions:
    Player 1 has exactly 17 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "+50 minerals"
Trigger 48 (players: Player 8)
  Conditions:
    Player 1 has exactly 18 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 17' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 16'.
    Change the deaths of Goliath Turret for Player 1: set to 21.
Trigger 49 (players: Player 8)
  Conditions:
    Player 1 has exactly 18 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 17' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 16'.
    Change the resources of Player 6: add 50 minerals.
    Move 1 men of Player 6 at 'Beacon' to 'Arena'.
    Change the deaths of Goliath Turret for Player 1: set to 20.
Trigger 50 (players: Player 8)
  Conditions:
    Player 1 has exactly 20 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 21.
Trigger 51 (players: Player 6)
  Conditions:
    Player 1 has exactly 20 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "+50 minerals"
Trigger 52 (players: Player 8)
  Conditions:
    Player 1 has exactly 21 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 18' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 17'.
    Change the deaths of Goliath Turret for Player 1: set to 24.
Trigger 53 (players: Player 8)
  Conditions:
    Player 1 has exactly 21 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 18' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 17'.
    Change the resources of Player 7: add 50 minerals.
    Move 1 men of Player 7 at 'Beacon' to 'Arena'.
    Change the deaths of Goliath Turret for Player 1: set to 23.
Trigger 54 (players: Player 8)
  Conditions:
    Player 1 has exactly 23 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Wait 0 ms.
    Change the deaths of Goliath Turret for Player 1: set to 24.
Trigger 55 (players: Player 7)
  Conditions:
    Player 1 has exactly 23 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Show this text to the current player: "+50 minerals"
Trigger 56 (players: Player 8)
  Conditions:
    Player 1 has exactly 24 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 19' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 18'.
    Change the deaths of Goliath Turret for Player 1: set to 26.
Trigger 57 (players: Player 8)
  Conditions:
    Player 1 has exactly 24 deaths of Goliath Turret.
    'Switch 2' is not set.
    'Switch 19' is set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 18'.
    Change the resources of Player 8: add 50 minerals.
    Move 1 men of Player 8 at 'Beacon' to 'Arena'.
    Show this text to the current player: "+50 minerals"
    Change the deaths of Goliath Turret for Player 1: set to 26.
Trigger 58 (players: Player 8)
  Conditions:
    Player 1 has exactly 26 deaths of Goliath Turret.
    'Switch 2' is not set.
  Actions:
    Preserve the trigger.
    Clear 'Switch 19'.
    Clear 'Switch 3'.
    Change the deaths of Goliath Turret for Player 1: set to 2.
Trigger 59 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 60 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 61 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 62 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
Trigger 63 (players: Player 8)
  Conditions:
    Always.
  Actions:
    Preserve the trigger.
    Wait 0 ms.   (x63)
```

</details>
