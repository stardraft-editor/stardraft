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
