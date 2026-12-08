# SupCom2 Access

Speaks the Supreme Commander 2 menus through NVDA (the Windows voice if NVDA is not running) and makes them usable from the keyboard. Version 0.5 covers:
- the front-end menus and the loading screen,
- in a match: the research menu (Tab), resources (F2), finding mass deposits (Page Up, Page Down, Home), build mode (B), and what you select.

The rest of a match is not covered yet.

## In a match

- **F2**: resources, for example "Mass 1647, plus 1. Energy 4237, plus 5. Research points 5. Units 2 of 500". This works with or without the research menu open.
- **Page Down / Page Up**: step through the map's mass deposits, from closest to farthest (Page Down goes farther, Page Up comes back). Distance is measured from where the camera was looking when you started. Each one says its number, distance, compass direction, and what stands on it: "your extractor", "allied extractor", "enemy extractor", "radar contact" or "open". For example: "Mass deposit 3 of 20, 15 west, enemy extractor".
  - The mod tells you only what a sighted player can see. An enemy extractor is named only while one of your (or an ally's) units has it in sight. A radar contact on a deposit is just "radar contact", whatever unit it really is, the way a sighted player sees only a blip. Anything in the fog of war is "open". The game knows more (radar contacts carry their real type), and the mod deliberately leaves that out. At either end you hear "closest" or "farthest". The list is made fresh on the first Page key after 30 seconds without one.
- **Home**: move the camera to the deposit you're on, at once (it repeats what stands there), and put the mouse in the middle of the screen, which is right over the deposit. Until you've picked a deposit, Home does what the game does.

- **B**: build mode, as in the game. You need a builder selected: **Alt+Comma** selects your Commander, **Ctrl+B** your engineers, **Period** cycles engineers. The mod says "Build mode, Basic", then every key and what it builds, for example "M Mass Extractor, E Energy Generator". Buildings that research hasn't unlocked yet are called "locked". Without a builder you hear "Select a builder first".
  - A letter says the building, for example **M** "Mass Extractor". The game then waits for you to place it. Page to a deposit and press Home: the mouse is then right over it, ready for a left click.
  - **Shift**+letter queues 5, **Ctrl**+letter 25 (for factories).
  - **1 to 5**: build tabs (Basic, Advanced, Experimental, and so on). The tab and its keys are read.
  - A key with nothing behind it, or a locked building, says "Not available" and leaves you in build mode.
  - **B** or **Escape**: "Build mode off".
- Selecting units says what is selected: "ACU", "2 Engineers, ACU". Deselecting says "Nothing selected".

The deposit keys work while no menu is open. While the research menu is open, Page Up and Page Down switch its categories instead.

## Research menu (Tab in a match)

Press Tab in a match as usual. The mod says:
- the points available and the category tab,
- the item you are on: its name, state (available, locked or researched), cost in points, type, what it does, what it affects, and the prerequisite while it is locked.

Example: "Titan, locked, 3 points. Unit Unlock. Unlock the 'Titan' Assault Bot. Built By: Land Factory. Prerequisite: Weapon Range".

- **Up / Down**: the items column by column, top to bottom. The tree reads left to right, so prerequisites are in earlier columns.
- **Left / Right**: the nearest item in the previous or next column. The column number is said when it changes.
- **Home / End**: first or last item.
- **Enter**: research the item. The mod then says "researched" and the points left. "Not enough points" is said for an available item you can't afford yet.
- **1 to 5** (the number keys above the letters): pick a category: 1 Land, 2 Air, 3 Naval, 4 Structure, 5 ACU. Its name is said, then its first item. Once the menu is closed, the number keys go back to the game. **Page Up / Page Down**: previous or next category.
- **F2**: resources (as everywhere in a match). **Escape**: close the menu. **Tab** still closes it too; the game handles that.

The text comes from the game's own tooltip. Moving to an item puts the mouse pointer on it so the tooltip comes up, and the mod reads it a moment later. That way the numbers are the real ones, such as "Increases Weapon Range 15%".

## Keys (in menus)

- **Up / Down**: previous or next item. The list wraps. **Home / End**: first or last item. **Tab / Shift+Tab**: also next or previous item. Tab is the way out of a list.
- **Enter or Space**: press the item (the mod clicks it for you).
- **Left / Right**: change a slider or setting that has arrow buttons (Options volumes, zoom and scroll speed).
- In a list (a dropdown, the skirmish map list, a player slot's choices): Up, Down, Home, End, Page Up and Page Down move through the rows, and Enter picks one. A dropdown opens on its current value and takes the focus; when it closes, the focus returns to the setting with its new value. Escape closes a dropdown without changing it.
- **Escape**: presses the screen's Back or Cancel button. The game itself ignores Escape in these menus.
- Skirmish player slots read their values: "Player 1, seanslayer1187", "Team 1", "Color 1", "Faction UEF". Enter on Faction opens the faction icons (UEF, Cybran, Illuminate, Random) for any slot, yours or an AI's. Up and Down pick one, Enter chooses it ("Faction Cybran"), and Escape closes the icons unchanged.
- **F2**: read all the text on the screen. **F3**: say the screen name and the current item again.
- **Ctrl+F12**: write everything the mod sees to the log (for fixing problems). **Ctrl+F11**: run `test.lua` from the game's `bin` folder (or `%LOCALAPPDATA%\SupCom2 Access`) in the game's UI Lua and speak what it LOGs with the `SC2A|` prefix. This is a development aid: lines are joined with spaces, so no `--` comments and no semicolons.

What is spoken:
- The screen name when it changes, then the item.
- Each item: its label, its value, its role, "unavailable" when the game greys it out, and "3 of 10".
- Dialogs read their message first ("Are you sure you want to exit?").
- When a click opens a sub-menu (Skirmish leads to Create Game), the focus moves to the first new entry.
- Each screen remembers where you were.
- Moving the real mouse over an item speaks it too.
- Loading screen: "Loading" and the game's tip. Then "Loading complete. Press Enter to start", and Enter starts.

Checked in the game so far:
- Main menu and its sub-menus.
- Options: tabs, sliders, dropdowns, OK and Cancel.
- Skirmish setup: player slots (adding an AI), team, color, faction, game options, map list, Back.
- The quit dialog and the tutorial's loading screen.

Not checked yet:
- Campaign screens.
- The multiplayer browser and hosting.
- Ranked, replays and load game.
- Typing into edit boxes.
- The in-game menu (F10). Its screen is `ingame_menu`. The mod should handle it like any other menu, but the tutorial's opening locks input, so it couldn't be tried.

## How it works

- `xinput1_3.dll` in the game's `bin` folder is a proxy the game loads by itself. Every XInput call goes on to the system's xinput1_3.dll.
- The PC menus are not Lua. They are native "scenes" built from the `.bdf` files in `gamedata\ui.scd`. Every loaded scene sits in a vector at `018F2434`. Each scene holds a flat list of its controls (buttons, radio buttons, checkboxes, labels, lists, status bars) and a "shown" flag. The mod reads that list and finds out:
  - each control's name, its rectangle on screen, and whether it is visible,
  - each label's text,
  - button states, list rows and status bar fill.

  All offsets are written out at the top of the memory section in `src/sc2access.cpp`.
- Item names come from the layout's own naming. `rb_campaign` is labelled by `rb_campaign_label`. `controls_1_btn` has `controls_1_label` and either `controls_1_value` or a status bar. Skirmish `opt1_btn` has `key1` and `value1`. Player slots are `p1_name_bg`, `p1_team_bg_p`, and so on; their faction and color are images (texture at UIImage +84: `faction_uef.dds`, `teamcolors/tc01.dds`). The faction choice is a popup of icon buttons `b_faction_dropdown_1` to `4` (UEF, Cybran, Illuminate, Random), named from their images. Small arrow buttons next to another button are folded into it.
- The focused screen is the shown menu screen that appeared most recently. In-match HUD scenes are left alone. The `research` scene is the exception: it is treated as a menu while it is open.
- Research items are buttons named by research id (`ULB_TRAINING1`). A button's texture string at +A0 ends in `researched_u.dds`, `available_u.dds` or `locked_u.dds`, which gives its state. The item's details come from the `research_tip` scene (`ttip_title`, `ttip_cost`, `ttip_type`, `ttip_descript`, `ttip_affects`, `ttip_prerequisite`, and the unit or usage cost groups). The definitions themselves are in `lua/sim/Research.lua` in `uncompiled_lua.scd`.
- Pressing an item moves the mouse there and clicks (SendInput), so the game does exactly what it does for a mouse click. The game window must be in front.
- Keys are read with a message hook on the game's window thread, and timing comes from a 50 ms timer on the game window. All game memory is read on the game's own thread. A key the mod uses never reaches the game.
- Lua bridge: `CON_Execute` (00420DC0, command in ECX) runs the console command `UI_Lua <code>` in the UI Lua state. Lua's `LOG` hands its text to a callback pushed at 00501C08. The mod points that push at its own function, which keeps lines starting `SC2A|` as answers and passes everything else to the game's log (00501BF0). Both addresses are checked before the patch.
- Mass deposits: the UI Lua loads the map's `_save.lua` (`SessionGetScenarioInfo().save`) with `doscript` into a table of its own and reports every resource marker plus `GetCamera('WorldCamera'):GetFocusPosition()`. Home sets the camera with `SaveSettings` and `RestoreSettings`, changing only `Focus`.
- Build mode: once per match the mod wraps the UI Lua's `buildmode.lua` ToggleBuildMode, `construction.lua` SetCurrentTechTab, the global `UIBuildUnit` and the `Sound` constructor (for the error cue), plus `gamemain_pc.lua` OnSelectionChanged. Each reports with `LOG('SC2A|EV|...')`, which the mod speaks. In build mode the mod takes letters itself: it asks Lua whether build mode is on, then does what build mode does (`buildmodedata.lua` key table, selected builder, current tab, `UIBuildUnit`). A failed key doesn't drop you out of build mode.
- Fog of war: enemy units in the session include radar contacts with their real blueprint. An enemy counts as seen only while it is inside the `Intel.VisionRadius` of one of your or an ally's units (the Commander sees 30, an engineer 32). Unseen enemies on a deposit are only ever called `radar contact`.
- Extractors: the UI session (CWldSession at `[018CA63C]`) keeps every entity it knows in a `std::map<int, UserEntity*>` at +5C. The mod walks that map for entries with the UserUnit vtable (`013A094C`) and passes their ids to Lua. Lua uses `GetUnitById` to check each one's `MASSEXTRACTION` category, position and army, and compares the army with `GetFocusArmy()` and `IsAlly`. Your units have ids from 0; other armies' units are known through intel, with ids like `0x30100003`, so a plain id count never finds them.
- Resources are read from the HUD's top bar labels (`label_mass_val`, `label_mass_rate`, `label_energy_val`, `label_energy_rate`, `label_research_val`, `label_unitcap_val`).
- The executable is checked first (the scene path string at `013A562C`). On any other build the mod stays silent.
- The mod changes no game files and sends nothing over the network.

## Files

- Log: `%LOCALAPPDATA%\SupCom2 Access\sc2access.log`. The two previous sessions are kept as `-previous` and `-previous2`.
  - `SPOKEN` is everything said.
  - `FOCUS` and `SHOWN` record screen changes. `CLICK` and `LIST` record clicks and list picks.
  - `DUMP` is the full control list. It is written automatically the first time each screen comes up, and on Ctrl+F12.
- Settings: `sc2access.ini` in the game's `bin` folder (optional). `[General] Enabled=0` turns the mod off.

## Build and install

- `build.cmd` builds `build\xinput1_3.dll` (32-bit, MSVC 2022 Build Tools).
- Close the game, then run `powershell -ExecutionPolicy Bypass -File install.ps1`. It copies the DLL and `nvda\nvdaControllerClient.dll` into the game's `bin` folder and backs up any other file it would replace into `backup-game-files\`.
- `install.ps1 -Uninstall` removes the mod and puts back anything it replaced.

## Tools

- `tools\bdf.py` unpacks the `.bdf` scene files (zlib) and lists their control names and strings. The output is in `analysis\scenes\`.
- `tools\pe.py` is a static analysis helper for the executable: RTTI vtables, disassembly, string references.
- `tools\keys.ps1` types keys into the running game and prints what the mod said. It is used for testing.
- `tools\peek.py` reads memory of the running game (std::strings, hex) without restarting it. `tools\entities.py` lists the UI session's entity map with each entity's class. `tools\luafuncs.py` lists every Lua function the game registers (output: `analysis\lua-functions.txt`).
