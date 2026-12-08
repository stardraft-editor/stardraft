# Research: campaign projects (1.0)

Status: research, 2026-12-07. Nothing in this file is tested in a game. "Verified" means: seen in a source file or a
primary page. "Unverified" means: a forum report, a third-party reimplementation, or a conclusion.

Goal: a mapper keeps all maps of a custom campaign in one project, in order, and makes branching campaigns (a decision
in one map changes the next map). The campaign must play in StarCraft: Remastered (1.23+), in the classic 1.16.1 game,
and in Cosmonarchy BW (CMBW, a 1.16.1 mod).

## Summary

1. **Set next scenario (action 41)** is single player only. It holds a file name. After a Victory (and also after a
   Defeat, when a Defeat trigger sets it), the game loads that file instead of going back to the menu. Blizzard and the
   community made branches with **one map file for each branch**. There is no other carry-over in the vanilla game.
2. **The folder.** In 1.16.1 the strongest evidence is: the name is found in the **folder of the current map**.
   Remastered had a regression in 2019 (the next map did not load); one 2021 post says that it works only from
   `Maps\Campaign`. Not verified. This is the first in-game test.
3. **Cosmonarchy has a real campaign system** (since 2026-08): a `manifest.yml` for each campaign in
   `Maps\CMBW-Root\CMBW-maps\campaign\<name>\`, a mission list with description, background picture and music for each
   mission (this is the "interlude" feature from the feedback), unlock rules, and **saved variables ("banks") that go
   from one map to the next**. StarDraft can write this manifest, and for CMBW the build needs no map copies.
4. **Important defect in the branch design for CMBW:** the default counter units (Cantina 181 and the "unused" ids) are
   **real units in CMBW** (181 is "Zerg Irulant Ivoa", 91 "Terran Wyvern", and so on). Their deaths change in play. For
   CMBW, use a bank variable, not a death counter.
5. **One output for both vanilla games is possible**: a VER 205 Brood War map with STR strings opens in 1.16.1 and in
   Remastered. A map that needs STRx, Remastered colors (CRGB ids 12 to 21) or other Remastered-only data can only be
   a Remastered map.
6. **EUD maps**: in Remastered an EUD map ends in Defeat on the score screen, so Set next scenario does not continue
   (forum report, secondhand). Keep the rule "outcomes are for classic maps only".

## Decisions (the owner, 2026-12-08)

- Targets for 1.0: **Remastered** and **Classic** (1.16.1 and Remastered). One target for each campaign.
- Branches: one copy of a map for each outcome, with Set next scenario pointed at the correct copy (as Blizzard did).
- **No Cosmonarchy campaign support yet**: no `manifest.yml`, no bank variables, no CMBW target. A Cosmonarchy map
  stops the build, so a mod's unit type is never a counter. The Cosmonarchy mission list that shows the branches that
  the player did not take is not an issue.

Built on branch `dev/campaign-projects` (the old branch's 5 commits, then the targets and the checks): see
`docs/spec/projects.md` PRJ-87 and PRJ-105 to PRJ-112.

## What exists now

| Part | Where | State |
|---|---|---|
| Campaign file | `include/stardraft/campaign.h`, `src/campaign.cpp` | `campaign.json` version 2: name, target, source and output folders, ordered map list, decisions. Version 1 files open. |
| Campaign window | `apps/editor/core/views_campaign.inc` | Target dropdown; add, move, take out, open, copy data or terrain; decisions; Check the campaign, Build the campaign, the list of the checks' results. Menu hidden. |
| CLI | `apps/cli/tools.inc`, `apps/cli/main.cpp` | `campaign-new`, `campaign`, `campaign-apply` (`set_target`, decisions), `campaign-build [--check]`. |
| Spec | `docs/spec/projects.md` PRJ-87 to PRJ-94, PRJ-105 to PRJ-112 | The targets, the build, the checks. |
| Outcomes and build | `docs/dev/campaign-outcomes.md`, `src/campaign_build.cpp`, `include/stardraft/campaign_build.h`, `tools/tests/campaign_test.cpp` | Copies for each outcome, both targets, the checks; outcome rows on the Classic triggers page. |
| CMBW CRIG commands | `src/mods/cmbw_crigs.inc`, `cmbw_crig_docs.inc` | Already knows `var`, `bank_link_var`, `bank_clear`, `complete_mission`, `campaign_link_var`, `campaign_clear`. |
| 1.16.1 save rule | `docs/spec/formats.md` FMT-25, `docs/spec/mods.md` MOD-17 | A Remastered map is written as VER 205 in Cosmonarchy mode only. |

The branch design: each decision is a death counter (default Cantina, Player 8; value 1 for outcome A, 2 for B). The
build writes `<map>_X.scx` for each outcome that a map carries (at most 8), adds a first trigger that sets the counters,
and points each Set next scenario at the correct copy. Its one open question is the folder (see question 1).

## 1. Set next scenario: how it works

| Fact | Source | State |
|---|---|---|
| Action 41, "Set Next Scenario(Text) (Single player only)". | [Scenario.chk, Staredit Network wiki](https://wiki.staredit.net/wiki/Scenario.chk) | Verified (format doc) |
| The text is a file name with extension, for example `Zerg02.scx`. Missions can go in any order. | [Swapping campaign files, SEN topic 17801 (2019)](https://staredit.net/topic/17801/) | Forum, consistent with Blizzard's files |
| A Defeat trigger that sets the same map makes the mission restart. | [SEN topic 18281 (2021)](https://staredit.net/topic/18281/) | Forum |
| A renamed file breaks the chain: the game gives an error when the next file is not found. The fix was to rename the file back. | [Fan campaign listing, SEN topic 18259 (2021)](https://staredit.net/topic/18259/1/) | Forum |
| The game keeps the name in a 32-byte buffer (`g_next_scenario_filename`, 1.16.1 address 0x0057F246), so at most 31 characters. | `BW/bwdata.h` in ~/devel/Cosmonarchy-GPTP | Source, not tested |
| CMBW (not in a campaign): the next file is `<folder of the current map>\<text>`. | `hooks/campaign.cpp` in Cosmonarchy-GPTP (`load_standalone_scenario`) | Source (the mod's own rule, which replaces the game's function at 0x004DC320) |
| A 1.16.1 reimplementation: "the results screen offers Continue to the next map from the same folder". | [open1161HD release v1.1.2](https://github.com/nikoltu/open1161HD-android-native/releases/tag/v1.1.2) | Third party |
| Blizzard's own Enslavers II episodes (1999) went into `StarCraft\Maps\Campaign\`, with placeholder files such as `(1)Episode04a.scx` / `(1)Episode04b.scx` that the downloads overwrote. | [Enslavers II ep. 4](https://classic.battle.net/scc/OS/enslavers4.shtml), [ep. 5](https://classic.battle.net/scc/OS/enslavers5.shtml), [ep. 2](https://classic.battle.net/scc/OS/enslavers2.shtml) | Primary (Blizzard pages) |

Conclusion (unverified): in 1.16.1 the name is relative to the folder of the current map. All files of a campaign must
be in one folder. A name with a subfolder ("sub\map.scx") is not known to work. File names with spaces and
apostrophes work in CMBW campaigns (`01. Clenched Fist.scx`, `Butcher's Ballad`).

Flow: Victory (or Defeat) → score screen → the game loads the next file and shows its mission briefing (MBRF) → play.
With no next scenario, the game goes back to the menu.

Remastered:

- May to June 2019: many reports that the next map does not load; the game goes back to the campaign selection screen.
  This happened with maps in `Documents\StarCraft\Maps` and in the install folder, and from "Custom maps". No fix is
  confirmed in that thread (locked 2020).
  [Load next level triggers not working](https://us.forums.blizzard.com/en/starcraft/t/load-next-level-triggers-not-working-update/176),
  [Map editor not saving anymore p. 2](https://us.forums.blizzard.com/en/starcraft/t/map-editor-not-saving-anymore/112?page=2)
- March 2021: "Campaigns need to be in the Campaign folder to progress from one mission to the next" (`Starcraft\Maps\Campaign`).
  [Is there additional content for Remastered](https://us.forums.blizzard.com/en/starcraft/t/is-there-additional-content-for-remastered/1687). Unverified.
- 2021, secondhand from SEN: an EUD map cannot get the victory screen in Remastered, thus "you will NEVER be able to
  use the Set Next Scenario action".
  [One EUD Trigger => Defeat screen](https://us.forums.blizzard.com/en/starcraft/t/one-eud-trigger-defeat-screen-in-scoreboard-im-sad/2271)
- A Remastered campaign of 2026 (The Schism of Valoria) gives each map as a separate download. It does not say if the
  maps chain. [SEN topic 18840](https://staredit.net/topic/18840/)

Multiplayer: the action does nothing. Not tested: a 1-player map started from Multiplayer > Local PC.

## 2. How campaigns carry state between maps

Vanilla StarCraft has no memory between maps. The known methods:

| Method | Example | Notes |
|---|---|---|
| **One map file for each branch** | Brood War Terran mission 4 "Assault on Korhal": destroy the Nuclear Silos → "Emperor's Fall (Birds of War)" with Battlecruisers; destroy the Physics Labs → "Emperor's Fall (Ground Zero)" with Nukes. [Walkthrough](https://gamerwalkthroughs.com/starcraft-brood-war-remastered/assault-on-korhal/) | Verified (Blizzard campaign). Two triggers, each with its own Set next scenario. |
| Same, in a Blizzard custom campaign | Enslavers II (Dark Vengeance, 1999): 4a/4b and 5A/5B files, picked by earlier choices. [ep. 4](https://classic.battle.net/scc/OS/enslavers4.shtml), [ep. 5](https://classic.battle.net/scc/OS/enslavers5.shtml) | Verified. Enslavers I has one branch too (aid the Protoss or kill the Cerebrate; "The Final Blow" or "Assault on Aiur"). [Wikibooks](https://en.wikibooks.org/wiki/StarCraft/Enslavers) |
| Copies per combination | Several decisions multiply the copies. | The branch design: at most 8 copies of a map. |
| Bank variables (CMBW only) | `campaign_link_var <var> <default>` links a trigger variable to a file `banks\campaign_progress\<campaign>.bank` (JSON) in the install. Values stay after the game. `var` reads and sets it. | Verified in Cosmonarchy-GPTP: `systems/triggers/trigger_vars.cpp`, `systems/triggers/triggers.cpp`. |
| Score, resources, units | Not carried by the game. The custom score shows on the score screen only. | — |

## 3. Remastered specifics

- Map folders: `Documents\StarCraft\Maps` (made by Remastered) and `<install>\Maps`. Which folders the Custom game list
  shows, and from which folder Set next scenario works, is not verified.
  [Moving SC folders](https://us.forums.blizzard.com/en/starcraft/t/moving-sc-and-scii-folders-from-my-documents-to-program-files/2185)
- No custom campaign launcher, no mod folder, no interlude screens for custom maps. The Blizzard campaign screens use
  files in the game data (`Rez\EstR##X.txt` splash screens, `GluHist` mission list), which a map cannot change.
  [SEN topic 17801](https://staredit.net/topic/17801/)
- StarEdit was removed in 1.23.0 (2019-07-09); Blizzard points to SCMDraft 2.
  [Patch 1.23.0 notes](https://us.forums.blizzard.com/en/starcraft/t/patch-1-23-0-notes/323)
- Remastered reads VER 59, 63, 64, 205 and 206 maps. STRx and CRGB colors 12 to 21 are Remastered features.
  [Scenario.chk](https://wiki.staredit.net/wiki/Scenario.chk)
- No Remastered patch note was found that fixes Set next scenario. Unverified either way.

## 4. 1.16.1 and Cosmonarchy specifics

- Vanilla 1.16.1: maps in `<install>\Maps`. Blizzard's own custom campaigns went into `Maps\Campaign`. Custom campaigns
  are spread as zip files of `.scx` maps with a readme; mods use MPQDraft/FireGraft or a launcher.
  [Fan campaign listing](https://staredit.net/topic/18259/1/), [Fraud's Club modding guide](https://www.fraudsclub.com/starcraft/modding-starter-guide/)
- Cosmonarchy (verified in ~/devel/Cosmonarchy-GPTP, commits 2026-08-14 to 2026-09-03, and in the mod's install):
  - The map folder is `Maps\CMBW-Root\CMBW-maps` (config `default-map-directory`).
  - Campaigns: `Maps\CMBW-Root\CMBW-maps\campaign\<folder>\manifest.yml` (`CampaignManager.cpp`). Five campaigns ship
    with it (Butcher's Ballad, Day of Blood, Proving Grounds, Sovereign Saga, The Lost Gods).
  - Manifest fields: `name`, `description`, `author`, `background` (a PCX, relative to the folder or from the MPQs),
    `mission_select_type` (`ComboBox` or `ListBox`), `missions`: `name`, `filename`, `subtitle`, `description`,
    `background`, `music`, `when` (unlock rule: a mission name, a list = AND, `{and: [...]}`, `{or: [...]}`, or
    `{bank, var}`). Mission files must be inside the campaign folder and must exist.
  - The mission screen (description, picture, music) shows when the player picks a mission from the list. **After a
    Victory, the next mission loads at once**, with no mission screen (`hooks/campaign.cpp`). So the interlude is the
    mission select screen, not a screen between maps.
  - In a campaign, Set next scenario text must equal a manifest `filename` (compared as a path; exact text is safest),
    and that mission must be unlocked; else the player goes back to the campaign screen with an error. With no Set next
    scenario, a Victory goes to the next unlocked mission that is not completed.
  - A mission is completed only by the CRIG action `complete_mission`. A Victory does not do it.
  - Unit ids: `mpq\arr\units.txt` has 3002 names; ids 91, 119, 121, 145, 153, 158, 161 and 181 are real units. CMBW
    maps use no EUD (MOD-15).

## 5. Other editors and tools

- StarEdit and SCMDraft 2: one map at a time. Set next scenario has a file browser. No campaign file, no build. Not
  verified for SCMDraft's newest version.
- LangUMS (a compiler for UMS maps) has `set_next_scenario(Text)`, single player only.
  [LangUMS](https://github.com/LangUMS/langums)
- EUD Editor and euddraft: EUD maps, so no Set next scenario in Remastered (see above).
- StarCraft II remakes (Mass Recall, campaign launchers) use the SC2 engine. Not applicable.
- The only packaging format worth support: **the Cosmonarchy `manifest.yml`**. For vanilla, a zip of a folder of maps
  with a readme is the norm.

## 6. Differences that matter for one campaign on both games

| Item | 1.16.1 | Remastered | Rule for a "both" build |
|---|---|---|---|
| VER | 59, 63, 205 | also 64, 206 | Write VER 205 (Brood War). |
| Strings | STR, 16-bit offsets, table ≤ 65535 bytes | STR or STRx | STR only. A map that needs STRx cannot be "both" (AST-53, AST-63). |
| Colors | COLR | CRGB, colors 12–21 | CRGB is allowed (1.16.1 ignores it, per wiki); warn that 1.16.1 shows COLR colors. Unverified. |
| Terrain | 1.16.1 tiles | the same tile sets (VX4EX is a file format change) | Check for tiles past 1.16.1's ranges (see MOD-76 area). Unverified for vanilla. |
| Sounds | WAV | WAV; OGG not verified | Warn for anything but WAV. Unverified. |
| Unit limit | 1700 (vanilla), 4095 in CMBW (MOD-16) | 1700 (not verified) | Use the vanilla limit. |
| EUD | works with a launcher only | works, but breaks Set next scenario | Not allowed in a campaign map. |
| Next scenario folder | folder of the current map (strong evidence) | unclear (maybe `Maps\Campaign`) | Put all output maps in one folder; test. |

## Recommended design

### The campaign project stores

`campaign.json` version 2 (no migration needed, see the project rule on back-compat):

```json
{
  "version": 2,
  "name": "Rebellion",
  "author": "...",
  "description": "...",
  "target": "remastered | classic",
  "source": "source",
  "output": "output",
  "maps": [
    {"file": "Mission 1.scx", "title": "Mission 1", "subtitle": "...", "description": "...",
     "background": "images/m1.pcx", "music": ""}
  ],
  "decisions": [
    {"name": "Weapon", "map": "Mission 1.scx", "outcomes": ["Battlecruiser", "Nuke"],
     "counter": {"unit": 181, "player": 7}}
  ]
}
```

- `maps` keep the branch's list (ordered, files in `source`). The text fields are used only for CMBW (manifest) and the
  readme. `target` selects the build; one campaign has one target. "classic" means a map that plays in both vanilla
  games.
- `decisions` as in the branch design. For CMBW, `counter` is ignored; the decision is a bank variable named after the
  decision.

### The build

| Target | Output folder | What it writes |
|---|---|---|
| Remastered | `output` (the mapper can point it at a folder in a Maps folder) | Each map, and copies `<map>_X.scx` for outcomes (the branch build). Maps keep their VER. |
| Classic (both games) | same | As Remastered, plus: VER 205, STR only, and a check that stops on Remastered-only data. |
| Cosmonarchy | `<CMBW install>\Maps\CMBW-Root\CMBW-maps\campaign\<name>\` or `output` | Each map once (no copies), VER 205 (MOD-17), `manifest.yml` from the campaign fields, the pictures and music files. Outcome rows become CRIG lines. |

Checks for every target (checker messages, before writing):

- A Set next scenario text names a file that the build writes (exact text, with `.scx`).
- The text is at most 31 characters (the 32-byte buffer). Shorter names in the copies (`_B`) count.
- No two maps differ only in case.
- No EUD in a campaign map.
- A map other than the last has a Set next scenario on its Victory path (branch design's warning).
- Classic target: STR fits in 16 bits, no CRGB-only colors in use, no non-WAV sounds (unverified rules, flag them as
  warnings until tested).
- CMBW target: each map has `complete_mission` before its Victory (warning), and a mission that a Set next scenario
  names has no `when` rule that can be false at that time (warning).

### Outcomes

- Vanilla targets: the branch design (death counter, copies, first trigger, rewritten Set next scenario). Keep it.
  Change the default counter search so that it checks the game data of the target: for vanilla the "unused" ids are
  safe; for CMBW they are not.
- CMBW target: no copies. The decision is a bank variable:
  - first trigger of the map that sets it, and of each map that reads it: CRIG `campaign_link_var <decision> 0`;
  - "Next map: Mission 2, outcome Nuke" becomes CRIG `var <decision> = 2` plus Set next scenario `Mission 2.scx`;
  - "Outcome of Weapon is Nuke" becomes CRIG condition `var <decision>` with quota "exactly 2" (the exact quota syntax
    must be checked in `trigger_parser.cpp` before the build writes it).
  - A branch that goes to a different map (not a variant of one map) uses the manifest `when: {bank, var}`... but
    `when` is a truth test of the value (nonzero), so a branch map needs one variable per outcome, or the build uses
    only Set next scenario. Recommend: Set next scenario only; no `when` on branch maps.
  - The mission list shows every mission, also the branch that the player did not take. Accept this for 1.0, or use
    `when` with one bank var per outcome. Decide with the user.

### How a mapper tests a campaign

- **Play one map**: Single player > Custom game > Use map settings, from the output folder. The counter is 0 ("no
  outcome") in a source map; "Build the variant…" writes one copy for one outcome.
- **Play the chain**: build into the folder that the in-game tests below confirm (for Remastered maybe
  `Maps\Campaign\<name>`), start map 1, win, check that map 2 (the right copy) loads.
- **Cheat for speed**: the map's own debug trigger (or `operation cwal` / `there is no cow level`: the cheat ends the
  mission in Victory in the original campaigns; whether it follows Set next scenario in a custom map is unverified).
- **CMBW**: Single player > Campaigns, select the campaign, play mission 1. Reset progress with the mission screen's
  reset button.
- StarDraft's own tests: `campaign_test` (the branch) plus a test for each target's output (VER, STR, manifest text).
  No game needed.

## Risks and in-game tests

Each test uses two small maps, `A.scx` and `B.scx`. A has one trigger: "Always: Set next scenario `B.scx`; Victory".
B shows a text message "B loaded". Single player, Use map settings.

| # | Question | Game | Steps | Pass |
|---|---|---|---|---|
| T1 | Same folder works? | 1.16.1 vanilla | Put A and B in `Maps\Test\`. Custom game > A. | B loads. |
| T2 | Same folder, Remastered, Documents | SC:R 1.23+ | Put A and B in `Documents\StarCraft\Maps\Test\`. Custom game > A. | B loads. If not: note where the game goes. |
| T3 | Remastered, install Maps\Campaign | SC:R | Put A and B in `<install>\Maps\Campaign\Test\` and then in `<install>\Maps\Campaign\`. | Record which works. |
| T4 | Root Maps folder only | both | A in `Maps\Test\`, B only in `Maps\`. | Records if the game also looks in `Maps\`. |
| T5 | Subfolder in the text | both | Text `Sub\B.scx`, B in `Maps\Test\Sub\`. | Records if relative paths work. |
| T6 | Long name | both | Rename B to a 40-character name, text to match. | Records the length limit (31 expected). |
| T7 | Spaces, apostrophe, case | both | B = `02. Bob's Map.scx`; then the text in lower case. | Records space and case rules. |
| T8 | Defeat path | both | A: "Always: Set next scenario `A.scx`; Defeat". | A restarts. |
| T9 | VER 205 in both | both | Build A and B with the Classic target, run T1 and T2. | Same result as with maps saved by SCMDraft. |
| T10 | Counter value | both | A sets nothing; B: "Deaths: Player 8 has exactly 0 of Cantina → text". Copy B_B with first trigger "Set deaths Cantina P8 to 2" and a condition on 2. | The right text shows; the first trigger runs before others. |
| T11 | Multiplayer > Local PC | SC:R | Start A as a 1-player game from Local PC. | Records if B loads (expected: no). |
| T12 | EUD map | SC:R | Add one EUD condition to A. | Records if B loads (expected: no). |
| T13 | CMBW campaign (later: no CMBW target in 1.0) | CMBW | Build A and B with the CMBW target into `campaign\Test\`. Campaigns > Test > A. | B loads; `banks\campaign_progress\test.bank` has the var after A. |
| T14 | CMBW var round trip (later: no CMBW target in 1.0) | CMBW | A: `campaign_link_var weapon 0`, `var weapon = 2`; B: `campaign_link_var weapon 0`, condition `var weapon` exactly 2 → text. | The text shows in B. |
| T15 | Cheat victory | both | In A type `there is no cow level`. | Records if B loads. |

Other risks:

- The Remastered behavior may change with a patch; keep the rule (which folder) in one place in the code and the help.
- Copies multiply. The 8-copy limit stays.
- A mapper who edits an output map loses the change at the next build. The window must say that the output is made by
  the build (and the output maps open view only, or with a warning).
- Interludes in vanilla: only the mission briefing (MBRF) of the next map. Say this in the help; do not promise more.

## The smallest first version

1. Run T1, T2, T3 (and T13 for CMBW). Write the results into `docs/dev/campaign-outcomes.md`.
2. Rebase or redo the branch `dev/kind-allen-9d893a` on master (156 commits behind): ordered maps, source and output
   folders, one decision read by the next map, copies, `campaign-build` in the CLI.
3. Add the checks that cost little: next file exists, ≤ 31 characters, no EUD, last map rule.
4. Add the CMBW target that writes `manifest.yml` (name, description, author, missions with filename, description,
   background) and VER 205 maps, with no outcomes. This answers the 1.16.1 modded campaign feedback and the interlude
   feedback for CMBW.
5. Later: Classic target checks (VER 205 / STR), CMBW outcomes by bank variables, chains of decisions, the rename tool,
   reachable copies only.

Spec: update `docs/spec/projects.md` (PRJ-87 and the "No campaign build" tradeoff) in the same commit as the build.

## Sources

- Staredit Network wiki, Scenario.chk: https://wiki.staredit.net/wiki/Scenario.chk
- SEN topic 17801 (Swapping campaign files): https://staredit.net/topic/17801/
- SEN topic 18281 (StarCraft Adventures: The Insurgent): https://staredit.net/topic/18281/
- SEN topic 18259 (Fan campaign listing V3): https://staredit.net/topic/18259/1/
- SEN topic 18840 (The Schism of Valoria): https://staredit.net/topic/18840/
- Blizzard forums, Load next level triggers not working: https://us.forums.blizzard.com/en/starcraft/t/load-next-level-triggers-not-working-update/176
- Blizzard forums, Map editor not saving anymore p. 2: https://us.forums.blizzard.com/en/starcraft/t/map-editor-not-saving-anymore/112?page=2
- Blizzard forums, Is there additional content for Remastered: https://us.forums.blizzard.com/en/starcraft/t/is-there-additional-content-for-remastered/1687
- Blizzard forums, One EUD trigger => Defeat screen: https://us.forums.blizzard.com/en/starcraft/t/one-eud-trigger-defeat-screen-in-scoreboard-im-sad/2271
- Blizzard forums, Patch 1.23.0 notes: https://us.forums.blizzard.com/en/starcraft/t/patch-1-23-0-notes/323
- Blizzard forums, Moving SC folders: https://us.forums.blizzard.com/en/starcraft/t/moving-sc-and-scii-folders-from-my-documents-to-program-files/2185
- StarCraft Compendium, Enslavers II episodes 2, 4, 5: https://classic.battle.net/scc/OS/enslavers2.shtml, https://classic.battle.net/scc/OS/enslavers4.shtml, https://classic.battle.net/scc/OS/enslavers5.shtml
- Wikibooks, Enslavers: https://en.wikibooks.org/wiki/StarCraft/Enslavers
- Assault on Korhal walkthrough: https://gamerwalkthroughs.com/starcraft-brood-war-remastered/assault-on-korhal/
- open1161HD v1.1.2 release: https://github.com/nikoltu/open1161HD-android-native/releases/tag/v1.1.2
- Fraud's Club modding starter guide: https://www.fraudsclub.com/starcraft/modding-starter-guide/
- LangUMS: https://github.com/LangUMS/langums
- Cosmonarchy-GPTP source (~/devel/Cosmonarchy-GPTP): `CampaignManager.h/.cpp`, `hooks/campaign.cpp`,
  `hooks/interface/mainmenu/glu_campaign.cpp`, `systems/triggers/trigger_vars.*`, `systems/triggers/triggers.cpp`,
  `BW/bwdata.h`, `config.h`.
- Cosmonarchy install: `Maps\CMBW-Root\CMBW-maps\campaign\*\manifest.yml`, `mpq\arr\units.txt`.
