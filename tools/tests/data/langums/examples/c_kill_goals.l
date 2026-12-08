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
