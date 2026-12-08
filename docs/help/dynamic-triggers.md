# Dynamic triggers

Dynamic triggers are the second page of Classic triggers, for a classic map. You make them from blocks, as in the
Triggers workspace. StarDraft writes them as a program in the LangUMS language and builds that program into classic
triggers each time you save the map. Click `</>` to see the LangUMS text of the blocks, or the classic triggers that a
save makes.

## The list at the left {#list}

The list has three parts:

- **Definitions**: the functions, the global variables, the constants and the unit properties of the program.
- **On map start**: the actions that run one time, when the map starts.
- **Triggers**: the triggers, and the blocks of LangUMS text.

Use **Add a trigger**, **Add a definition...** or **Import a .l file...** at the top, or select a part of the list to
see its New buttons. Drag a block to move it in its part. F2 renames the selected block, and Delete deletes it.

## Triggers {#triggers}

A trigger has conditions and actions. It runs one time, as a classic trigger does; select **Preserve trigger** to run
it each time its conditions are true. **Players** sets the players that run it.

**For each**, next to Preserve trigger, makes one trigger for each item of a list (for example, each player from Player
1 to Player 6). The conditions, the actions and the players of the trigger can use the loop variable.

## Actions that hold actions {#containers}

- **For each** puts its actions into the trigger one time for each item of its lists. Each list has a loop variable,
  for example `U` in "For each U in Terran Marine, Zerg Zergling". The index variable counts the items from 1.
- **If** runs its actions when its condition is true. Add Else (right-click the If) for the actions when the condition
  is not true.
- **While** runs its actions again while its condition is true.

Drag an action into these blocks or out of them. Click the arrow to fold them.

A list of For each has one kind: players (also the forces), locations, unit types, numbers, texts, resources, score
types, comparisons, orders, switches, alliance states, AI scripts, unit values, sounds or unit properties. Click the
items to select them. A loop variable goes into the values of its kind: `U` into a unit type, `R` of a list of resources
into a resource. Right-click a list of locations and select **Select on the map...** to add a location.

## Variables and values {#values}

- A **global variable** keeps a number for the whole game. Its default value is a number, true, false or a constant. A
  size of more than 1 makes an array: `kills[Player1]` is one of its values.
- A **constant** is a name for a value that does not change, for example `WAVE_SIZE` for 4.
- **New variable** makes a variable for the actions after it in the same list.
- **Set a variable** changes a variable: to a value, plus, minus, times or divided by a value, or plus 1 or minus 1.

A number can be a calculation with names: `count + WAVE_SIZE`, `waves * 2`, `random()` (0 to 255). A condition of If or
While can compare values: `n < 128 && waves < 10`. `is_present(Player1)` is true when Player 1 is in the game.

Some numbers must be known when the map is built: the numbers of conditions, Wait, a talking portrait's time, a
leaderboard's goal and Modify units' percent. They can use constants and the loop and index variables of For each, but not
variables.

## Functions {#functions}

A function is a list of actions with a name. **Run a function** runs it. Each parameter of a function has a kind:

- **player**, **location**, **unit type**, **number** or **text**: its value is known when the map is built.
- **variable**: a value of the game. The function can change it.

**Return** ends the function. Return with a value gives that value to the place that ran the function, for example
`var n = get_count(wave)`.

## On map start {#on-map-start}

The actions of On map start run one time when the map starts. Then the program checks the triggers again and again. If
your actions run the waiting triggers themselves (**Run the waiting triggers** in a While), the program does not add
this loop.

## Plain triggers and the program runner {#runner}

A trigger whose values are all known when the map is built becomes plain classic triggers. Its functions can be in it
too, when they use only known values. Variables, Wait, If, While and Return need LangUMS's program runner: a warning on
the trigger tells why. The runner adds triggers that Player 8 owns, so Player 8 must be a computer player with a unit on
the map: when it is not, click **Fix** next to the warning at the top of the page. The line there always shows how many
triggers a save puts into the map.

## Timers {#timers}

**Wait** is the classic Wait action: while it waits, the other triggers of its player do not run. To wait without
stopping triggers, use a timer:

- **Start a timer** (an action) gives the timer its time in seconds. **Stop a timer** stops it.
- **Timer ends** (a condition) is true for one trigger cycle when the time is over. **Timer runs** is true while it
  counts.

A timer is a death counter of Player 8 that the map does not use. StarDraft adds two triggers for each timer, which
count it down, and hyper triggers, which run the triggers every 2 frames. A second is 12 trigger cycles at the Fastest
game speed. Player 8 must be in the game (see above).

## Import a .l file {#import}

Import reads a LangUMS file and makes blocks from its parts. The comment lines right above a part give its name and
comment. A part that the blocks cannot have, for example a location that the map does not have, stays as a block of
LangUMS text. Its text is the same as in the file.

The blocks do not have: a text joined with `+` in a repeat, local arrays, `else if` and `#undef`. Use a block of
LangUMS text for them.

## Sources and credits {#sources-and-credits}

- LangUMS, the language and its compiler, by Alexander Dzhoganov (MIT license): <https://github.com/LangUMS/langums>.
  StarDraft builds it into the program; `third_party/langums/README.md` in the source lists its changes.
