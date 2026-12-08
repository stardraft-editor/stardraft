// (e) The parts of LangUMS that the Dynamic triggers blocks have: a constant, global variables, unit properties, a
// function with a template parameter, On map start with Wait, and triggers with If, While and Run a function.

#define WAVE_SIZE 4

// The waves that the players started
global waves = 0;
global kills[8];

unit Veteran {
  HitPoints = 100,
  Invincible = true
}

// Creates a wave for a player and tells the player
fn spawn_wave<Who>(Who, count) {
  spawn(TerranMarine, Who, count + WAVE_SIZE, AnyLocation, Veteran);
  print("A wave comes", Who);
  if (count > 10) {
    return;
  }
  waves++;
}

fn main() {
  print("Get ready");
  sleep(3000);
  set_countdown(60);
}

// Wave
for <P> in (Player1, Player2) {
  countdown(AtMost, 0) => {
    var n = random();
    if (n < 128 && waves < 10) {
      spawn_wave(P, waves * 2);
    } else {
      add_resource(P, Minerals, 50);
    }
    while (n > 200) {
      n--;
    }
    set_countdown(60);
  }
}

// Bonus
bring(Player1, AtLeast, 10, TerranMarine, AnyLocation) => {
  preserve();
  add_score(Player1, Custom, 1);
  show_leaderboard_goal("Bonus", Points, 20, Custom);
}
