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
