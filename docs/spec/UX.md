# UX principles

The UX rules of StarDraft 2 in one list, with numbers, so that a review can name the rule that a change breaks. The
rules have the prefix UX. The full text and the reasons are in `docs/dev/PRINCIPLES.md` ("UI" and "Text"); the
patterns for each recurring job are in `docs/dev/PATTERNS.md`; the controls are in `docs/dev/CONTROLS.md`. Where this
list is shorter than those documents, they give the details; where they do not agree, fix the wrong one.

## Values and controls

- UX-1: The type of a value selects its control: a yes/no value is a toggle, a unit type is a list that you can
  search, a weapon is the weapon list. When the type follows another property, the control changes with it.
- UX-2: Never a plain text box where a better control exists.
- UX-3: Values show in the player's units: seconds, not frames; hit points, not x 256. The raw value is one step
  away ("A number or variable instead…").
- UX-4: A value that is not clear (unknown, out of range for its type) shows purple.
- UX-5: A picker shows only the values that the field can have; a number box keeps its range. The checker finds the
  problems that a control cannot prevent, before Build.
- UX-6: Values in a trigger sentence and other dense surfaces change in a pop-out with OK and Cancel. A click outside
  the pop-out cancels; it never saves. No one-click toggles in a trigger sentence.

- UX-7: A value with a label is a field of a form; a value in a sentence is a chip. The two do not mix
  (PATTERNS.md, "Pages and forms").
- UX-8: A value that comes from somewhere else is dim; one of its own is marked in green and has Reset.

## Lists and tabs

- UX-90: A list that can be longer than its page has a search box at its top, groups that close, and one look for the
  selected row (PATTERNS.md, "Lists").
- UX-91: Adding is one add row under the list. An item's actions are in the row, in its right-click menu and on keys,
  with the same names.
- UX-92: The parts of a page are page tabs with a line under the chosen one. A segmented choice is for a value, a view,
  or the level inside a page tab. Two levels never look the same.
- UX-93: Everything that reads as "when this, do that" is a list of blocks with the look and the actions of a trigger
  (PATTERNS.md, "Lists of blocks").
- UX-94: Where triggers, scripts or data can name a thing by its ID, the ID shows with the name: before it in a list
  (`5 • Bridge`), and in its properties.

## Where a feature goes

- UX-10: A feature goes where its task is: in the workspace, panel or menu of the object that it changes. No new
  place for one feature.
- UX-11: Three levels. Always visible: only what most users of that surface use each time. One step away (menu bar,
  right-click menu, pop-out, a panel section that the user opens): most new features. Shown by context: a control
  that shows only when the selected object, value or project needs it.
- UX-12: Each command is in the menu bar, also when a button or a shortcut runs it. Toolbar, rail and top bar
  buttons are shortcuts to menu commands.
- UX-13: An expert's way is one step behind the simple way, never in its place: the typed control, then the raw
  value; the blocks, then the generated epScript beside them.
- UX-14: A new feature does not move existing controls, change existing shortcuts, change what existing maps and
  projects do, or add a step to a task that does not use it. Only the user changes a default key (Program options >
  Keyboard shortcuts).
- UX-15: The default value of a new setting gives the old behavior, unless the old behavior was a defect. A setting
  exists only when users really need both ways.
- UX-16: Lists of what uses an entry ("Used by", references) show only in the Data workspace's References sidebar,
  never inside a form.

## Make it easier by exploring, not reading

- UX-20: To make a surface easier, show fewer controls, group them, and show a control only when it applies. Do not
  add hint lines, descriptions in menu items or labels that explain. Users explore and click; they do not read.
- UX-21: If a text must explain how to use a control, change the control.
- UX-22: Empty states stay empty: an empty list or value shows "None" (dim, no full stop). Elements are different: while
  a project has none, the Elements workspace and the Elements panel of the map show the ready-made ones as cards and say in a few words how elements work, with
  a link to the help page.
- UX-23: A tooltip says what a control does, with its shortcut at the end in parentheses (the user's key: `tipKey`,
  SHL-115). The first tooltip in a row
  shows after a short delay; while one is open, the next one shows at once.
- UX-24: A gesture that the user cannot see (the wheel, a drag, a double-click, a modifier key) has a visible sign
  too: a handle, a hover state, a cursor shape, or a menu command that does the same.

## Look and consistency

- UX-30: One control kit draws every control (`apps/kit/`, `apps/editor/core/kit_paint.inc`, `kit_surface.inc`). A
  new kind of control goes into the kit and the gallery (View > Control kit) first, then into CONTROLS.md.
- UX-31: "Modern" means the approved patterns (PATTERNS.md, "Panels over the map", "Buttons and icons", "Lists", "Pages and forms"): the
  program's own cards and icons over the map, not system windows; rows grouped by question; a preview under the
  mouse; details only while they are in use. A new look for one place is a new pattern and goes into PATTERNS.md
  first.
- UX-32: Symbols are icons from the icon atlas (`tools/icongen`), at the nearest size. Never a glyph font and never
  a stretched bitmap.
- UX-82: No text is smaller than `draw::kMinTextPx` (14 pixels of line height at 100% scale). Only text that grows and shrinks with a zoomed picture
  (`FontDesc::zoomed`: notes on the map, the briefing's picture, zoomed trigger blocks) can be smaller.
- UX-33: Colors come from the theme tokens (`apps/editor/core/colors.inc`), never fixed values in a control. Color
  never gives a meaning alone: a text, an icon or a tooltip gives it too. (Brand colors of a third party, such as the
  Join Discord button, are the exception.)
- UX-34: Each size comes from the kit's scale. New UI is checked at 100 % and 200 %, in the dark and the light theme.
- UX-35: Dense layout on the kit's grid; labels align; controls in a row have the same height. The work surface (the
  map, the trigger list, the .dat values) gets the most space.
- UX-36: Panels and windows keep their size and position, also after a restart; a window from a monitor that is not
  there opens on the main monitor.

## Actions and feedback

- UX-40: An action is a button; a link only goes to another entity and has that entity's name as its text.
- UX-41: A command that cannot run now is gray, not hidden. Its tooltip says why when the reason is not clear.
- UX-42: Do the action and let Undo restore it. Ask first only when Undo cannot restore it; the question names the
  verb and the object, and the buttons repeat the verb.
- UX-43: A result shows in the status bar, not in a message box. A message box only when the user must decide or
  read before the work continues.
- UX-44: Long work shows its progress, and the user can stop it.
- UX-45: The user always sees the current workspace, tool, mode, selection and layer. Each action gives a result
  that shows at once.
- UX-46: Each edit is one undo step. Cancel and Esc leave each state.

## Input

- UX-50: Clicks follow the platform: in a popover, one click selects and closes; in a window, one click selects and a
  double-click or Enter does the action. Enter is the default button; Esc is Cancel.
- UX-51: Each menu command has an access key, and a menu item shows its shortcut. Usual commands use the usual
  shortcuts: Ctrl+Z, Ctrl+Y, Ctrl+S, Ctrl+C, Ctrl+V, Del, F2.
- UX-52: The Tab order follows the order on the screen. The control with the focus always shows it.
- UX-53: Modifier keys follow PATTERNS.md ("Modifier keys"): the same key means the same thing in each tool.

## Words

- UX-60: All text follows ASD-STE100 in American English (PRINCIPLES.md, "Text"). `tools/ui_text_lint.py` checks it.
- UX-61: Sentence case on every surface. Names from the game data keep their capitals (Terran Marine).
- UX-62: The game's words: map (not scenario), Player 1 to Player 12, trigger cycle, build (not compile), select (not
  pick). One word, one meaning.
- UX-63: Compound nouns, not "of the" chains: "Game sounds", not "Sounds of the game".
- UX-64: Command labels may leave out the article: "Delete row" is correct. Sentences keep their articles.
- UX-65: Errors say what failed with the user's verb ("Could not save the map"), then the cause and the action. They
  never blame the user and never say "Something went wrong".
- UX-66: Status messages start with a past-tense verb and have no full stop: "Saved the project".
- UX-67: No "we", "I", praise, jokes or exclamation marks. The program does not talk about itself.
- UX-68: Each UI text is translated in every language table (`apps/editor/res/lang/*.tsv`, made into `.cpp` by
  `tools/ui_lang_gen.py`). `tools/ui_text_lint.py` stops at a new text that a table does not have.

## Agree with the game

- UX-70: The program uses the game's names, pictures and order (units.dat order, the command card, the players'
  colors). A mapper who knows the game knows where to look.
- UX-71: Help is where the user needs it: a tooltip, a block's help, a .dat field's description. A usual task needs
  no manual.

## Before a UI change is done

- UX-80: Do a usability check on the real UI (PRINCIPLES.md, "Before a UI change is done"): capture the surface with
  the snapshot harness, do the main task, and let a reviewer who did not make the change check it against Nielsen's
  10 heuristics and these rules. Fix blockers and majors before the change is done.
- UX-81: Add the feature to CONTROLS.md (where it is) and to `docs/user/CHANGELOG.md` (what it does for the user).
