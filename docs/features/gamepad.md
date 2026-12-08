# Gamepad support (branch `gamepad`, 2026-11-16)

User, 2026-11-16: "Get this feature done (i.e. implement proper controller support)... it should work with other
stuff too." Proper only: no virtual cursor standing in for navigation, no text standing in for glyphs
(feedback: proper, not quick). Out of scope (user): the Xbox-only ButtonMatch boarding minigame, Xbox Live, the
on-screen keyboard (name entry assumes a keyboard once at the start).

Research: build/xbox/pad_ui_research.md (the Xbox build, decoded: the PC screens are the Xbox screens' code with 3D
buttons and kept their keyboard paths; the pad maps in src/input/Input.cpp are the Xbox's; the PC never read a pad:
the WinMM shim's status starts at JOYERR_UNPLUGGED and is never set).

## Decisions (for the user's review; each says why)

Settled with the user before starting:

- D1. **SDL3's gamepad API** (SDL3.dll beside the exe), not XInput: Xbox, PlayStation, Switch Pro and generic pads
  natively, with their layouts, hot-plug, rumble, and the pad's family for the glyphs. (User picked it.)
- D2. Work on the `gamepad` branch, pushed; main stays at 0.3.1; released together after the user's pad test.
- D3. Art may come from anywhere that fits (Xbox data, the internet), adapted to the game's look. Never the Sirona
  fonts (the button glyphs inside them are fair game, but they are 20 px: too small, so high-res art is needed).

Made during the work (the user reviews these in the morning):

- D4. **Glyphs: one painted family.** Shapes from Steam's own controller glyphs (the Steam client's
  controller_base/images/api/knockout set, SVG rendered at 512 px; covers Xbox, PlayStation, Switch), every button
  repainted in one material (warm dark iron, bevel from the upper left, cream legends with the bevel shadow of the
  letters on the game's own A/B/X/Y spheres; gold for the pressed D-pad arm and the stick-click arrow). 128 px,
  dist/pirates64_assets/pad/, made by build/gamepad_art/scripts/ (README lists sources). A first pass (Xelu's
  prompts, flat grey) was rejected by the user as "OK, but you can do better".
- D5. **Xbox A/B/X/Y as glossy domed spheres**, painted to match the game's own A/B/X/Y glyphs in its font atlas
  (colours sampled from it); PlayStation symbols in their classic colours, muted. Drawn at about 1.2x the text's line
  height (the glyphs carry a halo margin), so they sit like the font's own spheres.
- D6. **Controls page art: the makers' product photos redrawn as ink engravings on parchment** (Xbox Series,
  DualSense, Switch Pro; a plain sepia tint was tried and was muddy), with anchor files for the callouts, **over the
  PC game's own chart backdrop** (Pak3/pausemenubg.dds, the clean original of the chart the Xbox's controller page
  used). Rear buttons (triggers, shoulders) are anchored on the top edge, as a front view cannot show them. Generic
  pads use the Xbox art.
- D7. **SDL 3.4.20, checked in at third_party/SDL3** (the release's VC development package: headers, the x64 and x86
  import libraries and DLLs, the licence; no PDBs, arm64 or test library). The modern configurations link SDL3.lib and
  copy SDL3.dll beside the exe; the release ships it with its licence (pirates64_license_sdl3.txt). The matching build
  is untouched.
- D8. **The buttons by position, not by label**: SDL's south/east/west/north face buttons are the Xbox's A/B/X/Y, so
  the layout is the same on every pad (on a Switch pad the bottom button, labelled B, is the game's A). The glyphs
  have to show the pad's own label for each position.
- D9. **Black is the right shoulder button, White the left** (RB/R1/R and LB/L1/L): the Xbox S pad's two extra buttons
  sat right of the face buttons with Black outermost, and this is how Xbox emulators (xemu) map them. So at sea RB
  opens the map (F6) and LB the personal status page (F3); in a sea battle RB/LB are 'v'/'x'; in sneaking 'F'/'z'.
- D10. **Dead zones: the Xbox's inner 0.375 per axis kept, a 5% outer zone added, triggers from 30/255**: the pad maps
  take any non-zero stick value as a press (menus, the duel), so the large inner zone stays; the outer zone lets a
  stick whose gate stops short still reach full travel, which the helm needs for its hardest turn ((int)(x * 2)); the
  trigger threshold is XInput's, because the maps take any trigger value above 0 as held.
- D11. **Ports: the first four pads in the order they come in; every pad is player 1's**: the PC never sets
  g_playerGamepadPorts, so the game reads the sum of the ports and any pad drives it, as the original's code reads. A
  fifth pad waits for a free port.
- D12. **Steering: the WinMM joystick reads in MoveShip.cpp and BattleCannon.cpp are dropped in the modern build, not
  replaced**: the left stick already steers through GetInputAxis (its fallback is the pad's left X, the Xbox's path);
  the joystick block was dead in the original (g_joystickEnabled is only ever set to 0) and, if live, would read the
  same XInput pad a second time as WinMM's joystick 1.
- D13. **A pad pulled out while it was the device in use pauses the game with a message box** (the game's blue box
  over a still of the screen, 'The controller has been disconnected. Reconnect it to carry on with the controller, or
  carry on with the keyboard and mouse.'), closed by the pad's A once it is back (or by another pad) or by the
  keyboard and mouse. Not the Xbox's reconnect screen: it waits for a pad in a numbered port and 'Press START', which
  on a PC would lock out the keyboard; the PC's players have no ports. The box comes up at the next input read that
  has a frame to draw on (not during a movie, not before the interface exists) and gives the interrupted screen its
  text buffer and click regions back. A pad pulled out that was not in use is closed quietly.
- D14. **In the background the pads read as at rest and do not rumble**: the window's keyboard and mouse are ignored
  there too (FilterInputMessage); SDL's own background filter is off because SDL has no window to check.
- D15. **Rumble is sent for 250 ms at a time**: the battle's ramps send it every frame, so the motors stop by
  themselves when the game stops driving them (a pause, a hang). The left motor is the Xbox's heavy one (SDL's low
  frequency). Vibration = 0 sends nothing.
- D16. **Settings: [Modern] Gamepad = 1 and Vibration = 1; two rows on the options page after Controls** ('Controller:
  On/Off', 'Controller Vibration: On/Off', the second greyed with the controller off), not a sub-page for two rows.
  Turning the controller off shuts SDL down at once and lets go of whatever the pads held; on, the pads that are in
  are picked up at once.
- D17. **Device tracking**: the pad is the device in use from a button press or a stick past its dead zone; the
  keyboard and mouse from a key, a click, the wheel, or a mouse move of 8 px or more (so a jittering mouse does not
  take the prompts back). IsLastInputGamepad / GetActiveGamepadFamily in platform/Gamepad.h; the family from
  SDL_GetGamepadType: Xbox 360/One and Steam (labelled A/B/X/Y) are Xbox, PS3/4/5 PlayStation, Switch Pro, Joy-Cons
  and GameCube Nintendo, anything else generic; with no pad, Xbox.
- D18. **Headless runs drive an SDL virtual gamepad**, the only pad a /headlesstest run reads (the machine's own are
  ignored, so runs repeat), so the real path (hot-plug events, SDL's mapping, the port, the channels) is what the
  `pad` / `stick` / `trigger` actions test. The run writes what the pads do as 'headless: pad ...' lines.
- D19. **A focus over the click regions for the pages only the mouse could use** (ui/RegionFocus: the career page,
  Top Ten, the Hall of Champions, the world map's panel): the d-pad and left stick (the arrows) move it to the nearest
  region that way, Enter (A) clicks the region it is on, and the page draws it as it draws the mouse's hover (its gold
  names, the map's hints). Shown while the pad is the device in use, or after an arrow until the mouse moves, so a
  keyboard player gets it too. Not a cursor: nothing moves over the screen, the focus jumps between the page's own
  targets. On Top Ten (names only) A still leaves; on the Hall it starts on Exit.
- D20. **Career page: A replays the focused entry's scene**, B leaves (the keyboard's Enter leaves while no focus is
  shown, as before).
- D21. **World map, X: the Xbox's city list** (its map had no pointer either): a dialog frame with the initials and ten
  lines, the selected one on the menus' bar. Differences from the Xbox, each because of the PC map: only the cities
  the map shows (the Xbox listed every city of the era, which would name towns the PC map hides); up and down run
  through the whole list (the Xbox stayed in one initial), left and right jump initials; the map centres the city
  right of the list and draws it hovered (the Xbox did not move the map). A shows the city close up as a click does,
  B there comes back to the list (as the Xbox), B or X closes it. The lines can be clicked.
- D22. **World map, Y: the panel's buttons** (zoom, the four scroll arrows, the four filters; the Xbox's map had no
  filters): the d-pad moves over them, the focused one gets the menus' blue bar behind it and its hint as hovered, A
  presses it (a filter toggles), B or Y goes back to the map. The d-pad now scrolls the map as the left stick does (it
  did nothing: the page reads held arrows and the d-pad sent presses); the right stick zooms (the Xbox's: up out).
- D23. **Fleet: A opens the Xbox's ship commands** (Make Flagship, Rename, Abandon; Make Flagship and Abandon greyed
  for the flagship and on a page for viewing); its Info is left out, as the PC's rows show the ship's details. The
  keyboard's Enter is still Make Flagship. Rename opens the PC's name entry, typed on the keyboard (the name-entry
  rule; the Xbox's on-screen keyboard is out of scope).
- D24. **Load and Save: Y deletes the selected save** (the Xbox's Y), the keyboard's Delete too; the PC had no way to
  delete a save in the game. It asks the Xbox's 'Are you sure you want to delete this game?' with No highlighted
  first, as a deletion cannot be undone. Both pages, from the pause menu and the main menu.
- D25. **Trade: the Xbox's keys** (106b40): LT takes the whole row, RT sells or drops it, Y sells all (merchant) or
  takes all (plunder). The pad's menu map already sent End and Page Down for the triggers, which the PC page ignored;
  the keyboard's End and Page Down now do the same. A whole row plays the coins' sound, a refused one the error sound.
- D26. **A selection from the start while the pad is in use**: the trade screen on its first good, the options, Files,
  Load and Save lists on their first line, the tavern on the first person who will talk, the land battle's Troop
  Placement on its first line, a message box with choices on its default line, else its first enabled one.
  The PC starts with none (the mouse points), so a pad's A did nothing or, in a box, answered "none" (the
  landing-party question sailed away). A box that times out keeps none: it takes its highlighted line when the time
  runs out (the resolution test would keep the new mode).
- D27. **Start opens the pause menu** in the scenes where Escape does (sailing, ship battle, duel, land battle,
  sneak), as the Xbox labelled it ("Pause/Menu") and as pads expect; the pad map's original 'P' only froze the scene,
  which left a pad no way into the menu (the menu pauses the game itself). The dance keeps Start as its pause (its
  Escape is a pause too). Decided overnight by the lead after both workers flagged it; replaces "Start stays 'P'".
- D28. **Buttons in texts: the Xbox build's own tags** (its strings read "<A> SELL ALL"): `<A> <B> <X> <Y> <LB> <RB>
  <LT> <RT> <LS> <RS> <L3> <R3> <DPAD> <DPADUP> <DPADDOWN> <DPADLEFT> <DPADRIGHT> <BACK> <START>`, the Xbox pad's
  names by position (D8), in the game's markup beside `<COLOR:...>` (ui/PadGlyphs.h). Not control characters as the
  Xbox's \x0e..\x11: those are the PC fonts' own A/B/X/Y spheres (Xbox colours on every pad), and there are 19
  buttons. MeasureText, WrapText and BuildFontText give a tag a glyph's room (1.05 line heights; the picture is 1.2,
  centred on the font's sphere, its halo over the spaces either side); DrawHudText draws the active family's picture
  over the text each frame in the text's alpha (a black shadow pass draws it black), so a family change shows at once
  without the text being rebuilt. A tag may follow another tag (the original reads one tag per character). No
  underscores in the names: the word wrap turns '_' into spaces. The widgets' texts (FxText) draw no glyphs; no
  prompt there names a key.
- D29. **Prompts follow the device in use** (UsePadPrompts: the controller on and used last), chosen when the text is
  made: a HUD line every frame, so it switches live; a message box when it opens. Pad versions: "Press <Y> to return
  to ship.", "Press <X> to attack ..." (not drawn: the next line overwrites the buffer, in the original too), the
  sneak hint "Hold down <LT> or <RT> to run.", the sneak demo's intro, the ship battle simulator's three lines, the
  resolution test's "Press <B> to reject the change.". Kept: the name entry (keyboard by rule), the Apprentice keypad
  advice (only after a mouse click), the Xbox's reconnect screen (never shown, D13). The land battle's Ctrl and Shift
  keys are hidden with the pad: it has neither.
- D30. **The pad's keypad is the same keypad with the pad's buttons**: same place, the WASD faces (no digits), the
  KEYHELP texts and the click regions as they are, and on each key where its digit was the button for that job in
  the scene's pad map (a pair for a chord: RT+A to change view, up+A to chop). A job the pad has no button for keeps
  its picture and text without a glyph (sailing's Fleet Status; the battle's three shots, which B and X cycle). A line
  above the keypad names what has no key there (the battle's "<B> <X> Shot", the land battle's "<LS> + <A> Move  <Y>
  Hold") and "<BACK> Controls".
- D31. **The controls page is on Back in every scene, closed by B** (or Back, A, Escape, Enter, a click): the Xbox's
  controller help was on Back, and no PC pad map used it. Pages: sailing, on land, ship battles, dueling, dancing,
  land battles, sneaking (the Xbox's six, plus the landing party). Opened from the input read (GetRawInput), so each
  scene has it with no change to its loop; the scene stands still meanwhile. The menus have no page and keep Back.
  Not offered to keyboard players (no pause menu or options entry): it shows the controller, and the keyboard's
  controls are on the keypad; the first pad button makes the keypad's line name Back.
- D32. **The controls page's layout**: the game's own chart (pauseMenuBG.dds, not our PNG copy, which does not ship)
  on the 4:3 interface, black beside it; the family's controller centred; a callout for each button the scene's map
  uses, from a diamond on its anchor to a label that leads with the button's glyph, a cream line over a dark one
  (readable on parchment and sea). Labels in a column either side, each as near its anchor's height as fits; buttons
  in the picture's middle (Back, Start; Minus, Plus) are labelled above it, so their lines do not cross the face
  buttons. The labels come from input/Input.cpp's maps and what each scene does with the keys, worded after the
  Xbox's CONTROLLER_* lists (ui/ControlsPage.cpp; to be kept in step with the maps). The Xbox's callout bug (two
  names that never matched its ini, so its right stick and d-pad callouts never drew) cannot recur: one table names
  the buttons and the anchor files use the glyphs' names. LB is labelled for what it does here, the Personal Status
  page (F3), not the sails D9 says.
- D33. **The art ships as TGA** (tools/assets/pad_tga.py from the PNGs, which stay the masters and do not ship): the
  engine has no PNG reader linked. The glyphs load with mipmaps and draw trilinear (they are shown at a fifth of their
  size and less).
- D34. **Headless runs can fake the family**: `pad xbox|playstation|nintendo` re-plugs the script's pad with an Xbox
  Series, DualSense or Switch Pro pad's USB ids, so SDL's type, and the glyphs and the page, follow.

## v2 (2026-11-16, after the user's first test)

The user's verdict on v1: most screens unusable with a pad, no indication anywhere of what to press, the left stick
in menus erratic ("feels like there's zero deadzone", "only registers sometimes"), the controls page art "deepfried".
The goal, agreed: **a pad player always knows where they are and what to press, the same input does the same thing
everywhere, and it feels native to the game, not an afterthought** (bindings may change).

- D35. **One menu navigation for every menu** (input/Input.cpp, GetModernMenuGamepadKey): the d-pad and the left
  stick are the same arrows with the same repeat (first repeat after 400 ms, then every 120 ms). A stick engages past
  0.3 of its travel beyond the dead zone on its stronger axis and holds until it is back under 0.1; it turns to the
  other axis only when that one clearly takes over. The cause of v1's stick: the original map fired on the dead
  zone's edge but needed half the travel to name a direction, so a slow push was swallowed, and a stick resting on
  the edge pressed again on every wobble (its channels also fell through as button codes). **Menu bindings:** A
  confirm, B back, LB / RB the pause menu's tabs (was LT / RT), LT / RT their own codes (the trade screen's whole
  row), Start back to the game from the pause menu, X / Y the screen's own actions (always in its legend), the right
  stick up / down the original's Home / Page Up (the Pedia's entries, the map's zoom).
- D36. **Back opens the map at sea** (and on land), as modern games put the map on View; RB no longer does (one
  button per action). **Start opens the pause menu in every scene, the dance included.** The controls page moves off
  Back into the options: a **Controller Layout** row, opening on the scene played last, LB / RB (or left / right)
  through every scene's page. The options' **Controller On/Off row is gone** (Config.ini's `Gamepad = 0` stays);
  Controller Layout and Vibration show only with the pads read.
- D37. **A legend bar on every screen** while the pad is the device in use (ui/PadLegend.h): "<A> Select   <B> Back"
  at the bottom right of the 4:3 interface, over the tabs in the pause menu. Each screen declares its legend with a
  PadLegendScope for as long as it runs; the innermost one is drawn by RenderFrame each frame, so nested screens and
  message boxes cover their parents' and a screen's legend changes with its state (`Set`). Wording: short verbs,
  three spaces between entries, the screen's own actions first, then the shared ones (pages, back). In the scenes
  the keypad overlay stays the legend (the user likes it); its line names what the keypad has no key for.
- D38. **Controls page art: real product photos** of the three pads, cut out, no stylisation (the user: "use a
  photo"), 2048 x 1024: Microsoft's Carbon Black render, PlayStation's DualSense render, Nintendo's Pro Controller
  front shot (the softest of the three: Nintendo's largest original is 1200 px wide). Sources and the cut-out script
  in build/gamepad_art/.
- D39. **RB at sea and on land opens the Fleet page** (F2), beside LB's Personal Status (the sailing keypad's Fleet
  Status key gets its RB glyph); **RB in a land battle is the next target** (the keyboard's Tab: the pad had no way to
  change it).
- D40. **The pad clock.** g_gamepadTimeMs gains a millisecond on every read within a tick (UpdateGamepads keeps it
  rising), and the menus read in tight loops, so it ran about five times as fast as the clock: every repeat built on
  it fired five times too fast (v1's "very sensitive"). The menu navigation's repeat is timed by GetElapsedTimeMs.
- D41. **The legend's own node** (ui/PadLegend.cpp): drawn under the frame's HUD in a node of its own, emptied each
  frame, culled while a snapshot ("SNAP" pictures behind message boxes) is taken, so a page's legend never shows
  through a box's and a screen that keeps its HUD does not keep a stale legend. The pause menu's **LB / RB glyphs sit
  at the two ends of its tab bar** (the Xbox's banner had its tab glyphs there); the pages' legends leave "pages" out.
- D42. **While the pad is the device in use** the mouse's pointer is hidden and its resting place selects nothing
  (message boxes, trade, options, lists, the sign-up, the captains' tables); mouse-only buttons that sit where the
  legend goes give way to it (the Pedia's navigation arrows, the Hall of Champions' Exit and Clear, the retirement
  screen's Exit); a real mouse move brings all of it back.
- D43. Made by the screen work (each in its file's comments):
  1. **Town menu:** the pad's B moves the highlight to the leave line instead of leaving at once (one B too many on
     the way out of a screen sailed away); A there leaves. The menu comes back on the line the pad left it by.
  2. **Pedia:** X / Y the previous / next entry (the Xbox's); an article opens with its first link selected; B in an
     article goes back to the index at its letter (the keyboard's Escape still closes the Pedia).
  3. **Options:** LT / RT flip the Challenge and Relations pages (LB / RB are the pause menu's tabs); B from a
     sub-page comes back on the row that opened it.
  4. **Sign-up sheet:** A ticks the choice under the cursor (the pad has no Space), down past the last choice
     reaches Continue.
  5. **Cutscenes and still screens** (intro shots, wedding, lost city, prison, marooning, relatives, the duel's and
     the dance's scenes, villain summaries, map pieces): the pad's A, B and Start skip or close them (ui/PadSkip.h);
     the original compared the read with Escape, Space and Enter only, so a pad could skip none, and could not leave
     the marooning at all. The legend names A.
  6. **Keypad line:** Start is "Menu" last on every scene's line; the Pause key has no glyph (the pad's pause is the
     menu); "<A> Stop" is left off on land (A only stops a walk started by a click).
  7. **Main menu:** its legend has no "<B> Back" (there is nowhere to go back to). A pad A on a box with nothing
     selected selects the default line first rather than answering blind.

Known, for the user's verdict: the Top Ten table's last row runs under the legend and the LB glyph; the pause menu's
Challenge list ("Exit Challenge Settings") and the Load list's Cancel (the original's layout) run under the tab bar.
(Fixed by D47.)

## v2 follow-ups (2026-11-17, released in 0.4.0)

- D44. **Spatial navigation on the captains' tables and in the tavern** (FindRegionToward): the pad goes to the
  nearest click region in the direction pushed, not the next in the list's order.
- D45. **The pad's keys bypass the keyboard's bindings.** The pad maps give the game's own keys; with the WASD scheme
  the pad's X (attack, 'a') had turned the ship left and the right stick's click (spyglass, 's') reefed the sails.
- D46. **The duel's chord window** (input/Input.cpp's GetDuelGamepadKey): a button and a direction make the chord in
  either order. A button with no direction held waits up to `DuelChordTime` ms (default 70) for one; a direction let
  go within that time still counts. The original took the direction held at the button's press only, so A a frame
  early was a thrust for a chop. `DuelChordTime = 0` is the original's reading.
- D47. **Nothing under the legend or the tab bar** (the bottom strip): options lists too long for the room start
  higher and close up (OptionsMenu.cpp's GetOptionListLayout, static per list because the widgets are placed once);
  Top Ten's rows close up while the legend shows; the Load page's Cancel follows the last line shown, and its slot
  lines close up in the pause menu when Cancel would reach the tabs.
- D48. **Tuning in Config.ini** (`[Modern]`, no options rows): `GamepadDeadZone` (the thumbs' inner dead zone as a
  fraction of their travel, the original's 0.375, 0 to 0.9) and `DuelChordTime` (D46, 0 to 250 ms). The menu
  navigation's hysteresis and repeat, the trigger threshold and the rumble length stay constants: feel, not hardware.
- D49 (0.4.2). **Start resumes a paused scene.** A scene paused by its Pause key (the keyboard's, or the keypad's
  Pause clicked) could not be resumed from the pad: the pad has no Pause key, and the pause menu gives the scene back
  as paused as it found it. Start in a paused scene now sends the scene's 'P' (input/Input.cpp's GetPadStartKey);
  running, it opens the menu as before.
- D50 (0.4.2). **Start opens the pause menu in towns** (input/Input.cpp's PadTownMenuScope, alive through VisitTown
  and the sneak's governor and tavern): on any town screen, Start opens the menu on its Options page, Files off,
  run inside the screen's input read as the disconnect pause is; the screen's g_pInterface is kept across it (Open
  replaces it and Close deletes the menu's). Before, a pad reached the menu in town only through Check Status.
- D51 (after 0.4.2, reverted). A Quests list as a second view of the log page (the Xbox's "<X> QUESTS", default.xbe
  `557e0`) was built (ac5aae7) and reverted: two things on one tab under one title, each row opening somewhere
  different (another tab, a full-screen summary), and a list nobody needs with the HUD's icons as the overview. The
  user's verdict, agreed: the Treasure Maps tab already shows one quest at a time; it becomes "Quests" and cycles the
  villains' summaries after the maps (D53).- D52 (after 0.4.2). **The pad's pause: d-pad left** at sea and on land (the keypad's Pause key, which shows its
  glyph; the Controller Layout page's d-pad entry). Start stays the menu in every scene (the alternative, Start as
  pause everywhere as the original PC pad map had it and Back as the menu, was weighed and not taken: Start would
  mean a different thing than the convention, and only the sea needs a bare pause). Start still resumes a paused
  scene (D49).- D53 (after 0.4.2). **The Quests tab**: the pause menu's Treasure Maps tab (named "Quests", PauseMenu.cpp's
  SetPauseMenuPageName) shows the map quests, then a page per villain quest, in the HUD panel's order; the tab's
  arrows and d-pad left / right flip through all of them (quest/TreasureMaps.cpp's modern ShowTreasureMapsPage). A
  villain's page is the summary screen in a page mode (quest/VillainQuests.cpp's ShowVillainQuestPage): its
  background (which holds the chart) stands in as the menu's backdrop, the tab bar over it, no sword, the text column
  moved right of the left arrow; the ship's caption under the chart's frame, the ship under the text column and its
  upgrades in two columns of four under the caption, clear of the tab bar and the legend (the first layout, the whole
  block under the chart, ran into the frame and the tabs with a known ship: the user's test). Feature labels in a map's
  bottom row go above their feature, clear of the search hint (the original's layout put them on it). The page shown is remembered (m_treasureMap) for the next opening. **B at sea and on land**
  opens it, or says "No current quests." when there are none; **a HUD quest icon click** opens it on that quest
  (the original opened the map or the summary as a screen of its own; taverns and governors still open the summary
  that way). Legends and the Controller Layout page say "<B> Quests"; the right stick's "Move pointer" went.- Fixed on the way (branch-only, no changelog line): the intro movies crashed with a pad in (the legend's glyphs over
  a movie frame had no render properties); the game never ended after closing the window with a pad open (SDL's event
  poll pumps the main thread's messages and dropped the WM_QUIT; GameApp::Run now ends once quitting with an empty
  queue).

## Steam Deck: glyphs, layout picture, text size (2026-12-07)

The owner plays the native Linux AppImage on a Steam Deck, added to Steam as a non-Steam game
(linux/README-steamdeck.md).

- D54. **A Steam family** (PAD_FAMILY_Steam: the Deck's own controls and Valve's Steam Controllers) with its own
  glyphs, where before they drew the Xbox's coloured A/B/X/Y and LB/RB/LT/RT (the Deck is engraved L1/R1/L2/R2 and
  its face buttons are one colour; Valve asks for glyphs that match the device). How one is told
  (platform/Gamepad.cpp's GetSdlGamepadFamily), the first that holds:
  1. SDL's type is SDL_GAMEPAD_TYPE_STEAM. That is what SDL 3.4 gives the Deck's controls read directly (HIDAPI,
     usb 28de:1205, "Steam Deck"), the Steam Controllers and Hori's Steam pad, and, under Steam Input, whatever
     pad Steam's `SteamVirtualGamepadInfo` file says is behind the virtual one with type "steam" (SDL reads the
     file named by that environment variable and reports the real pad's name, ids and type for the virtual pad).
  2. The USB ids are the Deck's (28de:1205), whatever the type: the same file gives the ids, and what Steam writes
     as the Deck's type there is not something we could check off the device.
  3. `SteamDeck=1` is in the environment (Steam sets it for everything it starts on a Deck) and the pad is Steam's
     virtual pad with no information about what is behind it (usb 28de:11ff) or reads as an Xbox 360 pad, which is
     what the virtual pad passes for. On a Deck that is its own controls far more often than a real 360 pad; a pad
     Steam's file does describe (a DualSense in a docked Deck) keeps its own family by 1 and the switch below.
  Not taken: SteamDeck=1 alone for every pad (a docked Deck with a PlayStation pad would show the Deck's). The
  family is said once per pad, "GamePad[0] glyphs: Steam (<name>, SDL type ..., real type ..., usb ....:....,
  SteamDeck=...)": in the GamePad remarks when they are on, else in the debugger output, which is what
  `PIRATES64_DEBUG=1` shows on Linux (the remarks are off there unless asked for with /R). So it can be checked on
  the device: **not proven on a Deck**. Rules 1 and 3 were run with the headless pad (D58).
- D55. **The Deck's glyphs are our own drawings**, made by a script (tools/assets/make_deck_glyphs.py: Pillow and
  Liberation Sans Bold), nothing of Valve's or Microsoft's: `deck_*.tga`, 128 px, in the other families' material
  (D4: dark iron, the bevel from the upper left, cream legends, the cream halo, gold for a pressed d-pad arm and the
  stick-click arrow) so a legend reads the same whichever pad is in. A/B/X/Y are round iron buttons with cream
  letters; L1/R1 a bumper bar, L2/R2 a trigger; View two overlapping rectangles, Menu three lines; the sticks from
  above (a ring and a cap, L / R), their clicks smaller under the gold arrow; the d-pad a cross. L4/L5/R4/R5 are
  drawn too (no tag uses them yet). The script writes the PNG masters and the TGAs (D33).
- D56. **The Controller Layout page's Deck picture is a line drawing**, by the same script (deck_controller.tga,
  2048 x 1024, with deck_controller_anchors.json): the body, the screen, d-pad, sticks, A/B/X/Y, View and Menu, the
  trackpads, Steam and the quick access button, the bumpers and triggers behind the top corners, and the back grips
  dashed (they are behind). No photo: a product photo of the Deck would be Valve's, and the drawing takes the
  callouts as well. The body is drawn 1448 px wide so the page's label columns (D32) clear it. It is a diagram, not
  to scale: the screen is narrower than the Deck's and the controls larger, or the callouts' lines ran together
  over the face buttons (the first, true-to-scale drawing did that).
- D57. **Nintendo pads read by label draw the label pressed** (package A's `[Modern] GamepadNintendoLayout`,
  IsGamepadReadByLabel): the game's A is then the pad's right button, so `<A>` draws nin_a and the Controller
  Layout page's callout for it starts at the A button (ui/PadGlyphs.cpp's GetPadButtonPosition, used for the glyph
  and for the anchor's name). By position (the default) nothing changes: `<A>` is the bottom button, labelled B. By label
  run since (D83): a town's legend draws nin_a for Select and nin_b for Back.
- D58. **Headless runs: `pad deck` and `pad steamvirtual`** (28de:1205 and 28de:11ff; D34). SDL ignores the virtual
  pad's ids unless `SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD=1` is in the environment, as Steam sets it, so a
  run of D54's third rule sets that and `SteamDeck=1`.

### Text at 1280 x 800

Valve's Deck guidance: no character under 9 px high at 1280 x 800, 12 px recommended. Measured on captures of the
Linux build at 1280 x 800 (software Vulkan, zoomed crops; px, to about half a pixel). "Capitals" is the height of a
capital or a digit, "x" of a small letter without ascender.

| screen | smallest text | capitals | x | 9 px | 12 px |
|---|---|---|---|---|---|
| main menu | the copyright notice (size 50) | 9.6 | 6.7 | pass | no |
| main menu, options | the version line | 10.6 | 7.5 | pass | no |
| main menu, options | the menu's lines | 14 | 9 | pass | pass |
| town menu, dialogs | the text and the choices | 16 | 10.6 | pass | pass |
| every screen | the button legend (ui/PadLegend.cpp, size 72) | 10.4 | 7 | pass | no |
| sailing HUD | the gold / food / crew panels, the speed | 11.3 | 7.3 | pass | no |
| sailing HUD | the date; place and ship names on the sea | 13 to 14.4 | 9 to 9.4 | pass | pass |
| Status page | "(6 months)" under Food (size 50) | 9.3 | 6.4 | pass | no |
| Status page | the summary | 12.5 | 8.8 | pass | pass |
| Fleet page | "(40 crew, 75 max)", "Your flagship..." | 10 to 10.4 | 6.7 | pass | no |
| Personal Status | "Wealth: 0 gold", "Land: ..." | 10.7 | 6.7 | pass | no |
| Captain's Log | the entries | 13 | 9 | pass | pass |
| Top 10 Pirates | the column caption | 11.6 | 7.9 | pass | no |
| Pirate-O-Pedia | the index and the articles (size 67) | 12.5 to 13.3 | 8.7 | pass | pass |
| trade screen | the goods' names over the prices | 9.6 | 6.3 | pass | no |
| trade screen | the prices and tons | 22 | 10.6 | pass | pass |
| Controller Layout | the callouts' labels (size 62) | 12 to 13 | 8.5 | pass | pass |

Not captured: the sea battle's captions under the ship names (size 50 in battle/ShipBattleCore.cpp, so about the
copyright notice's 9.6 / 6.7).

So nothing is under 9 px by its capitals and digits, the size-50 texts by half a pixel; the small letters of
everything set at size 72 or less are 6 to 7.5 px. Read strictly (every character, small letters too), those fail.
Nothing was changed: the sizes are in some forty places in files of the screens (OverworldHud, StatusScreen,
FleetStatusScreen, CareerScreen, TradeScreen, Shipwright, ShipBattleCore, MapScreen, MessageBox, PadLegend), each
with a layout fitted to it. Proposal for the owner, smallest first: (1) the legend to size 84 (12 px capitals) in
ui/PadLegend.cpp, checking the widest legends still fit the 4:3 page; (2) a floor in DrawHudText for small screens
(a size under 60 drawn as 60 when the screen is under 900 px high: capitals 11.5 px), which needs every size-50
text's box looked at, at 1280 x 800 and at 1024 x 768.

## Name entry with the pad (2026-12-08)

The first version left the names to the keyboard (above: out of scope; D23, D29). On a Steam Deck there is none.

- D59. **A letter grid on the name screens** (ui/NamePicker.h; the sign-up sheet's name, the fleet page's Rename):
  while the pad is the device in use, a dialog frame under the name's line with A-Z, the digits, Space, the case
  cell, Delete and Done, 10 columns, the selected cell on the menus' bar. The d-pad and left stick move (the menus'
  repeat, wrapping at the edges), A types the cell, X deletes, Y turns the case over for the next letter, Start (or
  Done) accepts, B clears as before (Escape). A word starts with a capital and goes on in small letters by itself.
  Not the Xbox's keyboard (game/NameKeyboard: only its 4 x 10 layout set-up survives in the PC exe, no drawing or
  input code; it stays as the original's dead code): the grid has the Xbox's ten columns and is otherwise ours.
- D60. **The grid types through the keyboard's path**: it turns the pad's keys into the keys the screens already
  take (a character, Backspace, Enter), so the characters (letters, digits, space: the original's isalnum or ' '),
  the longest name (25 characters and a quarter of the screen's width) and the sounds are the original's rules in
  one place. No text cursor: the original's entry has none (append and Backspace only), so LB / RB do nothing.
- D61. **The grid gives way to typing and comes back**: a character typed on a keyboard puts it away (the legend
  goes back to "<A> Done   <B> Clear", A is Enter as before the grid); the pad's arrows, X or Y bring it back, and
  that press does nothing else. So a keyboard player with a pad plugged in sees the original screen, and an
  on-screen keyboard that sends keys does not have the grid under it.
- D62. **Keys typed during a name entry do not make the keyboard the device in use** (TextEntryScope; one check
  in input/Input.cpp's FilterInputMessage): an on-screen keyboard types with key events while the player holds the
  pad, and the prompts after the entry are to stay the pad's. A mouse click or move still does.
- D63. **Linux: SDL's text input is on only during a name entry** (platform/SdlHost.h, "Typed text";
  SdlBeginTextEntry / SdlEndTextEntry, given the field's rectangle). It used to start with the window and never
  stop: where SDL asks for an on-screen keyboard at SDL_StartTextInput (X11 with
  SDL_HINT_ENABLE_STEAM_SCREEN_KEYBOARD, which Steam sets for games started from Big Picture / Gaming Mode; SDL
  3.4.12 and later) Steam's keyboard would have been asked for at launch and never at the name. Outside an entry the
  printable WM_CHARs the game's keys are made of (KeyMap.ini binds characters; menus, 'p', the fleet page's 'r', the
  cheat console) come from the key presses themselves: SDL_GetKeyFromScancode with the modifiers held, so the
  keyboard's layout, Shift and Caps Lock count as they did with text events; the number pad's digits with Num Lock
  only, as before. The cheat console and FxEditBox (no screen uses one) take those and start no text entry.
  `g_bSteamKeyboard` (SdlHost.h; meant for `[Modern] SteamKeyboard`, default 1) off sets
  SDL_HINT_ENABLE_SCREEN_KEYBOARD "0" before SDL_StartTextInput, which SDL reads there ahead of Steam's hint: no
  on-screen keyboard is asked for and the grid is the pad's way. Nothing depends on Steam's keyboard: not testable
  without a Deck (the X11 code path is SDL's src/video/x11/SDL_x11keyboard.c, steam://open/keyboard).
  With PIRATES64_DEBUG the entry writes "text entry: on (text input 1, on-screen keyboard: support s, shown k)".

## Timing leniency for the dance and the duel (2026-12-08)

For a picture and sound that arrive late (a TV, Bluetooth). Both off by default, off being the original's code path;
how the two games judge time, what each level changes and what it leaves alone: docs/features/timing_leniency.md.

- D64. **`[Modern] DanceLeniency` 0 / 1 / 2** (dance/Dance.h's g_danceLeniency): the dance has no perfect / good / miss
  ladder but flourish / step / miss, and the step's window is two beats already; latency eats the flourish (63 to
  146 ms of music after the downbeat). A level widens the flourish's two windows by half (x1.5, x2, a beat at most)
  and judges the step a quarter of a beat later (1.25, 1.5 beats in, before the key is cleared at the third beat).
  Scoring, music and the daughter are unchanged.
- D65. **`[Modern] DuelLeniency` 0 / 1 / 2** (duel/Duel.h's g_duelLeniency): widen the input test, do not slow the
  opponent. At the opponent's contact the player's answer must be a sixth into its animation (140 ms of play for the
  parry); level 1 halves that, level 2 drops it, the block's random point likewise, and the riposte's window is x1.5
  / x2. Slowing his lunges (what the easiest level does) changes every exchange and how the duel looks; the input
  test changes nothing unless an answer was late. Speeds, the opponent's choices and the blows are unchanged.
- D66. **Remark groups "Dance" and "Duel"** (`/R1:Dance`, `/R1:Duel`): each step key and judgement, each move's
  start and contact, with the game's own times: how the levels were measured.

## Bindings and the pad's reading (2026-12-08)

The research's list for "best in class": every keyboard order on the pad, nothing bound that does nothing, short
taps not lost, a dead zone that fits today's sticks, rumble beyond the sea battle. The settings named here are
globals in platform/Gamepad.h with their `[Modern]` key names; the keys and an options page are another package's.

- D67. **The prompts stay the pad's through mouse moves** (replaces D17's "a mouse move of 8 px" for the prompts and
  the part of D42 that follows it). Steam Input's trackpads and gyro send mouse moves while the pad is being played
  (Valve's guidance), and every one flipped the legend, the keypad and the texts to the keyboard's and back. Two
  states now (platform/Gamepad.h): IsLastButtonInputGamepad / ShowPadPrompts, changed only by a pad press or by a
  key, a click or the wheel, decides the legend bar, the keypad's glyphs and its line, ChoosePrompt's texts and the
  mouse-only buttons that give way to the legend (the Pedia's arrows, the Hall's and the retirement screen's Exit);
  IsLastInputGamepad / UsePadPrompts, as before also given up by a mouse move, decides the pointer and whose
  selection counts (the hover in boxes, lists, trade, options). So a mouse moved under pad prompts shows its pointer
  and its hover works; the next pad press hides it again.
- D68. **Land battle: the whole keyboard on the pad** (input/Input.cpp's GetFightGamepadKey; the keys are the
  keyboard's own, so nothing new in the battle's code but the two below). LB the next unit, RB the next target (D39),
  X fire, Y hold, R3 centres on the unit, the d-pad up the close view, down the grid, left the bare pause (D52), L3
  the keypad, the right stick scrolls the view (four cells a second at full, as the mouse at the screen's edge).
  **A held LT is Shift and a held RT is Ctrl** (land/LandBattleSetup.h's IsLandShiftHeld / IsLandCtrlHeld, the one
  place the battle now reads the modifiers): RT with the stick and A turns the unit where it stands; LT shows the
  keypad's Shift face with each order's own button on its key, and A with the stick pointing at a key gives that
  order too. LT shifts only the direction keys: the pad's other buttons are their own keys with or without it.
- D69. **Land battle: B retreats, after asking** (the owner's choice). "Sound the retreat and give up the battle?"
  in the game's message box over a still of the field, No selected first, the pad's A / B / d-pad or the mouse
  answer it. The keyboard's Q and Shift+3 retreat at once as before. B is not "back" anywhere in the battle's loop
  (the troop placement and the boxes read the menu map).
- D70. **Ship battle: the triggers zoom** at sailing's pace (one level a sailing tick, the same code: IsPadZoomStepDue),
  in the battle's own range (the keyboard's + and -); the right stick up / down zooms too. **The d-pad sets the
  sails** (up full, down battle sails, the keypad's 8 and 2, whose keys now show those glyphs; Y still swaps), left
  is the bare pause, L3 the keypad. LB has no job: the shots are on B and X and nothing else of the battle's is
  without a button.
- D71. **Nothing bound that does nothing.** Gone from the modern maps: 'x' (sailing's RT + X, which attacks like X
  now; the sea battle's LB), 'w' (both triggers, in every scene), the sneak's ' ' / 'F' / 'z' on A / RB / LB. At
  sea and on land **the right stick no longer moves the unseen hover cursor** (it lit HUD icons and keypad keys
  under a pointer nobody saw): up / down zooms, as on the map. L3 is the keypad overlay's toggle ('h') wherever
  there is one (sailing, on land, sea battle, land battle); the sneak gets the d-pad's bare pause.
- D72. **Quick save and quick load: Back held, with LB and with RB** (the keyboard's Shift+S / Shift+L path, at sea
  and on land): two buttons no hand presses together by accident. Back therefore opens the map as it is let go, if
  neither was pressed meanwhile (a Back that went down in another screen does not count). On the Controller Layout
  page under Back.
- D73. **A press shorter than a frame is not lost** (platform/Gamepad.cpp's ReadGamepadButtons). The pads are read
  once a frame, so a tap that began and ended between two reads never showed. SDL's button events are noted as they
  are queued by an event watch (SDL_AddEventWatch: it sees them whoever empties the queue afterwards, so nothing
  changes in the Linux window's pump, and Windows takes the same path), and the read gives each button its turn: a
  tap is down for exactly one read; a button let go and pressed again within a frame is up for one read and then
  down (a new press); two taps in two frames are two presses. Held buttons read as before, so the duel's and the
  dance's timing at a steady frame rate is unchanged. The scripted pad sends such taps as a real one does (a `pad`
  press that ended before the frame saw it is put through one SDL update as down, then up).
- D74. **A radial dead zone of 0.2 for the analog reads; the digital reads keep 0.375 per axis** (replaces D10's
  inner zone for the first; `GamepadDeadZoneShape` 1 radial, the default, 0 the original's; `GamepadDeadZone` is the
  size, default 0.2 radial / 0.375 axial). The per-axis zone is a cross: a stick pushed forward a little left of
  straight steered nothing. Analog readers (GetInputAxis for "Sail", "Battle", "Sneak", "Map": the helm, walking,
  sneaking, the map's scroll; the land battle's right-stick scroll) take the stick's distance from its centre,
  rescaled (GetGamepadAnalogThumb). The pad maps' stick channels (the menus' arrows and their 0.3 / 0.1 hysteresis,
  the duel's up and down, the land battle's octants, "a stick moved" making the pad the device in use) are the
  digital reads and keep 0.375 per axis exactly as before, whatever the analog size, so the smaller zone makes
  nothing twitchy. With the axial shape both are `GamepadDeadZone`, as in 0.4.x. **Known limit:** the helm itself has
  three positions a side ((int)(x * 2), the original's), so the smaller zone moves where the first one starts (0.6
  of the travel instead of 0.69) and ends the cross, but does not make steering proportional: that would be a
  change to sailing/MoveShip.cpp and battle/BattleCannon.cpp, the owner's to ask for.
- D75. **Rumble: a strength and more of it** (`VibrationStrength` 0..100, default 100, applied where the motors are
  set; `Vibration = 0` is still off). Short pulses, strength falling to nothing, at most 300 ms
  (platform/MovieAndGamepad.h's PulseGamepadRumble, on the sea battle's ramp, never over a stronger one running):
  duel (a blow taken 0.8 / 250 ms, landed 0.45 / 150, turned 0.3 / 100), dance (a missed step), land battle (the
  party's volley; one of its men falling), sailing (a shot into one of the player's ships, the reef, a sail torn in
  a storm's core at most every 1.5 s), sneak (the arrest). The ramps run on the game's clock, which stands still in
  a pause or a box: one caught there was sent again every frame, without end (the sea battle's too); each is now
  also given up on the wall clock, half a second after it should have ended.
- D76. **Nintendo pads: by position (default) or by label** (`GamepadNintendoLayout` 0 / 1; D8 stays the default).
  With 1, on a Switch Pro pad or Joy-Cons the button labelled A confirms and B goes back, X and Y likewise swapped
  (ReadGamepadState); other pads are untouched. The glyphs follow (D57), so the prompts are true in both.
- D77. **The paddles, the touchpad's click and Share, outside the Xbox's twenty channels**: the channel table
  (GamepadInput, the input log, the summed pad 0) is the original's and stays; platform/Gamepad.h's
  WasGamepadExtraPressed reads them beside it. Defaults: the right paddle (R4) a quick save and the left one (L4)
  and the touchpad's click the map, at sea and on land; the second pair the keypad overlay (R5) and the bare pause
  (L5) in every scene that has them. **No quick load on a paddle** (a grip shifting presses one; that is Back + RB)
  and nothing on Share / Capture, which the system takes. Under Steam Input the Deck's grips are whatever the
  player binds them to in Steam, not these.
- D78. **At open: the player light shows 1** (SDL_SetGamepadPlayerIndex 0, every pad being player 1's, D11), **and
  the player's own mapping database is read**: `gamecontrollerdb.txt` beside the game's files and one in the saves
  folder (the latter wins), in SDL's format, for a pad SDL does not know; what was added is in the GamePad remarks.
  None ships: SDL's built-in list is the release's.
- D79. **Headless runs** (platform/HeadlessScript.h): the script's pad has the paddles, Share and the touchpad
  (`pad rpaddle1` ...); `paddown` / `padup` and a `stick` / `trigger` time of 0 leave the input there for a chord
  with the actions that follow; a short `pad` press is delivered as a tap (D73); "headless: pad ..." lines say a
  short press, an analog stick coming on, an extra button, a mapping file read and the mouse taking the pointer.

## Controls and Timing page (2026-12-08)

The settings of the two sections above, on the options page and in Config.ini's `[Modern]` group
(platform/WinMain.cpp's LoadModernOptions / WriteModernOptions, menu/OptionsMenu.cpp).

- D80. **A "Controls and Timing" page off the options' main list** (replaces D16's "not a sub-page for two rows"; the
  main list's Vibration row moves onto it). Rows: Stick Dead Zone, Dead Zone Shape, Vibration, Nintendo Button
  Layout, Duel Button Chord Time (these with the pads read, as D36's rows), Dance Timing, Duel Timing and, on Linux,
  Steam On-screen Keyboard. The timing rows are the keyboard's too, so the main list's row is there with
  `Gamepad = 0` as well, the page then holding those. Built as the Challenge pages are: a range of eOptionRow with
  its exit row, every change at once, Config.ini written when the options page closes (as every row of it). The
  dead zone is a slider of 0.05 steps (0 to 0.9) with its value beside it, as the resolution's; the choices step on
  a click or A and both ways on left / right (the Challenge pages' choices only step on: the vibration's and the
  chord time's five want back too). A Config.ini value between the steps shows as it is until it is changed.
  Changing the shape moves a dead zone at the old shape's default to the new one's; one the player set stays. No
  descriptions under the rows: the page has no place for them (the legend bar is the pad's); the README has them.
- D81. **Vibration: Off, 25, 50, 75, 100%, over the two keys** (`Vibration`, the on / off of D16, and
  `VibrationStrength`, D75): Off writes `Vibration = 0` and keeps the strength, so either key alone still does what
  it did. A strength between the steps shows as itself.
- D82. **An old Config.ini's dead zone is not a choice**: every file the game wrote held `GamepadDeadZone =
  0.375000`, set or not. With no `GamepadDeadZoneShape` key a value of 0.375 reads as the radial default 0.2; any
  other value is kept (under the radial shape, the key being missing). The file is written back with the shape, so
  0.375 chosen from then on stays.
- D83. **Keys read with the others and clamped**: `GamepadDeadZoneShape` 0 / 1 (anything else radial),
  `GamepadDeadZone` 0..0.9, `VibrationStrength` 0..100, `GamepadNintendoLayout` 0 / 1, `DanceLeniency` and
  `DuelLeniency` 0..2, `SteamKeyboard` 0 / 1 (Linux only); a missing key gets its default and the file is written
  back. The chord time's choices on the page are Off (0, the original's), 35, 70 (the default), 120 and 200 ms;
  `DuelChordTime` up to 250 is kept from Config.ini.

## State at the end of the night (2026-11-16)

Branch `gamepad`: 2292714 (foundation, art), a0732c5 (navigation, glyphs, prompts, keypad, controls page, Start
opens the menu). Builds x64 / Win32 with 0 errors; matching gate unchanged. Every screen driven with the simulated
pad in headless runs (build/gamepad_nav_survey.md; screenshots in build/run64/pu_*.png, sv_*.png). Test package:
release/Pirates64-gamepad-test.7z (the branch's release build, SDL3.dll and the pad art included).

Not proven without a real pad: how the sticks, triggers and rumble feel; the map's city list and panel focus at real
speed; the trade screen's whole-row moves at real trigger travel; the PlayStation/Switch glyphs on real pads (the
virtual pad fakes their USB ids and SDL reports the right family).

## Morning test (the user's Xbox controller)

1. Main menu with the pad only: D-pad, A, B. New game sign-up (name by keyboard), then a town menu.
2. Town: governor, tavern, merchant (LT/RT whole row, Y sell all), shipwright, check status; Start, the pause menu's
   tabs with LT/RT/RB, B back.
3. Sailing: left stick steers, triggers zoom, Back opens the controls page (look at the art and callouts), B closes;
   X near a ship attacks; the keypad overlay shows pad buttons; touch the keyboard and it switches back.
4. Map (RB at sea): X city list, A close-up, Y panel filters, sticks pan/zoom.
5. A sea battle: steering, A fire, B/X shot type, rumble on hits; Start mid-battle opens the menu.
6. Duel, dance, land battle, sneak: each scene's Back page matches what the buttons do.
7. Fleet screen (two ships): A command list. Load/Save: Y delete.
8. Pull the USB cable mid-game: the disconnect pause; plug back, A carries on.
9. Options: Controller Off greys Vibration and the pad stops; On again.
