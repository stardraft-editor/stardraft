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
